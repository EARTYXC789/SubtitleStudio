#include "videopreviewwidget.h"
#include "studiotheme.h"

#include <QMutex>
#include <QPainter>
#include <QResizeEvent>
#include <QTransform>
#include <QVideoSink>

#include <cmath>
#include <limits>
#include <utility>

// 影音後端可能由非 GUI 執行緒送出影格；信箱只保留最新一張待轉影格，避免高解析度解碼堆積延遲。
struct VideoPreviewWidget::FrameQueue {
    QMutex lock;
    QVideoFrame latest;
    bool pending = false;
    bool scheduled = false;
    bool enabled = true;
    quint64 generation = 0;
};

namespace {

struct PresentationFrame {
    QImage image;
    double aspect = 0.0;
    qint64 timestampUs = -1;
};

QPointF handleCenter(const QRectF &box, VideoPreviewWidget::Handle handle)
{
    switch (handle) {
    case VideoPreviewWidget::TopLeft:     return box.topLeft();
    case VideoPreviewWidget::TopRight:    return box.topRight();
    case VideoPreviewWidget::BottomLeft:  return box.bottomLeft();
    case VideoPreviewWidget::BottomRight: return box.bottomRight();
    case VideoPreviewWidget::LeftEdge:    return {box.left(), box.center().y()};
    case VideoPreviewWidget::RightEdge:   return {box.right(), box.center().y()};
    case VideoPreviewWidget::Body:        return box.center();
    }
    return {};
}

// 將 QVideoFrame 轉為已套用旋轉、鏡像與有效 viewport 裁切的 QImage，並計算實際顯示比例。
PresentationFrame buildPresentationImage(const QVideoFrame &frame)
{
    QImage image = frame.toImage();
    if (image.isNull()) {
        return {};
    }

    const QVideoFrameFormat format = frame.surfaceFormat();
    QTransform surfaceTransform;

#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    // Qt 6.8+ 的 toImage() 已套用 surface 變換，需另外補上單張影格的旋轉與鏡像。
    surfaceTransform.rotate(static_cast<int>(format.rotation()));
    if (format.isMirrored()) {
        surfaceTransform *= QTransform::fromScale(-1.0, 1.0);
    }
    const int frameRotation = static_cast<int>(frame.rotation());
#else
    // Qt 6.5–6.7 的 toImage() 已一併套用 frame 層級的旋轉與鏡像。
#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
    surfaceTransform.rotate(static_cast<int>(frame.rotation()));
#else
    surfaceTransform.rotate(static_cast<int>(frame.rotationAngle()));
#endif
    if (frame.mirrored()) {
        surfaceTransform *= QTransform::fromScale(-1.0, 1.0);
    }
#endif

    if (format.scanLineDirection() == QVideoFrameFormat::BottomToTop) {
        surfaceTransform = QTransform::fromScale(1.0, -1.0) * surfaceTransform;
    }

    const QRect mappedViewport =
        QImage::trueMatrix(surfaceTransform, frame.width(), frame.height()).mapRect(format.viewport());

    // Qt FFmpeg 後端會將 SAR 反映於輸出影格幾何；以轉換後的可見 viewport 裁去編碼對齊邊界。
    const QRect cropRect = mappedViewport.intersected(image.rect());
    if (cropRect.isEmpty()) {
        return {};
    }

    QSize visibleSize = cropRect.size();
    if (cropRect != image.rect()) {
        image = image.copy(cropRect);
    }

#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    if (frameRotation != 0) {
        image = image.transformed(QTransform().rotate(frameRotation));
        if (frameRotation % 180 != 0) {
            visibleSize.transpose();
        }
    }
    if (frame.mirrored()) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
        image = image.flipped(Qt::Horizontal);
#else
        image = image.mirrored(true, false);
#endif
    }
#endif

    const double aspect = double(visibleSize.width()) / double(visibleSize.height());
    return {std::move(image), aspect, frame.startTime()};
}

} // namespace

// ============================================================================
// VideoPreviewWidget 生命週期與背景影格轉換管線
// ============================================================================

VideoPreviewWidget::VideoPreviewWidget(QWidget *parent)
    : QWidget(parent)
{
    setAttribute(Qt::WA_OpaquePaintEvent);
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    setMinimumSize(1, 1);

    worker = new QObject;
    worker->moveToThread(&converter);
    connect(&converter, &QThread::finished, worker, &QObject::deleteLater);
    converter.start();
    replaceSink();
}

VideoPreviewWidget::~VideoPreviewWidget()
{
    if (queue) {
        QMutexLocker locker(&queue->lock);
        queue->enabled = false;
    }
    delete sink;
    converter.quit();
    converter.wait();
}

void VideoPreviewWidget::replaceSink()
{
    probedAspect = 0.0;
    frameOriginKnown = false;
    setFramesEnabled(false);
    delete sink;

    sink = new QVideoSink(this);
    queue = std::make_shared<FrameQueue>();
    framesEnabled = true;

    connect(sink, &QVideoSink::videoFrameChanged, this,
            [this, mailbox = queue](const QVideoFrame &frame) {
        QMutexLocker locker(&mailbox->lock);
        if (!mailbox->enabled) {
            return;
        }
        mailbox->latest = frame;
        mailbox->pending = true;
        if (mailbox->scheduled) {
            return;
        }
        mailbox->scheduled = true;
        QMetaObject::invokeMethod(this, [this]() { consumeFrame(); }, Qt::QueuedConnection);
    }, Qt::DirectConnection);
}

void VideoPreviewWidget::setFramesEnabled(bool enabled)
{
    framesEnabled = enabled;
    if (queue) {
        QMutexLocker locker(&queue->lock);
        queue->enabled = enabled;
    }
    if (!enabled) {
        clearFrame();
    }
}

void VideoPreviewWidget::clearFrame()
{
    if (queue) {
        QMutexLocker locker(&queue->lock);
        ++queue->generation;
        queue->latest = {};
        queue->pending = false;
    }
    updateFrame({}, 0.0);
}

void VideoPreviewWidget::consumeFrame()
{
    if (converting) {
        return;
    }

    QVideoFrame frame;
    quint64 generation = 0;
    {
        QMutexLocker locker(&queue->lock);
        queue->scheduled = false;
        if (!queue->pending) {
            return;
        }
        frame = std::exchange(queue->latest, {});
        queue->pending = false;
        generation = queue->generation;
    }

#if QT_VERSION < QT_VERSION_CHECK(6, 8, 0)
    // Qt 6.5–6.7 的 RHI 硬體紋理綁定於 GUI 執行緒，不可跨執行緒呼叫 toImage()。
    if (frame.handleType() == QVideoFrame::RhiTextureHandle) {
        PresentationFrame converted = buildPresentationImage(frame);
        updateFrame(std::move(converted.image), converted.aspect, converted.timestampUs);
        return;
    }
#endif

    converting = true;
    // 將最新影格移交背景工作執行緒轉換，完成後回主執行緒核對信箱與世代，丟棄過期來源的影像。
    QMetaObject::invokeMethod(worker,
                              [this, mailbox = queue, generation, frame = std::move(frame)]() {
        PresentationFrame converted = buildPresentationImage(frame);
        QMetaObject::invokeMethod(this,
                                  [this, mailbox, generation, converted = std::move(converted)]() mutable {
            converting = false;
            if (framesEnabled && mailbox == queue && generation == queue->generation) {
                updateFrame(std::move(converted.image), converted.aspect, converted.timestampUs);
            }
            consumeFrame();
        }, Qt::QueuedConnection);
    }, Qt::QueuedConnection);
}

// ============================================================================
// 預覽屬性設定、PTS 時間換算與命中判定
// ============================================================================

void VideoPreviewWidget::setCaptions(const QVector<RenderCaption> &captions)
{
    if (cues == captions) {
        return;
    }
    cues = captions;
    updateLayout();
}

double VideoPreviewWidget::displayAspect() const
{
    if (image.isNull()) {
        return 0.0;
    }
    return (probedAspect > 0.0) ? probedAspect : frameAspect;
}

qint64 VideoPreviewWidget::presentedPosition() const
{
    if (frameTimestampUs == -1) {
        return -1;
    }
    qint64 relativeUs = frameTimestampUs;

#if QT_VERSION < QT_VERSION_CHECK(6, 8, 0)
    // Qt 6.5–6.7 桌面 FFmpeg 後端回報未扣除容器起點的原始 PTS；Qt 6.8+ 則已轉為媒體相對時間。
    static const QByteArray backend = qgetenv("QT_MEDIA_BACKEND").toLower();
    if (backend.isEmpty() || backend == "ffmpeg") {
        if (!frameOriginKnown) {
            return -1;
        }
        if ((frameOriginUs > 0 && relativeUs < std::numeric_limits<qint64>::min() + frameOriginUs)
            || (frameOriginUs < 0 && relativeUs > std::numeric_limits<qint64>::max() + frameOriginUs)) {
            return -1;
        }
        relativeUs -= frameOriginUs;
    }
#endif

    return (relativeUs >= 0) ? (relativeUs / 1000) : -1;
}

void VideoPreviewWidget::setFrameClockOrigin(qint64 originUs, bool known)
{
    frameOriginUs = originUs;
    frameOriginKnown = known;
    emit framePresented();
}

void VideoPreviewWidget::setDisplayAspect(double dar)
{
    const double sanitized = (std::isfinite(dar) && dar > 0.0) ? dar : 0.0;
    if (probedAspect == sanitized) {
        return;
    }
    probedAspect = sanitized;
    updateLayout();
    emit geometryChanged();
}

void VideoPreviewWidget::setSubtitleStyle(const SubtitleStyle &value)
{
    if (style == value) {
        return;
    }
    style = value;
    updateLayout();
}

void VideoPreviewWidget::setEditingGuides(bool visible)
{
    if (editingGuides == visible) {
        return;
    }
    editingGuides = visible;
    if (!editingGuides) {
        unsetCursor();
    }
    emit guidesChanged();
    update();
}

void VideoPreviewWidget::setSelectedCaptions(const QVector<quint64> &selected)
{
    if (selectedIds == selected) {
        return;
    }
    selectedIds = selected;
    if (editingGuides) {
        update();
    }
}

void VideoPreviewWidget::setEmptyMessage(const QString &message)
{
    if (emptyMessage == message) {
        return;
    }
    emptyMessage = message;
    if (image.isNull()) {
        update();
    }
}

void VideoPreviewWidget::setDragActive(bool active)
{
    if (dragActive == active) {
        return;
    }
    dragActive = active;
    if (editingGuides) {
        update();
    }
}

QRectF VideoPreviewWidget::videoRect() const
{
    return SubtitleRenderer::fit(QRectF(rect()), displayAspect());
}

QRectF VideoPreviewWidget::captionRect(const SubtitleLayout::Box &box) const
{
    return SubtitleRenderer::toWidget(box.rect, videoRect(), layout.reference);
}

VideoPreviewWidget::Hit VideoPreviewWidget::hitCaption(const QPointF &position) const
{
    if (!editingGuides || !videoRect().contains(position)) {
        return {};
    }

    // 由最上層軌道往下依序檢查：已選取字框先測試 8 邏輯像素半徑內的縮放控制點，再檢查字框本體。
    constexpr qreal handleHitRadiusSquared = 64.0;
    for (const SubtitleLayout::Box &box : layout.boxes) {
        if (!box.caption.editable) {
            continue;
        }
        const QRectF screenBox = captionRect(box);
        if (selectedIds.contains(box.caption.id)) {
            Handle closestHandle = Body;
            qreal bestDistanceSquared = handleHitRadiusSquared;
            for (int handleIdx = TopLeft; handleIdx <= RightEdge; ++handleIdx) {
                const auto handle = static_cast<Handle>(handleIdx);
                const QPointF offset = position - handleCenter(screenBox, handle);
                const qreal distSquared = QPointF::dotProduct(offset, offset);
                if (distSquared < bestDistanceSquared) {
                    bestDistanceSquared = distSquared;
                    closestHandle = handle;
                }
            }
            if (closestHandle != Body) {
                return {box.caption.id, closestHandle};
            }
        }
        if (screenBox.contains(position)) {
            return {box.caption.id, Body};
        }
    }
    return {};
}

void VideoPreviewWidget::setSnapGuides(const QPointF &reference)
{
    if (snapGuides == reference) {
        return;
    }
    snapGuides = reference;
    update();
}

// ============================================================================
// 排版快取更新與畫面合成繪製
// ============================================================================

void VideoPreviewWidget::updateFrame(QImage frame, double presentationAspect, qint64 timestampUs)
{
    const double previousAspect = displayAspect();
    image = std::move(frame);
    frameAspect = presentationAspect;
    frameTimestampUs = image.isNull() ? -1 : timestampUs;

    if (previousAspect != displayAspect()) {
        updateLayout();
        emit geometryChanged();
    } else {
        update();
    }
    emit framePresented();
}

void VideoPreviewWidget::updateLayout()
{
    const bool previousOverflow = layout.overflow;
    const bool previousClamped = layout.positionClamped;
    const QStringList previousSubstitutions = layout.fontSubstitutions;

    layout = image.isNull()
        ? SubtitleLayout{}
        : SubtitleRenderer::layout(displayAspect(), style, cues, &layout);

    subtitleRaster = {};
    rasterSize = {};

    if (layout.overflow != previousOverflow) {
        emit overflowChanged(layout.overflow);
    }
    if (layout.fontSubstitutions != previousSubstitutions
        || layout.overflow != previousOverflow
        || layout.positionClamped != previousClamped) {
        emit renderStatusChanged();
    }
    update();
}

void VideoPreviewWidget::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    update();
}

void VideoPreviewWidget::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.fillRect(rect(), Qt::black);

    const QRectF area = videoRect();
    if (area.isEmpty()) {
        if (!emptyMessage.isEmpty() && width() >= 180 && height() >= 80) {
            painter.setRenderHint(QPainter::TextAntialiasing);
            painter.setPen(QColor(StudioTheme::kTextMuted));
            painter.drawText(rect().adjusted(24, 16, -24, -16),
                             Qt::AlignCenter | Qt::TextWordWrap,
                             emptyMessage);
        }
        return;
    }

    painter.setClipRect(area);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawImage(area, image);

    if (layout.boxes.isEmpty()) {
        return;
    }

    // 依螢幕實體像素尺寸快取已繪製的透明字幕層，避免播放期間每一影格重複重繪不變的文字筆畫。
    const QSize targetPixels = (area.size() * devicePixelRatioF()).toSize();
    if (rasterSize != targetPixels) {
        subtitleRaster = SubtitleRenderer::rasterize(layout, targetPixels);
        rasterSize = targetPixels;
    }
    if (!subtitleRaster.isNull()) {
        painter.drawImage(area, subtitleRaster);
    } else {
        SubtitleRenderer::paint(painter, layout, area);
    }

    if (!editingGuides) {
        return;
    }

    // 繪製編輯外框、拖曳安全區、桃亮紅吸附對齊線與選取控制點（純輸出預覽與 MP4 皆不含此層）。
    SubtitleRenderer::paintGuides(painter, layout, area, selectedIds);
    const QColor guideColor = StudioTheme::dragGuideColor();

    if (dragActive && !layout.reference.isEmpty()) {
        QColor safeTint = guideColor;
        safeTint.setAlpha(95);
        painter.setPen(QPen(safeTint, 1.0, Qt::DashLine));
        painter.setBrush(Qt::NoBrush);
        const qreal safeX = area.width() * style.safeHorizontal;
        const qreal safeY = area.height() * style.safeVertical;
        painter.drawRect(area.adjusted(safeX, safeY, -safeX, -safeY));
    }

    if (snapGuides.x() >= 0.0 || snapGuides.y() >= 0.0) {
        painter.setPen(QPen(guideColor, 1.5, Qt::DashLine));
        if (snapGuides.x() >= 0.0) {
            const qreal x = area.left() + snapGuides.x() * area.width() / layout.reference.width();
            painter.drawLine(QLineF(x, area.top(), x, area.bottom()));
        }
        if (snapGuides.y() >= 0.0) {
            const qreal y = area.top() + snapGuides.y() * area.height() / layout.reference.height();
            painter.drawLine(QLineF(area.left(), y, area.right(), y));
        }
    }

    for (const SubtitleLayout::Box &box : layout.boxes) {
        if (!box.caption.editable || !selectedIds.contains(box.caption.id)) {
            continue;
        }
        const QRectF screenBox = captionRect(box);
        const QColor boxColor = box.caption.color.isValid() ? box.caption.color : QColor(Qt::white);
        painter.setPen(QPen(boxColor, 1.5));
        painter.setBrush(Qt::white);

        for (int handleIdx = TopLeft; handleIdx <= RightEdge; ++handleIdx) {
            const auto handle = static_cast<Handle>(handleIdx);
            const QPointF center = handleCenter(screenBox, handle);
            if (handle == LeftEdge || handle == RightEdge) {
                painter.drawRect(QRectF(center - QPointF(3.0, 6.0), QSizeF(6.0, 12.0)));
            } else {
                painter.drawRect(QRectF(center - QPointF(3.5, 3.5), QSizeF(7.0, 7.0)));
            }
        }
    }
}

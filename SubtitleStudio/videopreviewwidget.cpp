#include "videopreviewwidget.h"
#include "studiotheme.h"
#include <cmath>
#include <limits>
#include <QMutex>
#include <QPainter>
#include <QResizeEvent>
#include <QTransform>
#include <QVideoSink>
#include <utility>

// 訊號可能從影音執行緒送達，信箱只保留最新影格，避免來不及轉換的影格排成長佇列。
struct VideoPreviewWidget::FrameQueue {
    QMutex lock;
    QVideoFrame latest;
    bool pending = false;
    bool scheduled = false;
    bool enabled = true;
    quint64 generation = 0;
};

namespace {
struct Presentation {
    QImage image;
    double aspect = 0;
    qint64 timestampUs = -1;
};

QPointF handleCenter(const QRectF &box, VideoPreviewWidget::Handle handle)
{
    switch (handle) {
    case VideoPreviewWidget::TopLeft: return box.topLeft();
    case VideoPreviewWidget::TopRight: return box.topRight();
    case VideoPreviewWidget::BottomLeft: return box.bottomLeft();
    case VideoPreviewWidget::BottomRight: return box.bottomRight();
    case VideoPreviewWidget::LeftEdge: return {box.left(), box.center().y()};
    case VideoPreviewWidget::RightEdge: return {box.right(), box.center().y()};
    case VideoPreviewWidget::Body: return box.center();
    }
    return {};
}

Presentation presentationImage(const QVideoFrame &frame)
{
    auto image = frame.toImage();
    if (image.isNull()) return {};
    const auto format = frame.surfaceFormat();
    QTransform surface;
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    // toImage includes the surface transform. Map the encoded viewport into it.
    surface.rotate(static_cast<int>(format.rotation()));
    if (format.isMirrored()) surface *= QTransform::fromScale(-1, 1);
    const int rotation = static_cast<int>(frame.rotation());
#else
    // In 6.5–6.7 toImage includes the frame transform as well.
#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
    surface.rotate(static_cast<int>(frame.rotation()));
#else
    surface.rotate(static_cast<int>(frame.rotationAngle()));
#endif
    if (frame.mirrored()) surface *= QTransform::fromScale(-1, 1);
#endif
    if (format.scanLineDirection() == QVideoFrameFormat::BottomToTop)
        surface = QTransform::fromScale(1, -1) * surface;
    const auto viewport = QImage::trueMatrix(surface, frame.width(), frame.height()).mapRect(format.viewport());
    // Qt's FFmpeg backend incorporates SAR in the delivered frame geometry.
    // Use the transformed visible viewport, independent of raster allocation.
    const auto crop = viewport.intersected(image.rect());
    if (crop.isEmpty()) return {};
    QSize visible = crop.size();
    if (crop != image.rect()) image = image.copy(crop);
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    if (rotation) {
        image = image.transformed(QTransform().rotate(rotation));
        if (rotation % 180 != 0) visible.transpose();
    }
    if (frame.mirrored()) image = image.mirrored(true, false);
#endif
    return {std::move(image), double(visible.width()) / visible.height(), frame.startTime()};
}
}

VideoPreviewWidget::VideoPreviewWidget(QWidget *parent) : QWidget(parent)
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
    {
        QMutexLocker locker(&queue->lock);
        queue->enabled = false;
    }
    delete sink;
    converter.quit();
    converter.wait();
}

void VideoPreviewWidget::replaceSink()
{
    probedAspect = 0;
    frameOriginKnown = false;
    setFramesEnabled(false);
    delete sink;
    sink = new QVideoSink(this);
    queue = std::make_shared<FrameQueue>();
    framesEnabled = true;
    connect(sink, &QVideoSink::videoFrameChanged, this,
            [this, mailbox = queue](const QVideoFrame &frame) {
        QMutexLocker locker(&mailbox->lock);
        if (!mailbox->enabled) return;
        mailbox->latest = frame;
        mailbox->pending = true;
        if (mailbox->scheduled) return;
        mailbox->scheduled = true;
        QMetaObject::invokeMethod(this, [this] { consumeFrame(); }, Qt::QueuedConnection);
    }, Qt::DirectConnection);
}

void VideoPreviewWidget::setFramesEnabled(bool enabled)
{
    framesEnabled = enabled;
    if (queue) {
        QMutexLocker locker(&queue->lock);
        queue->enabled = enabled;
    }
    if (!enabled) clearFrame();
}

void VideoPreviewWidget::clearFrame()
{
    if (queue) {
        QMutexLocker locker(&queue->lock);
        ++queue->generation;
        queue->latest = {};
        queue->pending = false;
    }
    updateFrame({}, 0);
}

void VideoPreviewWidget::consumeFrame()
{
    if (converting) return;
    QVideoFrame frame;
    quint64 generation;
    {
        QMutexLocker locker(&queue->lock);
        queue->scheduled = false;
        if (!queue->pending) return;
        frame = std::exchange(queue->latest, {});
        queue->pending = false;
        generation = queue->generation;
    }
#if QT_VERSION < QT_VERSION_CHECK(6, 8, 0)
    // These Qt versions can use a buffer's thread-affine QRhi in toImage.
    if (frame.handleType() == QVideoFrame::RhiTextureHandle) {
        auto converted = presentationImage(frame);
        updateFrame(std::move(converted.image), converted.aspect, converted.timestampUs);
        return;
    }
#endif
    converting = true;
    // 影格從信箱移出後交給轉換執行緒，回到 GUI 執行緒才檢查來源與世代。
    QMetaObject::invokeMethod(worker, [this, mailbox = queue, generation, frame = std::move(frame)] {
        auto converted = presentationImage(frame);
        QMetaObject::invokeMethod(this, [this, mailbox, generation, converted = std::move(converted)]() mutable {
            converting = false;
            if (framesEnabled && mailbox == queue && generation == queue->generation)
                updateFrame(std::move(converted.image), converted.aspect, converted.timestampUs);
            consumeFrame();
        }, Qt::QueuedConnection);
    }, Qt::QueuedConnection);
}

void VideoPreviewWidget::setCaptions(const QVector<RenderCaption> &captions)
{
    if (cues == captions) return;
    cues = captions;
    updateLayout();
}

double VideoPreviewWidget::displayAspect() const
{
    if (image.isNull()) return 0;
    return probedAspect > 0 ? probedAspect : frameAspect;
}

qint64 VideoPreviewWidget::presentedPosition() const
{
    if (frameTimestampUs == -1) return -1;
    qint64 relative = frameTimestampUs;
#if QT_VERSION < QT_VERSION_CHECK(6, 8, 0)
    // The older desktop Qt FFmpeg renderer publishes decoder PTS in source
    // time. Qt 6.8 publishes media-relative track time.
    static const auto backend = qgetenv("QT_MEDIA_BACKEND").toLower();
    if (backend.isEmpty() || backend == "ffmpeg") {
        if (!frameOriginKnown) return -1;
        if ((frameOriginUs > 0 && relative < std::numeric_limits<qint64>::min() + frameOriginUs)
            || (frameOriginUs < 0 && relative > std::numeric_limits<qint64>::max() + frameOriginUs))
            return -1;
        relative -= frameOriginUs;
    }
#endif
    return relative >= 0 ? relative / 1000 : -1;
}

void VideoPreviewWidget::setFrameClockOrigin(qint64 originUs, bool known)
{
    frameOriginUs = originUs;
    frameOriginKnown = known;
    emit framePresented();
}

void VideoPreviewWidget::setDisplayAspect(double dar)
{
    const double next = std::isfinite(dar) && dar > 0 ? dar : 0;
    if (probedAspect == next) return;
    probedAspect = next;
    updateLayout();
    emit geometryChanged();
}

void VideoPreviewWidget::setSubtitleStyle(const SubtitleStyle &value)
{
    if (style == value) return;
    style = value;
    updateLayout();
}

void VideoPreviewWidget::setEditingGuides(bool visible)
{
    if (editingGuides == visible) return;
    editingGuides = visible;
    if (!editingGuides) unsetCursor();
    emit guidesChanged();
    update();
}

void VideoPreviewWidget::setSelectedCaptions(const QVector<quint64> &selected)
{
    if (selectedIds == selected) return;
    selectedIds = selected;
    if (editingGuides) update();
}

void VideoPreviewWidget::setEmptyMessage(const QString &message)
{
    if (emptyMessage == message) return;
    emptyMessage = message;
    if (image.isNull()) update();
}

void VideoPreviewWidget::setDragActive(bool active)
{
    if (dragActive == active) return;
    dragActive = active;
    if (editingGuides) update();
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
    if (!editingGuides || !videoRect().contains(position)) return {};
    for (const auto &box : layout.boxes) {
        if (!box.caption.editable) continue;
        const auto screenBox = captionRect(box);
        if (selectedIds.contains(box.caption.id)) {
            Handle closest = Body;
            qreal distance = 64;
            for (int i = TopLeft; i <= RightEdge; ++i) {
                const auto offset = position - handleCenter(screenBox, static_cast<Handle>(i));
                const auto squared = QPointF::dotProduct(offset, offset);
                if (squared < distance) { distance = squared; closest = static_cast<Handle>(i); }
            }
            if (closest != Body) return {box.caption.id, closest};
        }
        if (screenBox.contains(position)) return {box.caption.id, Body};
    }
    return {};
}

void VideoPreviewWidget::setSnapGuides(const QPointF &reference)
{
    if (snapGuides == reference) return;
    snapGuides = reference;
    update();
}

void VideoPreviewWidget::updateFrame(QImage frame, double presentationAspect, qint64 timestampUs)
{
    const double previous = displayAspect();
    image = std::move(frame);
    frameAspect = presentationAspect;
    frameTimestampUs = image.isNull() ? -1 : timestampUs;
    if (previous != displayAspect()) {
        updateLayout();
        emit geometryChanged();
    } else update();
    emit framePresented();
}

void VideoPreviewWidget::updateLayout()
{
    const bool overflow = layout.overflow;
    const bool clamped = layout.positionClamped;
    const auto substitutions = layout.fontSubstitutions;
    layout = image.isNull() ? SubtitleLayout{} : SubtitleRenderer::layout(displayAspect(), style, cues, &layout);
    subtitleRaster = {};
    rasterSize = {};
    if (layout.overflow != overflow) emit overflowChanged(layout.overflow);
    if (layout.fontSubstitutions != substitutions || layout.overflow != overflow || layout.positionClamped != clamped)
        emit renderStatusChanged();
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
    const auto area = videoRect();
    if (area.isEmpty()) {
        if (!emptyMessage.isEmpty() && width() >= 180 && height() >= 80) {
            painter.setRenderHint(QPainter::TextAntialiasing);
            painter.setPen(QColor(StudioTheme::kTextMuted));
            painter.drawText(rect().adjusted(24, 16, -24, -16), Qt::AlignCenter | Qt::TextWordWrap, emptyMessage);
        }
        return;
    }
    painter.setClipRect(area);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawImage(area, image);
    if (!layout.boxes.isEmpty()) {
        const QSize target = (area.size() * devicePixelRatioF()).toSize();
        if (rasterSize != target) {
            subtitleRaster = SubtitleRenderer::rasterize(layout, target);
            rasterSize = target;
        }
        if (!subtitleRaster.isNull()) painter.drawImage(area, subtitleRaster);
        else SubtitleRenderer::paint(painter, layout, area);
        if (editingGuides) {
            SubtitleRenderer::paintGuides(painter, layout, area, selectedIds);
            const QColor guideColor = StudioTheme::dragGuideColor();
            if (dragActive && !layout.reference.isEmpty()) {
                QColor safeTint = guideColor;
                safeTint.setAlpha(95);
                QPen safePen(safeTint, 1, Qt::DashLine);
                painter.setPen(safePen);
                painter.setBrush(Qt::NoBrush);
                const qreal sx = area.width() * style.safeHorizontal;
                const qreal sy = area.height() * style.safeVertical;
                painter.drawRect(area.adjusted(sx, sy, -sx, -sy));
            }
            if (snapGuides.x() >= 0 || snapGuides.y() >= 0) {
                QPen snapPen(guideColor, 1.5, Qt::DashLine);
                painter.setPen(snapPen);
                if (snapGuides.x() >= 0) {
                    const qreal x = area.left() + snapGuides.x() * area.width() / layout.reference.width();
                    painter.drawLine(QLineF(x, area.top(), x, area.bottom()));
                }
                if (snapGuides.y() >= 0) {
                    const qreal y = area.top() + snapGuides.y() * area.height() / layout.reference.height();
                    painter.drawLine(QLineF(area.left(), y, area.right(), y));
                }
            }
            for (const auto &box : layout.boxes) {
                if (!box.caption.editable || !selectedIds.contains(box.caption.id)) continue;
                const auto screenBox = captionRect(box);
                const QColor boxColor = box.caption.color.isValid() ? box.caption.color : QColor(Qt::white);
                painter.setPen(QPen(boxColor, 1.5));
                painter.setBrush(Qt::white);
                for (int i = TopLeft; i <= RightEdge; ++i) {
                    const auto center = handleCenter(screenBox, static_cast<Handle>(i));
                    if (i == LeftEdge || i == RightEdge) {
                        painter.drawRect(QRectF(center - QPointF(3, 6), QSizeF(6, 12)));
                    } else {
                        painter.drawRect(QRectF(center - QPointF(3.5, 3.5), QSizeF(7, 7)));
                    }
                }
            }
        }
    }
}

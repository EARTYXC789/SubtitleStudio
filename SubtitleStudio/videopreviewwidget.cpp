#include "videopreviewwidget.h"
#include "aspectratiowidget.h"

#include <QFontMetrics>
#include <QMutex>
#include <QPainter>
#include <QResizeEvent>
#include <QTransform>
#include <QVideoSink>
#include <utility>

struct VideoPreviewWidget::FrameQueue {
    QMutex lock;
    QVideoFrame latest;
    bool pending = false;
    bool scheduled = false;
    bool enabled = true;
    quint64 generation = 0;
};

namespace {
constexpr int horizontalPadding = 9;
constexpr int verticalPadding = 4;
constexpr int gap = 6;

QImage presentationImage(const QVideoFrame &frame)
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
    const auto crop = viewport.intersected(image.rect());
    if (crop.isEmpty()) return {};
    if (crop != image.rect()) image = image.copy(crop);
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    if (rotation) image = image.transformed(QTransform().rotate(rotation));
    if (frame.mirrored()) image = image.mirrored(true, false);
#endif
    return image;
}
}

VideoPreviewWidget::VideoPreviewWidget(QWidget *parent) : QWidget(parent)
{
    setAttribute(Qt::WA_OpaquePaintEvent);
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
    setFramesEnabled(false);
    delete sink;
    converter.quit();
    converter.wait();
}

void VideoPreviewWidget::replaceSink()
{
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
    image = {};
    updateLayout();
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
        image = presentationImage(frame);
        updateLayout();
        return;
    }
#endif
    converting = true;
    QMetaObject::invokeMethod(worker, [this, mailbox = queue, generation, frame] {
        auto converted = presentationImage(frame);
        QMetaObject::invokeMethod(this, [this, mailbox, generation, converted = std::move(converted)] {
            converting = false;
            if (framesEnabled && mailbox == queue && generation == queue->generation) {
                const auto previousSize = image.size();
                image = converted;
                if (previousSize != image.size()) updateLayout();
                else update();
            }
            consumeFrame();
        }, Qt::QueuedConnection);
    }, Qt::QueuedConnection);
}

void VideoPreviewWidget::setCaptions(const QVector<Caption> &captions)
{
    if (cues == captions) return;
    cues = captions;
    updateLayout();
}

QRect VideoPreviewWidget::videoRect() const
{
    return image.isNull() ? QRect() : AspectRatioWidget::fitRect(rect(), image.size());
}

VideoPreviewWidget::Layout VideoPreviewWidget::layoutCaptions(
    const QRect &area, const QFont &baseFont, const QVector<Caption> &captions)
{
    Layout result{baseFont, {}, false};
    if (area.isEmpty() || captions.isEmpty()) return result;
    constexpr int minFont = 10;
    const int textWidth = area.width() * 9 / 10 - 2 * horizontalPadding;
    const int budget = area.height();
    if (textWidth <= 0) {
        result.overflow = true;
        return result;
    }
    auto fit = [&](int pixels, const QVector<Caption> &input, Layout &output) {
        output.boxes.clear();
        output.font.setPixelSize(pixels);
        const QFontMetrics metrics(output.font);
        int height = 0;
        for (const auto &caption : input) {
            int flags = Qt::AlignCenter | Qt::TextWordWrap;
            const QRect textRect(0, 0, textWidth, budget);
            auto bounds = metrics.boundingRect(textRect, flags, caption.text);
            if (bounds.width() > textWidth) {
                flags = Qt::AlignCenter | Qt::TextWrapAnywhere;
                bounds = metrics.boundingRect(textRect, flags, caption.text);
            }
            const int innerWidth = qBound(1, bounds.width(), textWidth);
            bounds = metrics.boundingRect(QRect(0, 0, innerWidth, budget), flags, caption.text);
            const int spacing = output.boxes.isEmpty() ? 0 : gap;
            const qint64 needed = qint64(bounds.height()) + 2 * verticalPadding;
            if (bounds.width() > innerWidth || needed > budget - height - spacing) continue;
            output.boxes.append(CaptionBox{caption, QRect(0, 0, innerWidth + 2 * horizontalPadding,
                                                          int(needed)), flags});
            height += spacing + int(needed);
        }
        return height;
    };
    int used = fit(minFont, captions, result);
    QVector<Caption> selected;
    for (const auto &box : result.boxes) selected.append(box.caption);
    Layout larger{baseFont, {}, false};
    for (int pixels = qBound(minFont, budget / 16, 24); pixels > minFont && !selected.isEmpty(); --pixels) {
        const int height = fit(pixels, selected, larger);
        if (larger.boxes.size() == selected.size()) {
            result = std::move(larger);
            used = height;
            break;
        }
    }
    int y = area.y() + budget - used - qMin(10, budget - used);
    for (auto &box : result.boxes) {
        box.rect.moveTo(area.x() + (area.width() - box.rect.width()) / 2, y);
        y += box.rect.height() + gap;
    }
    result.overflow = result.boxes.size() < captions.size();
    return result;
}

void VideoPreviewWidget::updateLayout()
{
    const bool overflow = layout.overflow;
    layout = layoutCaptions(videoRect(), font(), cues);
    if (layout.overflow != overflow) emit overflowChanged(layout.overflow);
    update();
}

void VideoPreviewWidget::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    updateLayout();
}

void VideoPreviewWidget::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.fillRect(rect(), Qt::black);
    const auto area = videoRect();
    if (area.isEmpty()) return;
    painter.setClipRect(area);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawImage(area, image);
    painter.setFont(layout.font);
    for (const auto &box : layout.boxes) {
        painter.setPen(Qt::white);
        painter.drawText(box.rect.adjusted(horizontalPadding, verticalPadding,
                                          -horizontalPadding, -verticalPadding),
                         box.flags, box.caption.text);
        painter.setPen(box.caption.color);
        painter.drawRect(box.rect.adjusted(0, 0, -1, -1));
    }
}

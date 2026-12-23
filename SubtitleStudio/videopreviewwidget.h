#pragma once

#include "subtitlerenderer.h"
#include <QImage>
#include <QRect>
#include <QString>
#include <QThread>
#include <QVector>
#include <QVideoFrame>
#include <QWidget>
#include <memory>

class QPaintEvent;
class QResizeEvent;
class QVideoSink;

class VideoPreviewWidget : public QWidget {
    Q_OBJECT
public:
    explicit VideoPreviewWidget(QWidget *parent = nullptr);
    ~VideoPreviewWidget() override;
    QVideoSink *videoSink() const { return sink; }
    // Detach the previous sink from QMediaPlayer before replacing it.
    void replaceSink();
    void setFramesEnabled(bool enabled);
    void clearFrame();
    void setCaptions(const QVector<RenderCaption> &captions);
    const QVector<RenderCaption> &captions() const { return cues; }
    QRectF videoRect() const;
    const SubtitleLayout &captionLayout() const { return layout; }
    const SubtitleStyle &subtitleStyle() const { return style; }
    double displayAspect() const;
    qint64 presentedPosition() const;
    bool showsEditingGuides() const { return editingGuides; }
    void setDisplayAspect(double dar);
    void setFrameClockOrigin(qint64 originUs, bool known);
    void setSubtitleStyle(const SubtitleStyle &value);
    void setEditingGuides(bool visible);
    void setSelectedCaptions(const QVector<quint64> &selected);
signals:
    void overflowChanged(bool overflow);
    void framePresented();
    void guidesChanged();

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;

private:
    struct FrameQueue;
    void consumeFrame();
    void updateLayout();
    void updateFrame(QImage frame, double presentationAspect, qint64 timestampUs = -1);
    QVideoSink *sink = nullptr;
    std::shared_ptr<FrameQueue> queue;
    QThread converter;
    QObject *worker = nullptr;
    bool converting = false;
    bool framesEnabled = true;
    QImage image;
    double frameAspect = 0;
    double probedAspect = 0;
    qint64 frameTimestampUs = -1;
    qint64 frameOriginUs = 0;
    bool frameOriginKnown = false;
    QImage subtitleRaster;
    QSize rasterSize;
    QVector<RenderCaption> cues;
    SubtitleStyle style;
    SubtitleLayout layout;
    bool editingGuides = true;
    QVector<quint64> selectedIds;
};

#pragma once

#include "subtitlerenderer.h"

#include <QImage>
#include <QPoint>
#include <QRect>
#include <QResizeEvent>
#include <QSize>
#include <QSizePolicy>
#include <QString>
#include <QThread>
#include <QVector>
#include <QVideoFrame>
#include <QWidget>
#include <memory>

class QPaintEvent;
class QVideoSink;

// ============================================================================
// AspectRatioWidget：維持 16:9 預覽區等比置中容器，不受影片原始解析度撐大版面
// ============================================================================

class AspectRatioWidget : public QWidget {
public:
    explicit AspectRatioWidget(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }

    static QRect fitRect(const QRect &area, const QSize &source)
    {
        const QSize fitted = source.isEmpty()
            ? area.size()
            : source.scaled(area.size(), Qt::KeepAspectRatio);
        const QPoint topLeft(area.x() + (area.width() - fitted.width()) / 2,
                             area.y() + (area.height() - fitted.height()) / 2);
        return QRect(topLeft, fitted);
    }

    void setContent(QWidget *content)
    {
        content_ = content;
        content_->setParent(this);
        fitContent();
    }

protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QWidget::resizeEvent(event);
        fitContent();
    }

private:
    void fitContent()
    {
        if (!content_) {
            return;
        }
        QSize fitted(16, 9);
        const QRect area = contentsRect();
        fitted.scale(area.size(), Qt::KeepAspectRatio);
        const QPoint topLeft(area.x() + (area.width() - fitted.width()) / 2,
                             area.y() + (area.height() - fitted.height()) / 2);
        content_->setGeometry(QRect(topLeft, fitted));
    }

    QWidget *content_ = nullptr;
};

// ============================================================================
// VideoPreviewWidget：背景影格轉換、共用字幕光柵疊加與視覺控制點繪製元件
// ============================================================================

class VideoPreviewWidget : public QWidget {
    Q_OBJECT

public:
    enum Handle {
        Body,
        TopLeft,
        TopRight,
        BottomLeft,
        BottomRight,
        LeftEdge,
        RightEdge
    };

    struct Hit {
        quint64 id = 0;
        Handle handle = Body;
    };

    explicit VideoPreviewWidget(QWidget *parent = nullptr);
    ~VideoPreviewWidget() override;

    QVideoSink *videoSink() const { return sink; }
    // 呼叫端替換 sink 前應先解除 QMediaPlayer 對舊 sink 的綁定，以隔離上一部影片的殘留影格。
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
    void setEmptyMessage(const QString &message);
    void setDragActive(bool active);

    Hit hitCaption(const QPointF &position) const;
    QRectF captionRect(const SubtitleLayout::Box &box) const;
    void setSnapGuides(const QPointF &reference);

signals:
    void overflowChanged(bool overflow);
    void framePresented();
    void guidesChanged();
    void geometryChanged();
    void renderStatusChanged();

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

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
    double frameAspect = 0.0;
    double probedAspect = 0.0;
    qint64 frameTimestampUs = -1;
    qint64 frameOriginUs = 0;
    bool frameOriginKnown = false;

    QImage subtitleRaster;
    QSize rasterSize;
    QVector<RenderCaption> cues;
    SubtitleStyle style;
    SubtitleLayout layout;

    bool editingGuides = true;
    bool dragActive = false;
    QString emptyMessage;
    QVector<quint64> selectedIds;
    QPointF snapGuides{-1.0, -1.0};
};

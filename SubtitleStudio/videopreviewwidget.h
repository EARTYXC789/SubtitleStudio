#pragma once

#include <QColor>
#include <QFont>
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
    struct Caption {
        QString text;
        QColor color;
        bool operator==(const Caption &other) const {
            return text == other.text && color == other.color;
        }
    };
    struct CaptionBox {
        Caption caption;
        QRect rect;
        int flags;
    };
    struct Layout {
        QFont font;
        QVector<CaptionBox> boxes;
        bool overflow = false;
    };

    explicit VideoPreviewWidget(QWidget *parent = nullptr);
    ~VideoPreviewWidget() override;
    QVideoSink *videoSink() const { return sink; }
    // Detach the previous sink from QMediaPlayer before replacing it.
    void replaceSink();
    void setFramesEnabled(bool enabled);
    void clearFrame();
    void setCaptions(const QVector<Caption> &captions);
    const QVector<Caption> &captions() const { return cues; }
    QRect videoRect() const;
    const Layout &captionLayout() const { return layout; }
    static Layout layoutCaptions(const QRect &area, const QFont &font,
                                 const QVector<Caption> &captions);

signals:
    void overflowChanged(bool overflow);

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;

private:
    struct FrameQueue;
    void consumeFrame();
    void updateLayout();
    QVideoSink *sink = nullptr;
    std::shared_ptr<FrameQueue> queue;
    QThread converter;
    QObject *worker = nullptr;
    bool converting = false;
    bool framesEnabled = true;
    QImage image;
    QVector<Caption> cues;
    Layout layout;
};

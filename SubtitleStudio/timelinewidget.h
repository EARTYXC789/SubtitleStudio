#pragma once
#include <QAbstractScrollArea>
#include <QSet>
#include <QElapsedTimer>
#include "subtitleitem.hpp"

// MainWindow owns the data; this widget only reads it during painting/hit testing.
class TimelineWidget : public QAbstractScrollArea {
    Q_OBJECT
    friend struct Week3Checks;
public:
    explicit TimelineWidget(const QVector<SubtitleItem> *items, QWidget *parent = nullptr);
    void setAutoFollow(bool enabled) { follow = enabled; emit autoFollowChanged(enabled); }
    void setMedia(bool enabled, const QString &name) { seeking = enabled; videoName = name; if (!enabled) dragging = false; viewport()->update(); }
    void dataChanged();
    void setDuration(qint64 value);
    void setPosition(qint64 value);
    void setSelection(const QSet<int> &rows);
    void setZoom(int millisecondsPerPixel);
signals:
    void autoFollowChanged(bool enabled);
    void previewRequested(qint64 position);
    void seekRequested(qint64 position);
    void subtitleClicked(int row);
protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void resizeEvent(QResizeEvent *) override;
private:
    bool follow = true, internalScroll = false, seeking = false, dragging = false;
    QString videoName;
    QElapsedTimer throttle;
    qint64 targetAt(int x) const;
    void updateRanges();
    QRect cueRect(int row) const;
    const QVector<SubtitleItem> *items;
    QVector<int> lanes;
    QVector<int> visibleRows;
    bool visibleRowsDirty = true;
    QSet<int> selected;
    qint64 duration = 0, position = 0, scale = 50;
    int laneCount = 1;
};

#pragma once
#include <QAbstractScrollArea>
#include <QSet>
#include "subtitleitem.hpp"

// MainWindow owns the data; this widget only reads it during painting/hit testing.
class TimelineWidget : public QAbstractScrollArea {
    Q_OBJECT
    friend struct Week3Checks;
public:
    explicit TimelineWidget(const QVector<SubtitleItem> *items, QWidget *parent = nullptr);
    void dataChanged();
    void setDuration(qint64 value);
    void setPosition(qint64 value);
    void setSelection(const QSet<int> &rows);
    void setZoom(int millisecondsPerPixel);
signals:
    void seekRequested(qint64 position);
    void subtitleClicked(int row);
protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void resizeEvent(QResizeEvent *) override;
private:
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

#include "timelinewidget.h"
#include <QPainter>
#include <QPaintEvent>
#include <QMouseEvent>
#include <QScrollBar>
#include <algorithm>
#include <climits>

TimelineWidget::TimelineWidget(const QVector<SubtitleItem> *data, QWidget *parent)
    : QAbstractScrollArea(parent), items(data) {
    setObjectName("timelineWidget");
    setMinimumHeight(110);
    setMaximumHeight(190);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    connect(horizontalScrollBar(), &QScrollBar::valueChanged, this, [this] { visibleRowsDirty = true; });
    connect(verticalScrollBar(), &QScrollBar::valueChanged, this, [this] { visibleRowsDirty = true; });
    connect(horizontalScrollBar(), &QScrollBar::valueChanged, viewport(), QOverload<>::of(&QWidget::update));
    connect(verticalScrollBar(), &QScrollBar::valueChanged, viewport(), QOverload<>::of(&QWidget::update));
}
void TimelineWidget::dataChanged() {
    // Put overlapping cues in separate lanes without changing the table order.
    QVector<int> order;
    for (int i = 0; i < items->size(); ++i) order.append(i);
    std::stable_sort(order.begin(), order.end(), [this](int a, int b) { return (*items)[a].startMs < (*items)[b].startMs; });
    QVector<qint64> ends;
    lanes.resize(items->size());
    for (int row : order) {
        int lane = 0;
        while (lane < ends.size() && ends[lane] > (*items)[row].startMs) ++lane;
        if (lane == ends.size()) ends.append(0);
        ends[lane] = (*items)[row].endMs;
        lanes[row] = lane;
    }
    visibleRowsDirty = true;
    laneCount = qMax(1, int(ends.size()));
    updateRanges(); viewport()->update();
}
void TimelineWidget::setDuration(qint64 v) { duration = qMax(qint64(0), v); updateRanges(); viewport()->update(); }
void TimelineWidget::setPosition(qint64 v) {
    const qint64 oldX = position / scale - horizontalScrollBar()->value();
    const qint64 newX = v / scale - horizontalScrollBar()->value();
    position = v;
    if (oldX == newX) return;
    // Invalidate only the two playhead strips, including the pen width.
    for (qint64 x : {oldX, newX})
        if (x >= -2 && x < viewport()->width() + 2)
            viewport()->update(QRect(int(x) - 2, 0, 5, viewport()->height()));
}
void TimelineWidget::setSelection(const QSet<int> &rows) { if (selected == rows) return; selected = rows; viewport()->update(); }
void TimelineWidget::setZoom(int v) { scale = qMax(1, v); updateRanges(); viewport()->update(); }
void TimelineWidget::updateRanges() {
    visibleRowsDirty = true;
    qint64 end = qMax(duration, qint64(1000));
    for (const auto &cue : *items) end = qMax(end, cue.endMs);
    // Keep scrollbar coordinates representable even for very long SRT files.
    scale = qMax(scale, end / (INT_MAX - 1000) + 1);
    horizontalScrollBar()->setRange(0, int(qMax(qint64(0), end / scale + 20 - viewport()->width())));
    horizontalScrollBar()->setPageStep(viewport()->width());
    verticalScrollBar()->setRange(0, qMax(0, 32 + laneCount * 34 - viewport()->height()));
}
QRect TimelineWidget::cueRect(int row) const {
    const auto &cue = (*items)[row];
    return QRect(int(cue.startMs / scale) - horizontalScrollBar()->value(),
        32 + lanes[row] * 34 - verticalScrollBar()->value(), qMax(2, int((cue.endMs - cue.startMs) / scale)), 28);
}
void TimelineWidget::resizeEvent(QResizeEvent *e) { QAbstractScrollArea::resizeEvent(e); updateRanges(); }
void TimelineWidget::paintEvent(QPaintEvent *event) {
    QPainter p(viewport()); p.fillRect(viewport()->rect(), QColor("#f7f9fc"));
    const qint64 offset = horizontalScrollBar()->value();
    qint64 tick = 1000;
    while (tick / scale < 130) tick *= 2;
    p.setPen(QColor("#46566c"));
    const qint64 first = offset * scale / tick * tick;
    for (qint64 t = first; t / scale - offset < viewport()->width(); t += tick) {
        int x = int(t / scale - offset);
        p.drawLine(x, 22, x, 29);
        p.drawText(x + 3, 17, SubtitleItem::formatTime(t));
    }
    if (visibleRowsDirty) {
        visibleRows.clear();
        for (int i = 0; i < items->size(); ++i)
            if (cueRect(i).intersects(viewport()->rect())) visibleRows.append(i);
        visibleRowsDirty = false;
    }
    for (int i : visibleRows) {
        QRect r = cueRect(i);
        if (!event->region().intersects(r)) continue;
        p.setPen(QPen(QColor("#2875d4"), selected.contains(i) ? 3 : 1));
        p.setBrush(selected.contains(i) ? QColor("#dceaff") : QColor("#ffffff"));
        p.drawRect(r.adjusted(1, 1, -1, -1));
        p.setPen(QColor("#24334a"));
        p.drawText(r.adjusted(5, 0, -5, 0), Qt::AlignVCenter, fontMetrics().elidedText((*items)[i].text.simplified(), Qt::ElideRight, qMax(0, r.width() - 10)));
    }
    qint64 x = position / scale - offset;
    if (x >= 0 && x < viewport()->width()) { p.setPen(QPen(QColor("#e64545"), 2)); p.drawLine(int(x), 0, int(x), viewport()->height()); }
}
void TimelineWidget::mousePressEvent(QMouseEvent *e) {
    if (e->button() != Qt::LeftButton) return;
    for (int i = items->size() - 1; i >= 0; --i)
        if (cueRect(i).contains(e->pos())) { emit subtitleClicked(i); break; }
    qint64 target = (qint64(e->pos().x()) + horizontalScrollBar()->value()) * scale;
    emit seekRequested(qBound(qint64(0), target, duration));
}

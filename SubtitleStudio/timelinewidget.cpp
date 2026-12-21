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
    connect(horizontalScrollBar(), &QScrollBar::valueChanged, this, [this] { visibleRowsDirty = true; if (!internalScroll) setAutoFollow(false); });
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
    if (follow && !dragging && (newX < 0 || newX >= viewport()->width())) {
        internalScroll = true;
        horizontalScrollBar()->setValue(int(qMin(v/scale, qint64(horizontalScrollBar()->maximum()))));
        internalScroll = false; viewport()->update();
    }
    if (oldX == newX) return;
    // Invalidate only the two playhead strips, including the pen width.
    for (qint64 x : {oldX, newX})
        if (x >= -2 && x < viewport()->width() + 2)
            viewport()->update(QRect(int(x) - 9, 0, 19, viewport()->height()));
}
void TimelineWidget::setSelection(const QSet<int> &rows) { if (selected == rows) return; selected = rows; viewport()->update(); }
void TimelineWidget::setZoom(int v) { scale = qMax(1, v); updateRanges(); viewport()->update(); }
void TimelineWidget::updateRanges() {
    visibleRowsDirty = true;
    qint64 end = qMax(duration, qint64(1000));
    for (const auto &cue : *items) end = qMax(end, cue.endMs);
    // Keep scrollbar coordinates representable even for very long SRT files.
    scale = qMax(scale, end / (INT_MAX - 1000) + 1);
    internalScroll = true;
    horizontalScrollBar()->setRange(0, int(qMax(qint64(0), end / scale + 20 - viewport()->width())));
    horizontalScrollBar()->setPageStep(viewport()->width());
    internalScroll = false;
    verticalScrollBar()->setRange(0, qMax(0, 70 + laneCount * 34 - viewport()->height()));
}
QRect TimelineWidget::cueRect(int row) const {
    const auto &cue = (*items)[row];
    return QRect(int(cue.startMs / scale) - horizontalScrollBar()->value(),
        32 + lanes[row] * 34 - verticalScrollBar()->value(), qMax(2, int((cue.endMs - cue.startMs) / scale)), 28);
}
void TimelineWidget::resizeEvent(QResizeEvent *e) { QAbstractScrollArea::resizeEvent(e); updateRanges(); }
void TimelineWidget::paintEvent(QPaintEvent *event) {
    QPainter p(viewport()); p.fillRect(viewport()->rect(), QColor("#1b222d"));
    const qint64 offset = horizontalScrollBar()->value();
    qint64 tick = 1000;
    while (tick / scale < 130) tick *= 2;
    p.setPen(QColor("#b6c6db"));
    const qint64 first = offset * scale / tick * tick;
    for (qint64 t = first; t / scale - offset < viewport()->width(); t += tick) {
        int x = int(t / scale - offset);
        p.setPen(QPen(QColor("#465161"), 1, Qt::DashLine));
        p.drawLine(x, 29, x, viewport()->height());
        p.setPen(QColor("#b6c6db"));
        p.drawLine(x, 22, x, 29);
        for (int n=1; n<5; ++n) {
            const int mx = int((t+tick*n/5)/scale-offset);
            p.drawLine(mx, 26, mx, 29);
            p.setPen(QPen(QColor("#303b49"), 1, Qt::DashLine));
            p.drawLine(mx, 30, mx, viewport()->height());
            p.setPen(QColor("#b6c6db"));
        }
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
        p.setPen(QPen(QColor("#60a5fa"), selected.contains(i) ? 3 : 1));
        p.setBrush(selected.contains(i) ? QColor("#344f73") : QColor("#26364a"));
        p.drawRect(r.adjusted(1, 1, -1, -1));
        p.setPen(QColor("#e1e8f0"));
        p.drawText(r.adjusted(5, 0, -5, 0), Qt::AlignVCenter, fontMetrics().elidedText((*items)[i].text.simplified(), Qt::ElideRight, qMax(0, r.width() - 10)));
    }
    if (!videoName.isEmpty() && duration > 0) {
        QRect r(int(-offset), 32+laneCount*34-verticalScrollBar()->value(), int(duration/scale), 28);
        p.setPen(QColor("#68ad98")); p.setBrush(QColor("#284b44")); p.drawRect(r);
        p.drawText(r.intersected(viewport()->rect()).adjusted(5,0,-5,0), Qt::AlignVCenter,
            QString("V1 %1 [00:00:00,000 – %2]").arg(videoName, SubtitleItem::formatTime(duration)));
    }
    qint64 x = position / scale - offset;
    if (x >= 0 && x < viewport()->width()) { p.setPen(QPen(QColor("#ef6464"), 2)); p.drawLine(int(x), 0, int(x), viewport()->height()); p.setBrush(QColor("#ef6464")); p.drawPolygon(QPolygon({QPoint(int(x)-7,0),QPoint(int(x)+7,0),QPoint(int(x)+7,8),QPoint(int(x),15),QPoint(int(x)-7,8)})); }
}
void TimelineWidget::mousePressEvent(QMouseEvent *e) {
    if (e->button() != Qt::LeftButton) return;
    if (!seeking) return;
    if (qAbs(e->pos().x() - (position/scale-horizontalScrollBar()->value())) <= 9) {
        dragging = true; throttle.invalidate(); return;
    }
    for (int i = items->size() - 1; i >= 0; --i)
        if (cueRect(i).contains(e->pos())) { emit subtitleClicked(i); break; }
    qint64 target = (qint64(e->pos().x()) + horizontalScrollBar()->value()) * scale;
    emit seekRequested(qBound(qint64(0), target, duration));
}

qint64 TimelineWidget::targetAt(int x) const {
    return qBound(qint64(0), (qint64(x)+horizontalScrollBar()->value())*scale, duration);
}
void TimelineWidget::mouseMoveEvent(QMouseEvent *e) {
    if (!dragging || !seeking) return;
    auto target = targetAt(e->pos().x()); setPosition(target); emit previewRequested(target);
    if (!throttle.isValid() || throttle.elapsed() >= 50) { throttle.start(); emit seekRequested(target); }
}
void TimelineWidget::mouseReleaseEvent(QMouseEvent *e) {
    if (!dragging || e->button() != Qt::LeftButton) return;
    auto target = targetAt(e->pos().x()); dragging = false;
    emit seekRequested(target); emit previewRequested(target); setPosition(target);
}

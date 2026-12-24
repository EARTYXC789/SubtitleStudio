#include "timelinewidget.h"
#include <QPainter>
#include <QPaintEvent>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QFocusEvent>
#include <QScrollBar>
#include <QTimer>
#include <QApplication>
#include <QHash>
#include <algorithm>
#include <climits>
#include <set>
#include <tuple>
#include <QWheelEvent>
#include <QContextMenuEvent>
#include <cmath>
#include "subtitlemodel.h"
#include "studiotheme.h"

TimelineWidget::TimelineWidget(const QVector<SubtitleItem> *data, QWidget *parent)
    : QAbstractScrollArea(parent), edgeTimer(new QTimer(this)),
      seekTimer(new QTimer(this)), items(data) {
    setObjectName("timelineWidget"); setMinimumHeight(110); setMaximumHeight(420);
    setFrameShape(QFrame::NoFrame);
    setFocusPolicy(Qt::StrongFocus); viewport()->setMouseTracking(true);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    connect(horizontalScrollBar(), &QScrollBar::valueChanged, this, [this] {
        visibleRowsDirty = true; if (!internalScroll) setAutoFollow(false); viewport()->update();
    });
    connect(verticalScrollBar(), &QScrollBar::valueChanged, this, [this] { visibleRowsDirty = true; viewport()->update(); });
    edgeTimer->setInterval(30); connect(edgeTimer, &QTimer::timeout, this, &TimelineWidget::edgeScroll);
    seekTimer->setSingleShot(true);
    seekTimer->setTimerType(Qt::PreciseTimer);
    connect(seekTimer, &QTimer::timeout, this, &TimelineWidget::flushSeek);
}
void TimelineWidget::setMedia(bool enabled, const QString &name) {
    if (!enabled || name != videoName) cancelDrag();
    seeking = enabled; videoName = name; viewport()->update();
}
void TimelineWidget::dataChanged()
{
    if (mode != Idle) cancelDrag();
    const auto ranks = tracks ? subtitleTrackRanks(*tracks) : QHash<quint64, int>{};
    lanes.resize(items->size());
    for (int row = 0; row < items->size(); ++row) {
        lanes[row] = ranks.value(items->at(row).trackId, 0);
    }
    laneCount = tracks ? qMax(1, int(tracks->size())) : 1;
    visibleRowsDirty = true;
    updateRanges();
    viewport()->update();
}
void TimelineWidget::setDuration(qint64 value) { duration = qMax(qint64(0),value); updateRanges(); viewport()->update(); }
void TimelineWidget::setPosition(qint64 value) {
    const qint64 old = position/scale-horizontalScrollBar()->value()+labelWidth;
    position = qMax(qint64(0),value);
    qint64 x = position/scale-horizontalScrollBar()->value()+labelWidth;
    if (follow && mode == Idle && (x<labelWidth || x>=viewport()->width())) {
        internalScroll = true;
        horizontalScrollBar()->setValue(int(qMin(position/scale,qint64(horizontalScrollBar()->maximum()))));
        internalScroll = false; viewport()->update(); return;
    }
    if (old == x) return;
    for (auto px : {old,x}) if (px>=labelWidth-9 && px<viewport()->width()+9)
        viewport()->update(QRect(int(px)-9,0,19,viewport()->height()));
}
void TimelineWidget::setSelection(const QSet<quint64> &ids) { if (selected==ids) return; selected=ids; viewport()->update(); }
void TimelineWidget::setZoom(int value) { cancelDrag(); scale=qBound(1,value,1000000); updateRanges(); viewport()->update(); }
void TimelineWidget::updateRanges() {
    visibleRowsDirty=true;
    qint64 end=qMax(duration,qint64(1000));
    for (const auto &cue:*items) end=qMax(end,cue.endMs);
    scale=qMax(scale,end/(INT_MAX-1000)+1);
    internalScroll=true;
    horizontalScrollBar()->setRange(0,int(qMax(qint64(0),end/scale+20-qMax(1,viewport()->width()-labelWidth))));
    horizontalScrollBar()->setPageStep(qMax(1,viewport()->width()-labelWidth));
    verticalScrollBar()->setRange(0,qMax(0,70+laneCount*34-viewport()->height()));
    internalScroll=false;
    emit zoomChanged(int(scale));
}
QRect TimelineWidget::timeRect(qint64 start,qint64 end,int lane) const {
    const qint64 x=start/scale-horizontalScrollBar()->value()+labelWidth;
    // Keep long cues visible past INT_MAX/2, including during a drag.
    const qint64 left=qBound(qint64(INT_MIN+1),x,qint64(INT_MAX-2));
    const qint64 width=qBound(qint64(2),(end-start)/scale,qint64(INT_MAX)-qMax(qint64(0),left));
    return QRect(int(left),32+lane*34-verticalScrollBar()->value(),int(width),28);
}
QRect TimelineWidget::cueRect(int row) const { return timeRect((*items)[row].startMs,(*items)[row].endMs,lanes.value(row)); }
qint64 TimelineWidget::tickInterval() const { qint64 tick=1000; while(tick/scale<130)tick*=2; return tick; }
void TimelineWidget::resizeEvent(QResizeEvent *e) { QAbstractScrollArea::resizeEvent(e); updateRanges(); }
void TimelineWidget::paintEvent(QPaintEvent *event) {
    QPainter p(viewport()); p.fillRect(viewport()->rect(), QColor("#141414"));
    p.save(); p.setClipRect(QRect(labelWidth,0,qMax(0,viewport()->width()-labelWidth),viewport()->height()));
    // Ruler strip
    p.fillRect(QRect(labelWidth, 0, qMax(0, viewport()->width() - labelWidth), 30), QColor("#1E1E1E"));
    p.setPen(QColor("#333333"));
    p.drawLine(labelWidth, 29, viewport()->width(), 29);
    const qint64 offset=horizontalScrollBar()->value(), tick=tickInterval();
    const qint64 first=offset*scale/tick*tick;
    for(qint64 t=first;t/scale-offset+labelWidth<viewport()->width();t+=tick) {
        int x=int(t/scale-offset+labelWidth);
        p.setPen(QPen(QColor("#2A2A2A"),1,Qt::DashLine));p.drawLine(x,30,x,viewport()->height());
        p.setPen(QColor("#A4A4A4"));p.drawLine(x,21,x,29);p.drawText(x+4,17,SubtitleItem::formatTime(t));
        for(int n=1;n<5;++n) {
            int mx=int((t+tick*n/5)/scale-offset+labelWidth);
            p.setPen(QColor("#525252"));p.drawLine(mx,25,mx,29);
            p.setPen(QPen(QColor("#1D1D1D"),1,Qt::DashLine));
            p.drawLine(mx,30,mx,viewport()->height());
        }
    }
    if(visibleRowsDirty) {
        visibleRows.clear();for(int i=0;i<items->size();++i)if(cueRect(i).intersects(viewport()->rect()))visibleRows.append(i);
        std::stable_sort(visibleRows.begin(),visibleRows.end(),[this](int a,int b){return (*items)[a].startMs<(*items)[b].startMs;});
        visibleRowsDirty=false;
    }
    p.setClipRect(QRect(labelWidth,30,qMax(0,viewport()->width()-labelWidth),qMax(0,viewport()->height()-30)));
    auto trackInfo = [this](quint64 trackId) -> const SubtitleTrack* {
        if (!tracks) return nullptr;
        const int idx = subtitleTrackIndex(*tracks, trackId);
        return idx >= 0 ? &(*tracks)[idx] : nullptr;
    };
    auto drawCue=[&](const QRect &r,const QString &text,bool highlight,bool invalid=false, quint64 trackId=1, bool draft=false) {
        const auto *tr = trackInfo(trackId);
        const bool locked = tr && tr->locked;
        const bool hidden = tr && !tr->visible;
        const QColor accent = invalid ? QColor("#EF4444") : draft ? StudioTheme::dragGuideColor() : subtitleTrackColor(trackId);
        const QColor fill = invalid ? QColor("#3A1A1A")
            : draft ? QColor("#3A1822")
            : highlight ? QColor("#3E3E3E")
            : locked ? QColor("#1C1C1C") : QColor("#262626");
        QPen borderPen(accent, highlight || draft || invalid ? 2 : 1);
        if (draft || hidden || locked) borderPen.setStyle(Qt::DashLine);
        p.setPen(borderPen);
        p.setBrush(fill);
        const QRect box = r.adjusted(0, 1, 0, -1);
        p.drawRect(box);
        if (box.width() >= 6) {
            p.fillRect(QRect(box.left() + 1, box.top() + 1, 3, qMax(1, box.height() - 1)), accent);
        }
        p.setPen(locked ? QColor("#7A7A7A") : highlight ? QColor("#FFFFFF") : QColor("#E2E2E2"));
        auto visible=r.intersected(QRect(labelWidth,0,viewport()->width()-labelWidth,viewport()->height()));
        const QString display = locked ? (QStringLiteral("[鎖] ") + text.simplified()) : text.simplified();
        p.drawText(visible.adjusted(7,0,-5,0),Qt::AlignVCenter,fontMetrics().elidedText(display,Qt::ElideRight,qMax(0,visible.width()-12)));
    };
    // Exact screen rectangles are opaque. Draw only the topmost identical
    // rectangle, retaining selected-cue precedence and all partial overlaps.
    QVector<int> order, paintRows;
    for(int row:visibleRows)if(!selected.contains((*items)[row].id))order.append(row);
    for(int row:visibleRows)if(selected.contains((*items)[row].id))order.append(row);
    std::set<std::tuple<int,int,int>> covered;
    for(auto it=order.crbegin();it!=order.crend();++it) {
        int row=*it;
        if(moved && row==editRow)continue;
        auto r=cueRect(row);
        if(event->region().intersects(r) && covered.emplace(r.x(),r.y(),r.width()).second)paintRows.append(row);
    }
    for(auto it=paintRows.crbegin();it!=paintRows.crend();++it)
        drawCue(cueRect(*it),(*items)[*it].text,selected.contains((*items)[*it].id),false,(*items)[*it].trackId,false);
    if(moved && editRow>=0) {
        int lane=tracks?subtitleTrackIndex(*tracks,previewTrack):0;
        drawCue(timeRect(previewStart,previewEnd,lane),SubtitleItem::formatTime(previewStart)+" – "+SubtitleItem::formatTime(previewEnd)+"  "+original.text,true,!validEdit,previewTrack,true);
    }
    if(!videoName.isEmpty() && duration>0) {
        auto r=timeRect(0,duration,laneCount);p.setPen(QColor("#484848"));p.setBrush(QColor("#222222"));p.drawRect(r);
        p.setPen(QColor("#A4A4A4"));
        p.drawText(r.intersected(viewport()->rect()).adjusted(6,0,-6,0),Qt::AlignVCenter,QString("%1 [00:00:00,000 – %2]").arg(videoName,SubtitleItem::formatTime(duration)));
    }
    p.setClipRect(QRect(labelWidth,0,qMax(0,viewport()->width()-labelWidth),viewport()->height()));
    qint64 x=position/scale-offset+labelWidth;
    if(x>=labelWidth && x<viewport()->width()) {
        p.setPen(QPen(QColor("#EF4444"),2));p.drawLine(int(x),0,int(x),viewport()->height());p.setBrush(QColor("#EF4444"));
        p.drawPolygon(QPolygon({QPoint(int(x)-6,0),QPoint(int(x)+6,0),QPoint(int(x)+6,8),QPoint(int(x),14),QPoint(int(x)-6,8)}));
    }
    p.restore();
    p.fillRect(QRect(0,0,labelWidth,viewport()->height()),QColor("#232323"));
    p.setPen(QColor("#333333"));
    p.drawLine(labelWidth - 1, 0, labelWidth - 1, viewport()->height());
    p.setClipRect(QRect(0,30,labelWidth,qMax(0,viewport()->height()-30)));
    for(int lane=0;lane<=laneCount;++lane) {
        QRect r(0,32+lane*34-verticalScrollBar()->value(),labelWidth-4,28);
        if(r.bottom()<30)continue;
        if (lane < laneCount && tracks) {
            const auto &tr = (*tracks)[lane];
            p.fillRect(QRect(0, r.top() + 2, 3, r.height() - 4), subtitleTrackColor(tr.id));
            QString flags;
            if (!tr.visible) flags += QStringLiteral("隱");
            if (tr.locked) flags += QStringLiteral("鎖");
            if (!tr.exportEnabled) flags += QStringLiteral("停");
            const QString label = flags.isEmpty() ? subtitleTrackLabel(tr)
                : QStringLiteral("%1 [%2]").arg(tr.name, flags);
            p.setPen(tr.locked ? QColor("#888888") : subtitleTrackColor(tr.id));
            p.drawText(r.adjusted(7,0,-2,0),Qt::AlignVCenter,fontMetrics().elidedText(label, Qt::ElideRight, qMax(10, r.width() - 9)));
        } else {
            p.setPen(QColor("#A4A4A4"));
            p.drawText(r.adjusted(7,0,-4,0),Qt::AlignVCenter,lane==laneCount?QStringLiteral("V1 影片"):QStringLiteral("S1"));
        }
    }
    p.setClipping(false);p.fillRect(QRect(0,0,labelWidth - 1,29),QColor("#232323"));
    p.setPen(QColor("#333333"));p.drawLine(0, 29, labelWidth, 29);
    p.setPen(QColor("#A4A4A4"));p.drawText(QRect(7,0,labelWidth-8,29),Qt::AlignVCenter,tr("字幕軌道"));
}
qint64 TimelineWidget::rawTimeAt(int x) const { return (qint64(x)-labelWidth+horizontalScrollBar()->value())*scale; }
qint64 TimelineWidget::targetAt(int x) const { return qBound(qint64(0),rawTimeAt(x),duration); }
void TimelineWidget::mousePressEvent(QMouseEvent *e) {
    if(e->button()!=Qt::LeftButton || e->pos().x()<labelWidth)return;
    setFocus();pointer=pressPoint=e->pos();pressTime=rawTimeAt(pointer.x());moved=false;horizontalDrag=false;
    const auto playX=position/scale-horizontalScrollBar()->value()+labelWidth;
    if(seeking && (e->pos().y()<30 || (hitCue(pointer)<0 && qAbs(pointer.x()-playX)<=7))) {
        mode=Playhead;resetSeek();edgeTimer->start();return;
    }
    int hit=hitCue(pointer);
    if(hit>=0) {
        const auto id = (*items)[hit].id;
        emit selectionRequested(id,e->modifiers().testFlag(Qt::ControlModifier));
        emit subtitleClicked(id);
        if(e->modifiers().testFlag(Qt::ControlModifier))return;
        const int track = tracks ? subtitleTrackIndex(*tracks, (*items)[hit].trackId) : -1;
        if (track >= 0 && (*tracks)[track].locked) return;
        editRow=hit;original=(*items)[hit];previewStart=original.startMs;previewEnd=original.endMs;previewTrack=original.trackId;
        mode=cueMode(hit,pointer,e->modifiers().testFlag(Qt::AltModifier));
        validEdit=true;return;
    }
    if(seeking)emit seekRequested(targetAt(pointer.x()));
}
qint64 TimelineWidget::snapDelta(qint64 start,qint64 end,bool both) const {
    if(!snapping)return 0;
    qint64 best=8*scale+1,result=0;
    auto consider=[&](qint64 target){for(auto edge:{start,both?end:start}){auto d=target-edge;if(qAbs(d)<best){best=qAbs(d);result=d;}}};
    consider(0);if(!videoName.isEmpty())consider(duration);consider(position);
    for(int i=0;i<items->size();++i)if(i!=editRow){consider((*items)[i].startMs);consider((*items)[i].endMs);}
    const auto minor=tickInterval()/5;
    for(auto edge:{start,both?end:start}) { auto t=qMax(qint64(0),edge/minor*minor);consider(t);consider(t+minor); }
    return best<=8*scale?result:0;
}
void TimelineWidget::updateDrag()
{
    if (mode == Idle) return;
    if (mode == Playhead) {
        const qint64 targetMs = targetAt(pointer.x());
        setPosition(targetMs);
        emit previewRequested(targetMs);
        if (mode == Playhead) {
            pendingSeek = targetMs;
            flushSeek();
        }
        return;
    }
    const int dragThreshold = QApplication::startDragDistance();
    if (!moved && (pointer - pressPoint).manhattanLength() < dragThreshold) return;
    moved = true;
    edgeTimer->start();
    if (qAbs(pointer.x() - pressPoint.x()) >= dragThreshold) horizontalDrag = true;

    const qint64 deltaMs = horizontalDrag ? rawTimeAt(pointer.x()) - pressTime : 0;
    previewStart = original.startMs;
    previewEnd = original.endMs;
    previewTrack = original.trackId;
    const bool hasMedia = !videoName.isEmpty();
    const qint64 lastSrtTimeMs = SubtitleTimePolicy::limit - 1;
    const qint64 lastEditTimeMs = hasMedia ? qMin(lastSrtTimeMs, qMax(duration, original.endMs)) : lastSrtTimeMs;

    // 只有水平拖曳超過門檻才調整時間。垂直移動仍可切換軌道。
    if (mode == MoveCue) {
        if (horizontalDrag) {
            const qint64 cueDurationMs = original.endMs - original.startMs;
            if (cueDurationMs > lastEditTimeMs) {
                validEdit = false;
                viewport()->update();
                return;
            }
            const qint64 latestStartMs = lastEditTimeMs - cueDurationMs;
            previewStart = qBound(qint64(0), original.startMs + deltaMs, latestStartMs);
            const qint64 snapMs = snapDelta(previewStart, previewStart + cueDurationMs, true);
            previewStart = qBound(qint64(0), previewStart + snapMs, latestStartMs);
            previewEnd = previewStart + cueDurationMs;
        }
        if (tracks && !tracks->isEmpty()) {
            const int lane = qBound(0, (pointer.y() - 32 + verticalScrollBar()->value()) / 34,
                                    int(tracks->size()) - 1);
            previewTrack = tracks->at(lane).id;
        }
    } else if (mode == TrimStart && horizontalDrag) {
        const qint64 latestStartMs = qMax(qint64(0), qMin(lastEditTimeMs, original.endMs - 1));
        previewStart = qBound(qint64(0), original.startMs + deltaMs, latestStartMs);
        previewStart = qBound(qint64(0), previewStart + snapDelta(previewStart, previewStart, false), latestStartMs);
    } else if (mode == TrimEnd && horizontalDrag) {
        const qint64 earliestEndMs = original.startMs + 1;
        const qint64 latestEndMs = qMax(earliestEndMs, lastEditTimeMs);
        previewEnd = qBound(earliestEndMs, original.endMs + deltaMs, latestEndMs);
        previewEnd = qBound(earliestEndMs, previewEnd + snapDelta(previewEnd, previewEnd, false), latestEndMs);
    }
    validEdit = SubtitleTimePolicy::editAllowed(previewStart, previewEnd, original.startMs,
                                               original.endMs, hasMedia ? duration : -1);
    const int destination = tracks ? subtitleTrackIndex(*tracks, previewTrack) : -1;
    if (destination >= 0 && (*tracks)[destination].locked) {
        validEdit = false;
        previewStart = original.startMs;
        previewEnd = original.endMs;
        previewTrack = original.trackId;
    }
    emit cuePreviewRequested(original.id, previewStart, previewEnd, previewTrack);
    viewport()->update();
}
void TimelineWidget::mouseMoveEvent(QMouseEvent *e) {
    pointer=e->pos();
    if(mode!=Idle){updateDrag();return;}
    viewport()->setCursor(Qt::ArrowCursor);
    if(pointer.x()<labelWidth)return;
    if(pointer.y()<30){viewport()->setCursor(Qt::PointingHandCursor);return;}
    int row=hitCue(pointer);
    if(row>=0){viewport()->setCursor(cueMode(row,pointer,e->modifiers().testFlag(Qt::AltModifier))==MoveCue?Qt::SizeAllCursor:Qt::SizeHorCursor);return;}
    const auto playX=position/scale-horizontalScrollBar()->value()+labelWidth;
    if(seeking && qAbs(pointer.x()-playX)<=7)viewport()->setCursor(Qt::PointingHandCursor);
}
void TimelineWidget::mouseReleaseEvent(QMouseEvent *e) {
    if(mode==Idle || e->button()!=Qt::LeftButton)return;
    pointer=e->pos();if(mode!=Playhead)updateDrag();const auto oldMode=mode;mode=Idle;edgeTimer->stop();
    if(oldMode==Playhead) {
        const auto target=targetAt(pointer.x());
        const bool needsSeek=seeking && target!=lastSeek;
        resetSeek();
        if(needsSeek)emit seekRequested(target);
    }
    else if(moved && validEdit)emit cueEditRequested(original.id,previewStart,previewEnd,previewTrack);
    else if(!moved && seeking)emit seekRequested(targetAt(pointer.x()));
    editRow=-1;moved=false;emit editCancelled();viewport()->update();
}
void TimelineWidget::flushSeek() {
    if (mode != Playhead || !seeking || pendingSeek < 0 || pendingSeek == lastSeek) {
        seekTimer->stop();
        pendingSeek = -1;
        return;
    }
    const qint64 remaining = throttle.isValid() ? 50 - throttle.elapsed() : 0;
    if (remaining > 0) {
        if (!seekTimer->isActive()) seekTimer->start(int(remaining));
        return;
    }
    seekTimer->stop();
    lastSeek = pendingSeek;
    pendingSeek = -1;
    throttle.start();
    emit seekRequested(lastSeek);
}
void TimelineWidget::resetSeek() {
    seekTimer->stop();
    pendingSeek = lastSeek = -1;
    throttle.invalidate();
}
void TimelineWidget::cancelDrag() { resetSeek();if(mode==Idle)return;mode=Idle;editRow=-1;moved=false;edgeTimer->stop();emit editCancelled();viewport()->update(); }
void TimelineWidget::keyPressEvent(QKeyEvent *e) { if(e->key()==Qt::Key_Escape && mode!=Idle){cancelDrag();e->accept();}else QAbstractScrollArea::keyPressEvent(e); }
void TimelineWidget::edgeScroll() {
    if(mode==Idle || (mode!=Playhead && !moved))return;
    const int oldX=horizontalScrollBar()->value(),oldY=verticalScrollBar()->value();
    internalScroll=true;
    const int dx=pointer.x()<labelWidth+20?-16:pointer.x()>viewport()->width()-20?16:0;
    if(mode==Playhead || horizontalDrag)horizontalScrollBar()->setValue(horizontalScrollBar()->value()+dx);
    if(mode!=Playhead){const int dy=pointer.y()<40?-10:pointer.y()>viewport()->height()-20?10:0;verticalScrollBar()->setValue(verticalScrollBar()->value()+dy);}
    internalScroll=false;
    if(oldX!=horizontalScrollBar()->value() || oldY!=verticalScrollBar()->value())updateDrag();
}

int TimelineWidget::hitCue(QPoint point) const {
    if(point.x()<labelWidth || point.y()<30)return -1;
    int hit=-1;
    for(int i=0;i<items->size();++i)if(cueRect(i).contains(point)) {
        if (hit < 0) { hit = i; continue; }
        const bool current = selected.contains((*items)[i].id), previous = selected.contains((*items)[hit].id);
        if (current != previous ? current : (*items)[i].startMs >= (*items)[hit].startMs) hit = i;
    }
    return hit;
}
TimelineWidget::Mode TimelineWidget::cueMode(int row,QPoint point,bool forceMove) const {
    auto r=cueRect(row);
    if(forceMove || r.width()<6)return MoveCue;
    const int edge=qMin(5,r.width()/4);
    if(point.x()-r.left()<edge)return TrimStart;
    if(r.right()-point.x()<edge)return TrimEnd;
    return MoveCue;
}
void TimelineWidget::focusOutEvent(QFocusEvent *event) { cancelDrag();QAbstractScrollArea::focusOutEvent(event); }
bool TimelineWidget::viewportEvent(QEvent *event) {
    if (event->type() == QEvent::UngrabMouse) cancelDrag();
    return QAbstractScrollArea::viewportEvent(event);
}

void TimelineWidget::contextMenuEvent(QContextMenuEvent *event) {
    cancelDrag();
    const auto p=event->pos();
    const int lane=(p.y()-32+verticalScrollBar()->value())/34;
    if(p.x()<labelWidth || p.y()<30 || !tracks || lane<0 || lane>=tracks->size())return;
    const int row = hitCue(p);
    emit contextRequested(event->globalPos(),row < 0 ? 0 : (*items)[row].id,qMax(qint64(0),rawTimeAt(p.x())),(*tracks)[lane].id);
    event->accept();
}
void TimelineWidget::mouseDoubleClickEvent(QMouseEvent *event) {
    if(event->button()!=Qt::LeftButton)return;
    cancelDrag();
    const int row=hitCue(event->pos());
    if(row>=0){const auto id=(*items)[row].id;emit selectionRequested(id,false);emit editRequested(id);event->accept();}
}
void TimelineWidget::wheelEvent(QWheelEvent *event) {
    const QPoint delta=event->angleDelta().isNull()?event->pixelDelta():event->angleDelta();
    if(event->modifiers().testFlag(Qt::ShiftModifier)) {
        horizontalScrollBar()->setValue(horizontalScrollBar()->value()-(delta.y()?delta.y():delta.x()));
    } else if(event->position().x()<labelWidth || event->modifiers().testFlag(Qt::AltModifier)) {
        verticalScrollBar()->setValue(verticalScrollBar()->value()-delta.y());
    } else {
        const int x=qMax(labelWidth,int(event->position().x()));
        const qint64 anchor=qMax(qint64(0),rawTimeAt(x));
        if(delta.y()==0){event->ignore();return;}
        int value=int(std::round(qBound(1.0,double(scale)*std::pow(1.15,-delta.y()/120.0),1000.0)));
        if(value==scale)value=qBound(1,value+(delta.y()>0?-1:1),1000);
        setZoom(value);
        internalScroll=true;
        horizontalScrollBar()->setValue(int(qBound(qint64(0),anchor/scale-x+labelWidth,qint64(horizontalScrollBar()->maximum()))));
        internalScroll=false;
    }
    event->accept();
}

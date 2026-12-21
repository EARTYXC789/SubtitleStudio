#include "timelinewidget.h"
#include <QPainter>
#include <QPaintEvent>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QScrollBar>
#include <QTimer>
#include <QApplication>
#include <QHash>
#include <algorithm>
#include <climits>

TimelineWidget::TimelineWidget(const QVector<SubtitleItem> *data, QWidget *parent)
    : QAbstractScrollArea(parent), items(data), edgeTimer(new QTimer(this)) {
    setObjectName("timelineWidget"); setMinimumHeight(110); setMaximumHeight(220);
    setFocusPolicy(Qt::StrongFocus); viewport()->setMouseTracking(true);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    connect(horizontalScrollBar(), &QScrollBar::valueChanged, this, [this] {
        visibleRowsDirty = true; if (!internalScroll) setAutoFollow(false); viewport()->update();
    });
    connect(verticalScrollBar(), &QScrollBar::valueChanged, this, [this] { visibleRowsDirty = true; viewport()->update(); });
    edgeTimer->setInterval(30); connect(edgeTimer, &QTimer::timeout, this, &TimelineWidget::edgeScroll);
}
void TimelineWidget::setMedia(bool enabled, const QString &name) {
    if (!enabled && mode != Idle) cancelDrag();
    seeking = enabled; videoName = name; viewport()->update();
}
void TimelineWidget::dataChanged() {
    if (mode != Idle) cancelDrag();
    QHash<quint64,int> ranks;
    if (tracks) for (int i=0;i<tracks->size();++i) ranks.insert((*tracks)[i].id,i);
    lanes.resize(items->size());
    for (int i=0;i<items->size();++i) lanes[i] = ranks.value((*items)[i].trackId,0);
    laneCount = tracks ? qMax(1,int(tracks->size())) : 1;
    visibleRowsDirty = true; updateRanges(); viewport()->update();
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
void TimelineWidget::setSelection(const QSet<int> &rows) { if (selected==rows) return; selected=rows; viewport()->update(); }
void TimelineWidget::setZoom(int value) { cancelDrag(); scale=qMax(1,value); updateRanges(); viewport()->update(); }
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
}
QRect TimelineWidget::timeRect(qint64 start,qint64 end,int lane) const {
    const qint64 x=start/scale-horizontalScrollBar()->value()+labelWidth;
    return QRect(int(qBound(qint64(INT_MIN/2),x,qint64(INT_MAX/2))),32+lane*34-verticalScrollBar()->value(),
        int(qBound(qint64(2),(end-start)/scale,qint64(INT_MAX/2))),28);
}
QRect TimelineWidget::cueRect(int row) const { return timeRect((*items)[row].startMs,(*items)[row].endMs,lanes.value(row)); }
qint64 TimelineWidget::tickInterval() const { qint64 tick=1000; while(tick/scale<130)tick*=2; return tick; }
void TimelineWidget::resizeEvent(QResizeEvent *e) { QAbstractScrollArea::resizeEvent(e); updateRanges(); }
void TimelineWidget::paintEvent(QPaintEvent *event) {
    QPainter p(viewport()); p.fillRect(viewport()->rect(),QColor("#1b222d"));
    p.save(); p.setClipRect(QRect(labelWidth,0,qMax(0,viewport()->width()-labelWidth),viewport()->height()));
    const qint64 offset=horizontalScrollBar()->value(), tick=tickInterval();
    const qint64 first=offset*scale/tick*tick;
    for(qint64 t=first;t/scale-offset+labelWidth<viewport()->width();t+=tick) {
        int x=int(t/scale-offset+labelWidth);
        p.setPen(QPen(QColor("#465161"),1,Qt::DashLine));p.drawLine(x,29,x,viewport()->height());
        p.setPen(QColor("#b6c6db"));p.drawLine(x,22,x,29);p.drawText(x+3,17,SubtitleItem::formatTime(t));
        for(int n=1;n<5;++n) {
            int mx=int((t+tick*n/5)/scale-offset+labelWidth);
            p.drawLine(mx,26,mx,29); p.setPen(QPen(QColor("#303b49"),1,Qt::DashLine));
            p.drawLine(mx,30,mx,viewport()->height());p.setPen(QColor("#b6c6db"));
        }
    }
    if(visibleRowsDirty) {
        visibleRows.clear();for(int i=0;i<items->size();++i)if(cueRect(i).intersects(viewport()->rect()))visibleRows.append(i);
        std::stable_sort(visibleRows.begin(),visibleRows.end(),[this](int a,int b){return (*items)[a].startMs<(*items)[b].startMs;});
        visibleRowsDirty=false;
    }
    auto drawCue=[&](const QRect &r,const QString &text,bool highlight,bool invalid=false) {
        p.setPen(QPen(QColor(invalid?"#ef6464":"#60a5fa"),highlight?3:1));
        p.setBrush(highlight?QColor("#344f73"):QColor("#26364a"));p.drawRect(r.adjusted(1,1,-1,-1));
        p.setPen(QColor("#e1e8f0"));auto visible=r.intersected(QRect(labelWidth,0,viewport()->width()-labelWidth,viewport()->height()));
        p.drawText(visible.adjusted(5,0,-5,0),Qt::AlignVCenter,fontMetrics().elidedText(text.simplified(),Qt::ElideRight,qMax(0,visible.width()-10)));
    };
    for(int row:visibleRows) if(!(moved && row==editRow) && event->region().intersects(cueRect(row)))
        drawCue(cueRect(row),(*items)[row].text,selected.contains(row));
    if(moved && editRow>=0) {
        int lane=tracks?subtitleTrackIndex(*tracks,previewTrack):0;
        drawCue(timeRect(previewStart,previewEnd,lane),SubtitleItem::formatTime(previewStart)+" – "+SubtitleItem::formatTime(previewEnd)+"  "+original.text,true,!validEdit);
    }
    if(!videoName.isEmpty() && duration>0) {
        auto r=timeRect(0,duration,laneCount);p.setPen(QColor("#68ad98"));p.setBrush(QColor("#284b44"));p.drawRect(r);
        p.drawText(r.intersected(viewport()->rect()).adjusted(5,0,-5,0),Qt::AlignVCenter,QString("%1 [00:00:00,000 – %2]").arg(videoName,SubtitleItem::formatTime(duration)));
    }
    qint64 x=position/scale-offset+labelWidth;
    if(x>=labelWidth && x<viewport()->width()) {
        p.setPen(QPen(QColor("#ef6464"),2));p.drawLine(int(x),0,int(x),viewport()->height());p.setBrush(QColor("#ef6464"));
        p.drawPolygon(QPolygon({QPoint(int(x)-7,0),QPoint(int(x)+7,0),QPoint(int(x)+7,8),QPoint(int(x),15),QPoint(int(x)-7,8)}));
    }
    p.restore();p.fillRect(QRect(0,0,labelWidth,viewport()->height()),QColor("#232c39"));p.setPen(QColor("#c9d3e0"));
    for(int lane=0;lane<=laneCount;++lane) {
        QRect r(0,32+lane*34-verticalScrollBar()->value(),labelWidth-4,28);
        if(r.bottom()<30)continue;
        p.drawText(r.adjusted(6,0,-4,0),Qt::AlignVCenter,lane==laneCount?"V1  影片":tracks?(*tracks)[lane].name:QStringLiteral("S1"));
    }
    p.fillRect(QRect(0,0,labelWidth,30),QColor("#232c39"));p.drawText(QRect(6,0,labelWidth-6,30),Qt::AlignVCenter,tr("字幕軌道"));
}
qint64 TimelineWidget::rawTimeAt(int x) const { return (qint64(x)-labelWidth+horizontalScrollBar()->value())*scale; }
qint64 TimelineWidget::targetAt(int x) const { return qBound(qint64(0),rawTimeAt(x),duration); }
void TimelineWidget::mousePressEvent(QMouseEvent *e) {
    if(e->button()!=Qt::LeftButton || e->pos().x()<labelWidth)return;
    setFocus();pointer=pressPoint=e->pos();pressTime=rawTimeAt(pointer.x());moved=false;
    const auto playX=position/scale-horizontalScrollBar()->value()+labelWidth;
    if(seeking && (e->pos().y()<30 || qAbs(pointer.x()-playX)<=7)) {
        mode=Playhead;throttle.invalidate();edgeTimer->start();return;
    }
    int hit=-1;
    for(int i=0;i<items->size();++i) if(cueRect(i).contains(pointer) && (hit<0 || (*items)[i].startMs>=(*items)[hit].startMs))hit=i;
    if(hit>=0) {
        emit subtitleClicked(hit);editRow=hit;original=(*items)[hit];previewStart=original.startMs;previewEnd=original.endMs;previewTrack=original.trackId;
        auto r=cueRect(hit);mode=qAbs(pointer.x()-r.left())<=5?TrimStart:qAbs(pointer.x()-r.right())<=5?TrimEnd:MoveCue;
        validEdit=true;edgeTimer->start();return;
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
void TimelineWidget::updateDrag() {
    if(mode==Idle)return;
    if(mode==Playhead) {
        const auto target=targetAt(pointer.x());setPosition(target);emit previewRequested(target);
        if(!throttle.isValid() || throttle.elapsed()>=50){throttle.start();emit seekRequested(target);}return;
    }
    if(!moved && (pointer-pressPoint).manhattanLength()<QApplication::startDragDistance())return;
    moved=true;
    qint64 delta=rawTimeAt(pointer.x())-pressTime;
    previewStart=original.startMs;previewEnd=original.endMs;previewTrack=original.trackId;
    const qint64 limit=!videoName.isEmpty()?duration:3599999999999LL;
    if(mode==MoveCue) {
        const auto length=original.endMs-original.startMs;
        if(length>limit){validEdit=false;viewport()->update();return;}
        previewStart=qBound(qint64(0),original.startMs+delta,limit-length);
        previewStart=qBound(qint64(0),previewStart+snapDelta(previewStart,previewStart+length,true),limit-length);previewEnd=previewStart+length;
        if(tracks) { int lane=qBound(0,(pointer.y()-32+verticalScrollBar()->value())/34,int(tracks->size())-1);previewTrack=(*tracks)[lane].id; }
    } else if(mode==TrimStart) {
        previewStart=qBound(qint64(0),original.startMs+delta,qMax(qint64(0),qMin(limit,original.endMs-1)));
        previewStart=qBound(qint64(0),previewStart+snapDelta(previewStart,previewStart,false),qMax(qint64(0),qMin(limit,original.endMs-1)));
    } else {
        previewEnd=qBound(original.startMs+1,original.endMs+delta,qMax(original.startMs+1,limit));
        previewEnd=qBound(original.startMs+1,previewEnd+snapDelta(previewEnd,previewEnd,false),qMax(original.startMs+1,limit));
    }
    validEdit=previewStart>=0 && previewEnd>previewStart && previewEnd<=limit;
    emit cuePreviewRequested(editRow,previewStart,previewEnd,previewTrack);viewport()->update();
}
void TimelineWidget::mouseMoveEvent(QMouseEvent *e) {
    pointer=e->pos();
    if(mode!=Idle){updateDrag();return;}
    viewport()->setCursor(Qt::ArrowCursor);
    if(pointer.x()<labelWidth)return;
    for(int row=items->size()-1;row>=0;--row)if(cueRect(row).contains(pointer)){
        auto r=cueRect(row);viewport()->setCursor(qAbs(pointer.x()-r.left())<=5 || qAbs(pointer.x()-r.right())<=5?Qt::SizeHorCursor:Qt::SizeAllCursor);return;
    }
    if(pointer.y()<30)viewport()->setCursor(Qt::PointingHandCursor);
}
void TimelineWidget::mouseReleaseEvent(QMouseEvent *e) {
    if(mode==Idle || e->button()!=Qt::LeftButton)return;
    pointer=e->pos();updateDrag();const auto oldMode=mode;mode=Idle;edgeTimer->stop();
    if(oldMode==Playhead){const auto target=targetAt(pointer.x());emit seekRequested(target);emit previewRequested(target);setPosition(target);}
    else if(moved && validEdit)emit cueEditRequested(editRow,previewStart,previewEnd,previewTrack);
    else if(!moved && seeking)emit seekRequested(targetAt(pointer.x()));
    editRow=-1;moved=false;emit editCancelled();viewport()->update();
}
void TimelineWidget::cancelDrag() { if(mode==Idle)return;mode=Idle;editRow=-1;moved=false;edgeTimer->stop();emit editCancelled();viewport()->update(); }
void TimelineWidget::keyPressEvent(QKeyEvent *e) { if(e->key()==Qt::Key_Escape && mode!=Idle){cancelDrag();e->accept();}else QAbstractScrollArea::keyPressEvent(e); }
void TimelineWidget::edgeScroll() {
    if(mode==Idle)return;
    internalScroll=true;
    const int dx=pointer.x()<labelWidth+20?-16:pointer.x()>viewport()->width()-20?16:0;
    horizontalScrollBar()->setValue(horizontalScrollBar()->value()+dx);
    if(mode!=Playhead){const int dy=pointer.y()<40?-10:pointer.y()>viewport()->height()-20?10:0;verticalScrollBar()->setValue(verticalScrollBar()->value()+dy);}
    internalScroll=false;updateDrag();
}

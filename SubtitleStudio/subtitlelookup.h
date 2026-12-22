#pragma once
#include "subtitlemodel.h"
#include <QVector>
#include <QSet>

// Top track wins. Within a track: latest start, then later document row.
class SubtitleLookup {
    struct Segment { qint64 start; int row; };
    QVector<Segment> segments;
    int cursor = -1;
    struct ActiveEvent { qint64 time; int row; bool start; };
    QVector<ActiveEvent> allEvents;
    QSet<int> activeRows;
    int eventCursor = 0;
    qint64 lastTime = -1;
public:
    void rebuild(const QVector<SubtitleItem> &items, const QVector<SubtitleTrack> &tracks = {});
    QSet<int> findAll(qint64 time);
    int find(qint64 time);
};

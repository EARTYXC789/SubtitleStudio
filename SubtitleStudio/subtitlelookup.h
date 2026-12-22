#pragma once
#include "subtitlemodel.h"
#include <QVector>
#include <QSet>

// Top track wins. Within a track: latest start, then later document row.
class SubtitleLookup {
public:
    // Playhead and displayed-frame timestamps can advance independently.
    class ActiveCursor {
        friend class SubtitleLookup;
        const SubtitleLookup *owner = nullptr;
        quint64 revision = 0;
        QSet<int> rows;
        int nextEvent = 0;
        qint64 lastTime = -1;
    };
private:
    struct Segment { qint64 start; int row; };
    QVector<Segment> segments;
    int cursor = -1;
    struct ActiveEvent { qint64 time; int row; bool start; };
    QVector<ActiveEvent> allEvents;
    ActiveCursor playhead;
    quint64 revision = 0;
public:
    void rebuild(const QVector<SubtitleItem> &items, const QVector<SubtitleTrack> &tracks = {});
    QSet<int> findAll(qint64 time);
    QSet<int> findAll(qint64 time, ActiveCursor &position) const;
    int find(qint64 time);
};

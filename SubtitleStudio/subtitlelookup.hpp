#pragma once
#include "subtitleitem.hpp"
#include <QVector>
#include <algorithm>
#include <set>
#include <tuple>
#include <QHash>
#include <QSet>
#include "subtitletrack.hpp"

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
    void rebuild(const QVector<SubtitleItem> &items, const QVector<SubtitleTrack> &tracks = {}) {
        allEvents.clear(); activeRows.clear(); eventCursor=0; lastTime=-1;
        for (int i=0; i<items.size(); ++i) {
            allEvents.append({items[i].startMs,i,true});
            allEvents.append({items[i].endMs,i,false});
        }
        std::sort(allEvents.begin(),allEvents.end(),[](const ActiveEvent &a,const ActiveEvent &b) {
            return std::make_tuple(a.time,a.start,a.row)<std::make_tuple(b.time,b.start,b.row);
        });
        QHash<quint64, int> ranks;
        for (int i=0; i<tracks.size(); ++i) ranks.insert(tracks[i].id, i);
        std::set<std::tuple<int, qint64, int>> active;
        segments.clear(); cursor = -1;
        for (int i = 0; i < allEvents.size();) {
            const qint64 time = allEvents[i].time;
            do {
                const auto e = allEvents[i++];
                const auto key = std::make_tuple(-ranks.value(items[e.row].trackId, tracks.size()), items[e.row].startMs, e.row);
                if (e.start) active.insert(key); else active.erase(key);
            } while (i < allEvents.size() && allEvents[i].time == time);
            segments.append({time, active.empty() ? -1 : std::get<2>(*active.rbegin())});
        }
    }
    QSet<int> findAll(qint64 time) {
        if (time < lastTime) { activeRows.clear(); eventCursor=0; }
        while (eventCursor < allEvents.size() && allEvents[eventCursor].time <= time) {
            const auto &e=allEvents[eventCursor++];
            if(e.start)activeRows.insert(e.row);else activeRows.remove(e.row);
        }
        lastTime=time; return activeRows;
    }
    int find(qint64 time) {
        // 連續播放先檢查目前與下一區段；任意前後跳轉改用二分搜尋。
        auto contains = [&](int i) { return i >= 0 && i < segments.size() && segments[i].start <= time
            && (i + 1 == segments.size() || time < segments[i + 1].start); };
        if (!contains(cursor)) {
            if (contains(cursor + 1)) ++cursor;
            else cursor = int(std::upper_bound(segments.begin(), segments.end(), time,
                [](qint64 t, const Segment &s) { return t < s.start; }) - segments.begin()) - 1;
        }
        return cursor < 0 ? -1 : segments[cursor].row;
    }
};

#pragma once
#include "subtitleitem.hpp"
#include <QVector>
#include <algorithm>
#include <set>
#include <tuple>
#include <QHash>
#include "subtitletrack.hpp"

// Top track wins. Within a track: latest start, then later document row.
class SubtitleLookup {
    struct Segment { qint64 start; int row; };
    QVector<Segment> segments;
    int cursor = -1;
public:
    void rebuild(const QVector<SubtitleItem> &items, const QVector<SubtitleTrack> &tracks = {}) {
        struct Event { qint64 time; int row; bool start; };
        QVector<Event> events;
        for (int i = 0; i < items.size(); ++i) {
            events.append({items[i].startMs, i, true});
            events.append({items[i].endMs, i, false});
        }
        std::sort(events.begin(), events.end(), [](const Event &a, const Event &b) { return a.time < b.time; });
        QHash<quint64, int> ranks;
        for (int i=0; i<tracks.size(); ++i) ranks.insert(tracks[i].id, i);
        std::set<std::tuple<int, qint64, int>> active;
        segments.clear(); cursor = -1;
        for (int i = 0; i < events.size();) {
            const qint64 time = events[i].time;
            do {
                const auto e = events[i++];
                const auto key = std::make_tuple(-ranks.value(items[e.row].trackId, tracks.size()), items[e.row].startMs, e.row);
                if (e.start) active.insert(key); else active.erase(key);
            } while (i < events.size() && events[i].time == time);
            segments.append({time, active.empty() ? -1 : std::get<2>(*active.rbegin())});
        }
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

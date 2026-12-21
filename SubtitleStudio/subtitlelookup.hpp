#pragma once
#include "subtitleitem.hpp"
#include <QVector>
#include <algorithm>
#include <set>

// 將起訖事件轉成互不重疊的區段；重疊時優先顯示最晚開始的字幕，同起點以原列較後者優先。
class SubtitleLookup {
    struct Segment { qint64 start; int row; };
    QVector<Segment> segments;
    int cursor = -1;
public:
    void rebuild(const QVector<SubtitleItem> &items) {
        struct Event { qint64 time; int row; bool start; };
        QVector<Event> events;
        for (int i = 0; i < items.size(); ++i) {
            events.append({items[i].startMs, i, true});
            events.append({items[i].endMs, i, false});
        }
        std::sort(events.begin(), events.end(), [](const Event &a, const Event &b) { return a.time < b.time; });
        std::set<std::pair<qint64, int>> active;
        segments.clear(); cursor = -1;
        for (int i = 0; i < events.size();) {
            const qint64 time = events[i].time;
            do {
                const auto e = events[i++];
                const auto key = std::make_pair(items[e.row].startMs, e.row);
                if (e.start) active.insert(key); else active.erase(key);
            } while (i < events.size() && events[i].time == time);
            segments.append({time, active.empty() ? -1 : active.rbegin()->second});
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

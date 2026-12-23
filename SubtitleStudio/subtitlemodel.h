#pragma once

#include <QString>
#include <QVector>
#include <QtGlobal>
#include "subtitlestyle.h"

struct SubtitlePlacement {
    enum Anchor {
        TopLeft, Top, TopRight, Left, Center, Right, BottomLeft, Bottom, BottomRight
    };
    bool manual = false;
    qreal x = 0.5;
    qreal y = 0.95;
    Anchor anchor = Bottom;
    qreal width = 0; // Zero uses the inherited safe width and natural box.
    qreal height = 0; // Zero fits the measured text.
    bool wrap = true;

    bool operator==(const SubtitlePlacement &rhs) const {
        return manual == rhs.manual && x == rhs.x && y == rhs.y && anchor == rhs.anchor
            && width == rhs.width && height == rhs.height && wrap == rhs.wrap;
    }
    static constexpr qreal minimumWidth = 0.02;
};

// 以毫秒儲存時間，避免 QTime 的 24 小時限制。
struct SubtitleItem {
    int number = 1;
    qint64 startMs = 0;
    qint64 endMs = 2000;
    QString text;
    quint64 trackId = 1; // SRT imports start on S1; future project formats retain this ID.
    quint64 id = 0; // Stable project identity; independent of display number.
    SubtitleStyleOverride styleOverride;
    SubtitlePlacement placement;
    static QString formatTime(qint64 ms);
    static bool parseTime(const QString &text, qint64 &ms);
};


// Vector order is visual order, top first. IDs survive reorder and are never reused.
struct SubtitleTrack {
    quint64 id = 1;
    QString name = QStringLiteral("S1");
    SubtitleStyleOverride styleOverride;
    bool visible = true;
    bool locked = false;
    bool exportEnabled = true;
};
inline int subtitleTrackIndex(const QVector<SubtitleTrack> &tracks, quint64 id) {
    for (int i=0; i<tracks.size(); ++i) if (tracks[i].id == id) return i;
    return -1;
}

inline bool subtitleTrackNameValid(const QVector<SubtitleTrack> &tracks,
                                  const QString &name, quint64 except = 0, bool preserveLegacyNames = false) {
    if (name.trimmed().isEmpty()) return false;
    if(preserveLegacyNames)return true; // schema 1 accepted duplicates; never remap by name.
    for (const auto &track : tracks)
        if (track.id != except && track.name.trimmed() == name.trimmed()) return false;
    return true;
}

inline QString subtitleTrackLabel(const SubtitleTrack &track) {
    return QString("%1 [#%2]").arg(track.name).arg(track.id);
}

namespace SubtitleTimePolicy {
constexpr qint64 limit = 3600000000000LL;
inline bool valid(qint64 start, qint64 end) {
    return start >= 0 && end > start && end < limit;
}
// No new out-of-media interval: an existing outlier can keep or shrink that interval.
inline bool editAllowed(qint64 start, qint64 end, qint64 oldStart, qint64 oldEnd,
                        qint64 mediaDuration = -1) {
    return valid(start,end) && (mediaDuration < 0 || end <= mediaDuration
        || (start == oldStart && end == oldEnd)
        || (oldEnd > mediaDuration && end <= oldEnd
            && qMax(start,mediaDuration) >= qMax(oldStart,mediaDuration)));
}
}

// Shared preview/export priority: top track, latest start, later document row.
bool subtitlePriorityBefore(int trackA, qint64 startA, int rowA, int trackB, qint64 startB, int rowB);

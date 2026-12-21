#pragma once
#include <QtGlobal>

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

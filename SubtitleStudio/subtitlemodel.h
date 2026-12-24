#pragma once

#include <QColor>
#include <QFont>
#include <QHash>
#include <QMap>
#include <QSet>
#include <QString>
#include <QVariant>
#include <QVector>
#include <QtGlobal>

namespace StudioVersion {
inline constexpr const char *number = "2.3.2";
inline constexpr const char *display = "v2.3.2-beta";
}

// Stable across project reloads and track reordering, without a schema field.
inline QColor subtitleTrackColor(quint64 id) {
    return QColor::fromHsv(int((id % 360 * 137) % 360), 155, 245);
}

struct SubtitleStyle {
    QString family = QStringLiteral("Sans Serif");
    int size = 36;
    QFont::Weight weight = QFont::DemiBold;
    QColor textColor = Qt::white;
    QColor outlineColor = Qt::black;
    qreal outlineWidth = 3;
    Qt::Alignment horizontalAlignment = Qt::AlignHCenter;
    qreal position = 0.5;
    qreal lineSpacing = 4;
    qreal trackSpacing = 12;
    qreal horizontalPadding = 12;
    qreal verticalPadding = 6;
    qreal safeHorizontal = 0.05;
    qreal safeVertical = 0.05;
    bool italic = false;
    bool underline = false;
    bool strikeOut = false;
    qreal letterSpacing = 0;
    Qt::Alignment verticalAlignment = Qt::AlignVCenter;
    QColor backgroundColor = Qt::transparent;
    qreal backgroundPadding = 0;
    qreal backgroundRadius = 0;
    QColor shadowColor = Qt::transparent;
    qreal shadowX = 0;
    qreal shadowY = 0;
    qreal shadowBlur = 0;
    bool operator==(const SubtitleStyle &rhs) const;
};

// Presence in the map is independent of the value (including zero and false).
using SubtitleStyleOverride = QMap<QString, QVariant>;

namespace SubtitleStyles {
enum class Type { Family, Integer, Decimal, Boolean, Color, Horizontal, Vertical };
struct Property {
    const char *key;
    const char *label;
    Type type;
    qreal minimum, maximum;
    QVariant (*read)(const SubtitleStyle &);
    void (*write)(SubtitleStyle &, const QVariant &);
};
const QVector<Property> &properties();
bool valid(const Property &property, const QVariant &value);
SubtitleStyle resolve(const SubtitleStyle &base, const SubtitleStyleOverride &overrides);
SubtitleStyleOverride all(const SubtitleStyle &style);
}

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
    for (int i = 0; i < tracks.size(); ++i) if (tracks[i].id == id) return i;
    return -1;
}

// 值為目前的 0 起算軌道順位，各呼叫端決定未知 ID 的預設值。
QHash<quint64, int> subtitleTrackRanks(const QVector<SubtitleTrack> &tracks);

inline bool subtitleTrackNameValid(const QVector<SubtitleTrack> &tracks,
                                   const QString &name, quint64 except = 0, bool preserveLegacyNames = false) {
    if (name.trimmed().isEmpty()) return false;
    if (preserveLegacyNames) return true; // schema 1 accepted duplicates; never remap by name.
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
    return valid(start, end) && (mediaDuration < 0 || end <= mediaDuration
        || (start == oldStart && end == oldEnd)
        || (oldEnd > mediaDuration && end <= oldEnd
            && qMax(start, mediaDuration) >= qMax(oldStart, mediaDuration)));
}
}

// Shared preview/export priority: top track, latest start, later document row.
bool subtitlePriorityBefore(int trackA, qint64 startA, int rowA, int trackB, qint64 startB, int rowB);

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

#include "subtitlemodel.h"

#include <QHash>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>
#include <set>
#include <tuple>
#include <type_traits>

namespace {
template<auto member>
SubtitleStyles::Property property(const char *key, const char *label, SubtitleStyles::Type type,
                                  qreal min = 0, qreal max = 0)
{
    return {key, label, type, min, max,
        [](const SubtitleStyle &style) -> QVariant {
            using Value = std::decay_t<decltype(style.*member)>;
            if constexpr (std::is_same_v<Value, Qt::Alignment> || std::is_enum_v<Value>)
                return int(style.*member);
            else
                return QVariant::fromValue(style.*member);
        },
        [](SubtitleStyle &style, const QVariant &value) {
            using Value = std::decay_t<decltype(style.*member)>;
            if constexpr (std::is_same_v<Value, Qt::Alignment>)
                style.*member = static_cast<Qt::AlignmentFlag>(value.toInt());
            else if constexpr (std::is_enum_v<Value>)
                style.*member = static_cast<Value>(value.toInt());
            else
                style.*member = value.value<Value>();
        }};
}
}

const QVector<SubtitleStyles::Property> &SubtitleStyles::properties()
{
    static const QVector<Property> fields{
        property<&SubtitleStyle::family>("family", "字型", Type::Family),
        property<&SubtitleStyle::size>("size", "字級", Type::Integer, 12, 96),
        property<&SubtitleStyle::weight>("weight", "字重", Type::Integer, 1, 1000),
        property<&SubtitleStyle::textColor>("textColor", "文字色與透明度", Type::Color),
        property<&SubtitleStyle::outlineColor>("outlineColor", "描邊色與透明度", Type::Color),
        property<&SubtitleStyle::outlineWidth>("outlineWidth", "描邊寬度", Type::Decimal, 0, 24),
        property<&SubtitleStyle::horizontalAlignment>("horizontalAlignment", "水平對齊", Type::Horizontal),
        property<&SubtitleStyle::position>("position", "自動水平位置", Type::Decimal, 0, 1),
        property<&SubtitleStyle::lineSpacing>("lineSpacing", "行距", Type::Decimal, 0, 108),
        property<&SubtitleStyle::trackSpacing>("trackSpacing", "堆疊間距", Type::Decimal, 0, 108),
        property<&SubtitleStyle::horizontalPadding>("horizontalPadding", "水平內距", Type::Decimal, 0, 108),
        property<&SubtitleStyle::verticalPadding>("verticalPadding", "垂直內距", Type::Decimal, 0, 108),
        property<&SubtitleStyle::safeHorizontal>("safeHorizontal", "水平安全邊界", Type::Decimal, 0, 0.45),
        property<&SubtitleStyle::safeVertical>("safeVertical", "垂直安全邊界", Type::Decimal, 0, 0.45),
        property<&SubtitleStyle::italic>("italic", "斜體", Type::Boolean),
        property<&SubtitleStyle::underline>("underline", "底線", Type::Boolean),
        property<&SubtitleStyle::strikeOut>("strikeOut", "刪除線", Type::Boolean),
        property<&SubtitleStyle::letterSpacing>("letterSpacing", "字距", Type::Decimal, -6, 48),
        property<&SubtitleStyle::verticalAlignment>("verticalAlignment", "垂直對齊", Type::Vertical),
        property<&SubtitleStyle::backgroundColor>("backgroundColor", "背景色與透明度", Type::Color),
        property<&SubtitleStyle::backgroundPadding>("backgroundPadding", "背景內距", Type::Decimal, 0, 48),
        property<&SubtitleStyle::backgroundRadius>("backgroundRadius", "背景圓角", Type::Decimal, 0, 48),
        property<&SubtitleStyle::shadowColor>("shadowColor", "陰影色與透明度", Type::Color),
        property<&SubtitleStyle::shadowX>("shadowX", "陰影水平偏移", Type::Decimal, -48, 48),
        property<&SubtitleStyle::shadowY>("shadowY", "陰影垂直偏移", Type::Decimal, -48, 48),
        property<&SubtitleStyle::shadowBlur>("shadowBlur", "陰影模糊", Type::Decimal, 0, 12),
    };
    return fields;
}

bool SubtitleStyles::valid(const Property &field, const QVariant &value)
{
    switch (field.type) {
    case Type::Family: {
        const auto family = value.toString();
        if (family.trimmed().isEmpty() || family.size() > 128) return false;
        for (const auto ch : family) if (ch.category() == QChar::Other_Control) return false;
        return true;
    }
    case Type::Color: return value.value<QColor>().isValid();
    case Type::Boolean: return value.typeId() == QMetaType::Bool;
    case Type::Horizontal:
    case Type::Vertical:
    case Type::Integer:
    case Type::Decimal: {
        bool ok = false;
        const auto n = value.toDouble(&ok);
        if (!ok || !std::isfinite(n)) return false;
        if (field.type == Type::Horizontal)
            return n == Qt::AlignLeft || n == Qt::AlignHCenter || n == Qt::AlignRight;
        if (field.type == Type::Vertical)
            return n == Qt::AlignTop || n == Qt::AlignVCenter || n == Qt::AlignBottom;
        return n >= field.minimum && n <= field.maximum
            && (field.type == Type::Decimal || n == std::floor(n));
    }
    }
    return false;
}

SubtitleStyle SubtitleStyles::resolve(const SubtitleStyle &base, const SubtitleStyleOverride &overrides)
{
    auto style = base;
    for (const auto &field : properties()) {
        const auto entry = overrides.constFind(QLatin1String(field.key));
        if (entry != overrides.cend()) field.write(style, entry.value());
    }
    return style;
}

SubtitleStyleOverride SubtitleStyles::all(const SubtitleStyle &style)
{
    SubtitleStyleOverride values;
    for (const auto &field : properties()) values.insert(QLatin1String(field.key), field.read(style));
    return values;
}

bool SubtitleStyle::operator==(const SubtitleStyle &rhs) const
{
    for (const auto &field : SubtitleStyles::properties()) {
        if (field.read(*this) != field.read(rhs)) return false;
    }
    return true;
}

QString SubtitleItem::formatTime(qint64 ms)
{
    return QStringLiteral("%1:%2:%3,%4")
        .arg(ms / 3600000, 2, 10, QLatin1Char('0'))
        .arg(ms / 60000 % 60, 2, 10, QLatin1Char('0'))
        .arg(ms / 1000 % 60, 2, 10, QLatin1Char('0'))
        .arg(ms % 1000, 3, 10, QLatin1Char('0'));
}

bool SubtitleItem::parseTime(const QString &text, qint64 &ms)
{
    static const QRegularExpression pattern(QStringLiteral("^(\\d{2,6}):([0-5]\\d):([0-5]\\d)[,.](\\d{3})$"));
    const auto match = pattern.match(text.trimmed());
    if (!match.hasMatch()) return false;
    ms = match.captured(1).toLongLong() * 3600000
        + match.captured(2).toLongLong() * 60000
        + match.captured(3).toLongLong() * 1000 + match.captured(4).toLongLong();
    return true;
}

QHash<quint64, int> subtitleTrackRanks(const QVector<SubtitleTrack> &tracks)
{
    QHash<quint64, int> ranks;
    ranks.reserve(tracks.size());
    for (int rank = 0; rank < tracks.size(); ++rank) {
        ranks.insert(tracks.at(rank).id, rank);
    }
    return ranks;
}

bool subtitlePriorityBefore(int trackA, qint64 startA, int rowA, int trackB, qint64 startB, int rowB)
{
    if (trackA != trackB) return trackA < trackB;
    if (startA != startB) return startA > startB;
    return rowA > rowB;
}

void SubtitleLookup::rebuild(const QVector<SubtitleItem> &items, const QVector<SubtitleTrack> &tracks)
{
    allEvents.clear();
    ++revision;
    for (int i = 0; i < items.size(); ++i) {
        allEvents.append({items[i].startMs, i, true});
        allEvents.append({items[i].endMs, i, false});
    }
    // 同一毫秒先移除結束事件，再加入開始事件，符合半開區間 [startMs, endMs)。
    std::sort(allEvents.begin(), allEvents.end(), [](const ActiveEvent &a, const ActiveEvent &b) {
        return std::make_tuple(a.time, a.start, a.row) < std::make_tuple(b.time, b.start, b.row);
    });
    const auto ranks = subtitleTrackRanks(tracks);
    std::set<std::tuple<int, qint64, int>> active;
    segments.clear();
    cursor = -1;
    for (int i = 0; i < allEvents.size();) {
        const qint64 time = allEvents[i].time;
        do {
            const auto e = allEvents[i++];
            const auto key = std::make_tuple(-ranks.value(items[e.row].trackId, tracks.size()), items[e.row].startMs, e.row);
            if (e.start) active.insert(key);
            else active.erase(key);
        } while (i < allEvents.size() && allEvents[i].time == time);
        segments.append({time, active.empty() ? -1 : std::get<2>(*active.rbegin())});
    }
}

QSet<int> SubtitleLookup::findAll(qint64 time)
{
    return findAll(time, playhead);
}

QSet<int> SubtitleLookup::findAll(qint64 time, ActiveCursor &position) const
{
    // 向後定位或資料重建時重新掃描，避免沿用上一版模型的活動列號。
    if (position.owner != this || position.revision != revision || time < position.lastTime) {
        position.owner = this;
        position.revision = revision;
        position.rows.clear();
        position.nextEvent = 0;
    }
    while (position.nextEvent < allEvents.size() && allEvents[position.nextEvent].time <= time) {
        const auto &e = allEvents[position.nextEvent++];
        if (e.start) position.rows.insert(e.row);
        else position.rows.remove(e.row);
    }
    position.lastTime = time;
    return position.rows;
}

int SubtitleLookup::find(qint64 time)
{
    // 連續播放先檢查目前與下一區段；任意前後跳轉改用二分搜尋。
    auto contains = [&](int i) {
        return i >= 0 && i < segments.size() && segments[i].start <= time
            && (i + 1 == segments.size() || time < segments[i + 1].start);
    };
    if (!contains(cursor)) {
        if (contains(cursor + 1)) ++cursor;
        else cursor = int(std::upper_bound(segments.begin(), segments.end(), time,
            [](qint64 t, const Segment &s) { return t < s.start; }) - segments.begin()) - 1;
    }
    return cursor < 0 ? -1 : segments[cursor].row;
}

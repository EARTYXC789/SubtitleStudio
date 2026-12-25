#include "subtitlemodel.h"

#include <QRegularExpression>
#include <algorithm>
#include <cmath>
#include <set>
#include <tuple>
#include <type_traits>

namespace {

// 以編譯期成員指標生成樣式欄位的讀取與寫入函式，統一處理列舉／對齊旗標與一般值型別轉換。
template<auto member>
SubtitleStyles::Property makeProperty(const char *key,
                                      const char *label,
                                      SubtitleStyles::Type type,
                                      qreal min = 0,
                                      qreal max = 0)
{
    return {
        key,
        label,
        type,
        min,
        max,
        [](const SubtitleStyle &style) -> QVariant {
            using Value = std::decay_t<decltype(style.*member)>;
            if constexpr (std::is_same_v<Value, Qt::Alignment> || std::is_enum_v<Value>) {
                return int(style.*member);
            } else {
                return QVariant::fromValue(style.*member);
            }
        },
        [](SubtitleStyle &style, const QVariant &value) {
            using Value = std::decay_t<decltype(style.*member)>;
            if constexpr (std::is_same_v<Value, Qt::Alignment>) {
                style.*member = static_cast<Qt::AlignmentFlag>(value.toInt());
            } else if constexpr (std::is_enum_v<Value>) {
                style.*member = static_cast<Value>(value.toInt());
            } else {
                style.*member = value.value<Value>();
            }
        }
    };
}

} // namespace

// ============================================================================
// SubtitleStyles 樣式欄位註冊、驗證與繼承解析
// ============================================================================

const QVector<SubtitleStyles::Property> &SubtitleStyles::properties()
{
    // 注意：前 14 個欄位順序對應 SSP Schema 1 舊版樣式表，不可任意重排以維持向下相容。
    static const QVector<Property> fields{
        makeProperty<&SubtitleStyle::family>("family", "字型", Type::Family),
        makeProperty<&SubtitleStyle::size>("size", "字級", Type::Integer, 12, 96),
        makeProperty<&SubtitleStyle::weight>("weight", "字體粗細", Type::Integer, 1, 1000),
        makeProperty<&SubtitleStyle::textColor>("textColor", "文字顏色與透明度", Type::Color),
        makeProperty<&SubtitleStyle::outlineColor>("outlineColor", "描邊顏色與透明度", Type::Color),
        makeProperty<&SubtitleStyle::outlineWidth>("outlineWidth", "描邊寬度", Type::Decimal, 0, 24),
        makeProperty<&SubtitleStyle::horizontalAlignment>("horizontalAlignment", "水平對齊", Type::Horizontal),
        makeProperty<&SubtitleStyle::position>("position", "自動模式水平位置", Type::Decimal, 0, 1),
        makeProperty<&SubtitleStyle::lineSpacing>("lineSpacing", "行距", Type::Decimal, 0, 108),
        makeProperty<&SubtitleStyle::trackSpacing>("trackSpacing", "堆疊間距", Type::Decimal, 0, 108),
        makeProperty<&SubtitleStyle::horizontalPadding>("horizontalPadding", "水平內距", Type::Decimal, 0, 108),
        makeProperty<&SubtitleStyle::verticalPadding>("verticalPadding", "垂直內距", Type::Decimal, 0, 108),
        makeProperty<&SubtitleStyle::safeHorizontal>("safeHorizontal", "水平安全邊界", Type::Decimal, 0, 0.45),
        makeProperty<&SubtitleStyle::safeVertical>("safeVertical", "垂直安全邊界", Type::Decimal, 0, 0.45),
        makeProperty<&SubtitleStyle::italic>("italic", "斜體", Type::Boolean),
        makeProperty<&SubtitleStyle::underline>("underline", "底線", Type::Boolean),
        makeProperty<&SubtitleStyle::strikeOut>("strikeOut", "刪除線", Type::Boolean),
        makeProperty<&SubtitleStyle::letterSpacing>("letterSpacing", "字距", Type::Decimal, -6, 48),
        makeProperty<&SubtitleStyle::verticalAlignment>("verticalAlignment", "垂直對齊", Type::Vertical),
        makeProperty<&SubtitleStyle::backgroundColor>("backgroundColor", "背景顏色與透明度", Type::Color),
        makeProperty<&SubtitleStyle::backgroundPadding>("backgroundPadding", "背景框內距", Type::Decimal, 0, 48),
        makeProperty<&SubtitleStyle::backgroundRadius>("backgroundRadius", "背景框圓角", Type::Decimal, 0, 48),
        makeProperty<&SubtitleStyle::shadowColor>("shadowColor", "陰影顏色與透明度", Type::Color),
        makeProperty<&SubtitleStyle::shadowX>("shadowX", "陰影水平偏移", Type::Decimal, -48, 48),
        makeProperty<&SubtitleStyle::shadowY>("shadowY", "陰影垂直偏移", Type::Decimal, -48, 48),
        makeProperty<&SubtitleStyle::shadowBlur>("shadowBlur", "陰影模糊", Type::Decimal, 0, 12),
    };
    return fields;
}

bool SubtitleStyles::valid(const Property &field, const QVariant &value)
{
    switch (field.type) {
    case Type::Family: {
        const QString family = value.toString();
        if (family.trimmed().isEmpty() || family.size() > 128) {
            return false;
        }
        for (const QChar ch : family) {
            if (ch.category() == QChar::Other_Control) {
                return false;
            }
        }
        return true;
    }
    case Type::Color:
        return value.value<QColor>().isValid();

    case Type::Boolean:
        return value.typeId() == QMetaType::Bool;

    case Type::Horizontal:
    case Type::Vertical:
    case Type::Integer:
    case Type::Decimal: {
        bool ok = false;
        const double number = value.toDouble(&ok);
        if (!ok || !std::isfinite(number)) {
            return false;
        }
        if (field.type == Type::Horizontal) {
            return number == Qt::AlignLeft || number == Qt::AlignHCenter || number == Qt::AlignRight;
        }
        if (field.type == Type::Vertical) {
            return number == Qt::AlignTop || number == Qt::AlignVCenter || number == Qt::AlignBottom;
        }
        const bool withinRange = (number >= field.minimum && number <= field.maximum);
        const bool integerAligned = (field.type == Type::Decimal || number == std::floor(number));
        return withinRange && integerAligned;
    }
    }
    return false;
}

SubtitleStyle SubtitleStyles::resolve(const SubtitleStyle &base, const SubtitleStyleOverride &overrides)
{
    // 快速路徑：絕大多數軌道與字幕無個別覆寫時，直接回傳基底樣式，省去 26 次 QMap 查找。
    if (overrides.isEmpty()) {
        return base;
    }

    SubtitleStyle resolved = base;
    for (const auto &field : properties()) {
        const auto entry = overrides.constFind(QLatin1String(field.key));
        if (entry != overrides.cend()) {
            field.write(resolved, entry.value());
        }
    }
    return resolved;
}

SubtitleStyle SubtitleStyles::resolveLayered(const SubtitleStyle &projectStyle,
                                             const SubtitleStyleOverride &trackOverrides,
                                             const SubtitleStyleOverride &cueOverrides)
{
    return resolve(resolve(projectStyle, trackOverrides), cueOverrides);
}

SubtitleStyleOverride SubtitleStyles::all(const SubtitleStyle &style)
{
    SubtitleStyleOverride values;
    for (const auto &field : properties()) {
        values.insert(QLatin1String(field.key), field.read(style));
    }
    return values;
}

// 直接逐欄位比對結構體成員，避免透過 QVariant 裝箱造成大量暫時物件配置。
bool SubtitleStyle::operator==(const SubtitleStyle &rhs) const
{
    return size == rhs.size
        && weight == rhs.weight
        && horizontalAlignment == rhs.horizontalAlignment
        && verticalAlignment == rhs.verticalAlignment
        && italic == rhs.italic
        && underline == rhs.underline
        && strikeOut == rhs.strikeOut
        && outlineWidth == rhs.outlineWidth
        && position == rhs.position
        && lineSpacing == rhs.lineSpacing
        && trackSpacing == rhs.trackSpacing
        && horizontalPadding == rhs.horizontalPadding
        && verticalPadding == rhs.verticalPadding
        && safeHorizontal == rhs.safeHorizontal
        && safeVertical == rhs.safeVertical
        && letterSpacing == rhs.letterSpacing
        && backgroundPadding == rhs.backgroundPadding
        && backgroundRadius == rhs.backgroundRadius
        && shadowX == rhs.shadowX
        && shadowY == rhs.shadowY
        && shadowBlur == rhs.shadowBlur
        && textColor == rhs.textColor
        && outlineColor == rhs.outlineColor
        && backgroundColor == rhs.backgroundColor
        && shadowColor == rhs.shadowColor
        && family == rhs.family;
}

// ============================================================================
// 時間字串轉換與軌道順位工具
// ============================================================================

QString SubtitleItem::formatTime(qint64 ms)
{
    const qint64 clampedMs = qMax(qint64(0), ms);
    return QStringLiteral("%1:%2:%3,%4")
        .arg(clampedMs / 3600000, 2, 10, QLatin1Char('0'))
        .arg((clampedMs / 60000) % 60, 2, 10, QLatin1Char('0'))
        .arg((clampedMs / 1000) % 60, 2, 10, QLatin1Char('0'))
        .arg(clampedMs % 1000, 3, 10, QLatin1Char('0'));
}

bool SubtitleItem::parseTime(const QString &text, qint64 &ms)
{
    // 支援 2~6 位數小時，並相容逗號與小數點兩種毫秒分隔符。
    static const QRegularExpression pattern(
        QStringLiteral("^(\\d{2,6}):([0-5]\\d):([0-5]\\d)[,.](\\d{3})$"));

    const QRegularExpressionMatch match = pattern.match(text.trimmed());
    if (!match.hasMatch()) {
        return false;
    }

    ms = match.captured(1).toLongLong() * 3600000
       + match.captured(2).toLongLong() * 60000
       + match.captured(3).toLongLong() * 1000
       + match.captured(4).toLongLong();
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

bool subtitlePriorityBefore(int trackA, qint64 startA, int rowA,
                            int trackB, qint64 startB, int rowB)
{
    if (trackA != trackB) {
        return trackA < trackB;
    }
    if (startA != startB) {
        return startA > startB;
    }
    return rowA > rowB;
}

// ============================================================================
// SubtitleLookup 時間區段與活動事件掃描索引
// ============================================================================

void SubtitleLookup::rebuild(const QVector<SubtitleItem> &items,
                             const QVector<SubtitleTrack> &tracks)
{
    allEvents.clear();
    allEvents.reserve(items.size() * 2);
    ++revision;

    for (int row = 0; row < items.size(); ++row) {
        allEvents.append({items[row].startMs, row, true});
        allEvents.append({items[row].endMs, row, false});
    }

    // 同一毫秒先處理結束事件（start=false），再處理開始事件（start=true），嚴格遵守半開區間 [startMs, endMs)。
    std::sort(allEvents.begin(), allEvents.end(), [](const ActiveEvent &a, const ActiveEvent &b) {
        return std::make_tuple(a.time, a.start, a.row) < std::make_tuple(b.time, b.start, b.row);
    });

    const QHash<quint64, int> ranks = subtitleTrackRanks(tracks);
    const int fallbackRank = int(tracks.size());

    // 以 (-trackRank, startMs, row) 排序，讓集合尾端（rbegin）永遠對應最高優先順位的活動字幕列。
    std::set<std::tuple<int, qint64, int>> active;
    segments.clear();
    segments.reserve(allEvents.size());
    cursor = -1;

    for (qsizetype i = 0; i < allEvents.size();) {
        const qint64 eventTime = allEvents[i].time;
        do {
            const ActiveEvent event = allEvents[i++];
            const int trackRank = ranks.value(items[event.row].trackId, fallbackRank);
            const auto key = std::make_tuple(-trackRank, items[event.row].startMs, event.row);
            if (event.start) {
                active.insert(key);
            } else {
                active.erase(key);
            }
        } while (i < allEvents.size() && allEvents[i].time == eventTime);

        const int topRow = active.empty() ? -1 : std::get<2>(*active.rbegin());
        segments.append({eventTime, topRow});
    }
}

QSet<int> SubtitleLookup::findAll(qint64 time)
{
    return findAll(time, playhead);
}

QSet<int> SubtitleLookup::findAll(qint64 time, ActiveCursor &position) const
{
    // 模型已重建、游標隸屬變更或時間向後跳轉時，重設游標從頭掃描，避免殘留舊活動列號。
    if (position.owner != this || position.revision != revision || time < position.lastTime) {
        position.owner = this;
        position.revision = revision;
        position.rows.clear();
        position.nextEvent = 0;
    }

    while (position.nextEvent < allEvents.size() && allEvents[position.nextEvent].time <= time) {
        const ActiveEvent &event = allEvents[position.nextEvent++];
        if (event.start) {
            position.rows.insert(event.row);
        } else {
            position.rows.remove(event.row);
        }
    }

    position.lastTime = time;
    return position.rows;
}

int SubtitleLookup::find(qint64 time)
{
    const auto containsTime = [&](int segmentIndex) {
        return segmentIndex >= 0
            && segmentIndex < segments.size()
            && segments[segmentIndex].start <= time
            && (segmentIndex + 1 == segments.size() || time < segments[segmentIndex + 1].start);
    };

    // 連續播放時優先檢查目前區段與下一區段（O(1)）；任意跳轉時退回二分搜尋（O(log N)）。
    if (!containsTime(cursor)) {
        if (containsTime(cursor + 1)) {
            ++cursor;
        } else {
            const auto upper = std::upper_bound(
                segments.cbegin(), segments.cend(), time,
                [](qint64 targetTime, const Segment &segment) { return targetTime < segment.start; });
            cursor = int(upper - segments.cbegin()) - 1;
        }
    }
    return cursor < 0 ? -1 : segments[cursor].row;
}

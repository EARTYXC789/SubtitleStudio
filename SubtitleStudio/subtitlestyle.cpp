#include "subtitlestyle.h"

#include <cmath>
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

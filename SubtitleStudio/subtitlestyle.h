#pragma once

#include <QColor>
#include <QFont>
#include <QMap>
#include <QString>
#include <QVariant>
#include <QVector>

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

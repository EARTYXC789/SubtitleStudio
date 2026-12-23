#pragma once

#include <QColor>
#include <QFont>
#include <QString>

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
    bool operator==(const SubtitleStyle &rhs) const {
        return family == rhs.family && size == rhs.size && weight == rhs.weight
            && textColor == rhs.textColor && outlineColor == rhs.outlineColor
            && outlineWidth == rhs.outlineWidth && horizontalAlignment == rhs.horizontalAlignment
            && position == rhs.position && lineSpacing == rhs.lineSpacing
            && trackSpacing == rhs.trackSpacing && horizontalPadding == rhs.horizontalPadding
            && verticalPadding == rhs.verticalPadding && safeHorizontal == rhs.safeHorizontal
            && safeVertical == rhs.safeVertical;
    }
};

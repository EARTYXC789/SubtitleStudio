#pragma once

#include <QColor>
#include <QFont>
#include <QImage>
#include <QPointF>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QVector>
#include <memory>

class QPainter;
class QTextLayout;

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
};

struct RenderCaption {
    QString text;
    QColor color; // Editor guide only.
    quint64 id = 0;
    bool operator==(const RenderCaption &other) const {
        return text == other.text && color == other.color && id == other.id;
    }
};

struct SubtitleLayout {
    struct Box {
        RenderCaption caption;
        QRectF rect;
        QVector<std::shared_ptr<QTextLayout>> paragraphs;
        QPointF paintOffset;
    };
    QSizeF reference;
    QVector<Box> boxes;
    bool overflow = false;
};

namespace SubtitleRenderer {
// Display space is square-pixel and always 1080 units high. A storage raster
// may have a different width/height ratio when the video has non-square pixels.
SubtitleLayout layout(double displayAspect, const SubtitleStyle &style,
                      const QVector<RenderCaption> &captions);
void paint(QPainter &painter, const SubtitleLayout &layout, const QRectF &target);
QImage rasterize(const SubtitleLayout &layout, const QSize &storageSize);
void paintGuides(QPainter &painter, const SubtitleLayout &layout, const QRectF &videoRect,
                 const QVector<quint64> &selected);
QRectF fit(const QRectF &area, double displayAspect);
}

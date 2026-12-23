#pragma once

#include "subtitlemodel.h"
#include <QGlyphRun>
#include <QImage>
#include <QPointF>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QStringList>
#include <QVector>
#include <memory>
#include <optional>

class QPainter;
class QTextLayout;

struct RenderCaption {
    QString text;
    QColor color; // Editor guide only.
    quint64 id = 0;
    std::optional<SubtitleStyle> resolvedStyle;
    SubtitlePlacement placement;
    bool editable = true;
    bool operator==(const RenderCaption &other) const {
        return text == other.text && color == other.color && id == other.id
            && resolvedStyle == other.resolvedStyle && placement == other.placement
            && editable == other.editable;
    }
};

struct SubtitleLayout {
    struct Box {
        RenderCaption caption;
        QRectF rect;
        QVector<std::shared_ptr<QTextLayout>> paragraphs;
        QPointF paintOffset;
        QVector<QGlyphRun> shadowGlyphs;
        QSizeF measureSpace;
        QString actualFamily;
    };
    QSizeF reference;
    QVector<Box> boxes;
    bool overflow = false;
    bool positionClamped = false;
    QStringList fontSubstitutions;
};

namespace SubtitleRenderer {
inline constexpr qreal referenceHeight = 1080;
RenderCaption resolve(const SubtitleItem &cue, const SubtitleTrack &track,
                      const SubtitleStyle &project, QColor guideColor = {});
QPointF anchorFraction(SubtitlePlacement::Anchor anchor);
QPointF anchorPosition(const QRectF &box, SubtitlePlacement::Anchor anchor);
QPointF toReference(const QPointF &point, const QRectF &videoRect, const QSizeF &space);
QRectF toWidget(const QRectF &box, const QRectF &videoRect, const QSizeF &space);
// Display space is square-pixel and always 1080 units high. A storage raster
// may have a different width/height ratio when the video has non-square pixels.
SubtitleLayout layout(double displayAspect, const SubtitleStyle &style,
                      const QVector<RenderCaption> &captions, const SubtitleLayout *previous = nullptr);
void paint(QPainter &painter, const SubtitleLayout &layout, const QRectF &target);
QImage rasterize(const SubtitleLayout &layout, const QSize &storageSize);
void paintGuides(QPainter &painter, const SubtitleLayout &layout, const QRectF &videoRect,
                 const QVector<quint64> &selected);
QRectF fit(const QRectF &area, double displayAspect);
}

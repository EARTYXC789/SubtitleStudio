#include "subtitlerenderer.h"

#include <QGlyphRun>
#include <QPainter>
#include <QPen>
#include <QTextCharFormat>
#include <QTextLayout>
#include <QTextOption>
#include <cmath>
#include <utility>

namespace {
constexpr qreal referenceHeight = 1080;
constexpr qsizetype maxCaptionCharacters = 65536;
constexpr qint64 maxRasterPixels = 33554432;

bool measure(SubtitleLayout::Box &box, const QFont &font, const SubtitleStyle &style,
             const QSizeF &space)
{
    if (box.caption.text.size() > maxCaptionCharacters) return false;
    // Account for glyph bearings and the stroked outline at both edges.
    const qreal padX = qMax(style.horizontalPadding, qreal(font.pixelSize()) / 3) + style.outlineWidth;
    const qreal padY = style.verticalPadding + style.outlineWidth;
    const qreal lineWidth = space.width() - 2 * padX;
    if (lineWidth < 1 || space.height() < 2 * padY) return false;

    QTextOption option;
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    option.setAlignment(Qt::AlignLeft | Qt::AlignAbsolute);
    QTextCharFormat format;
    format.setForeground(style.textColor);
    if (style.outlineWidth > 0)
        format.setTextOutline(QPen(style.outlineColor, style.outlineWidth, Qt::SolidLine,
                                   Qt::RoundCap, Qt::RoundJoin));
    QString text = box.caption.text;
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(QChar('\r'), QChar('\n'));
    text.replace(QChar(0x2028), QChar('\n'));
    text.replace(QChar(0x2029), QChar('\n'));

    qreal y = padY;
    qreal widest = 0;
    for (const auto &paragraph : text.split(QChar('\n'))) {
        // A layout for a single space preserves the line height of an empty paragraph.
        auto run = std::make_shared<QTextLayout>(paragraph.isEmpty() ? QStringLiteral(" ") : paragraph, font);
        run->setTextOption(option);
        run->setFormats({QTextLayout::FormatRange{0, int(run->text().size()), format}});
        run->setCacheEnabled(true);
        run->beginLayout();
        bool tooLarge = false;
        for (auto line = run->createLine(); line.isValid(); line = run->createLine()) {
            line.setLineWidth(lineWidth);
            const auto width = line.naturalTextWidth();
            if (width > lineWidth || y + line.height() + padY > space.height()) {
                tooLarge = true;
                break;
            }
            line.setPosition(QPointF(padX, y));
            widest = qMax(widest, width);
            y += line.height() + style.lineSpacing;
        }
        run->endLayout();
        if (tooLarge) return false;
        box.paragraphs.append(std::move(run));
    }
    QRectF extent(0, 0, widest + 2 * padX, y - style.lineSpacing + padY);
    const qreal stroke = style.outlineWidth / 2;
    for (const auto &run : box.paragraphs) {
        for (int i = 0; i < run->lineCount(); ++i) {
            auto line = run->lineAt(i);
            const auto slack = widest - line.naturalTextWidth();
            const auto offset = style.horizontalAlignment.testFlag(Qt::AlignRight) ? slack
                              : style.horizontalAlignment.testFlag(Qt::AlignHCenter) ? slack / 2 : 0;
            line.setPosition(QPointF(padX + offset, line.y()));
            for (const auto &glyphs : line.glyphRuns()) {
                const auto ink = glyphs.boundingRect();
                if (ink.isValid()) extent = extent.united(ink.adjusted(-stroke,-stroke,stroke,stroke));
            }
        }
    }
    if (extent.width() > space.width() || extent.height() > space.height()) return false;
    box.paintOffset = -extent.topLeft();
    box.rect = QRectF(QPointF(), extent.size());
    return true;
}

void enterReference(QPainter &painter, const SubtitleLayout &layout, const QRectF &target)
{
    painter.setClipRect(target, Qt::IntersectClip);
    painter.translate(target.topLeft());
    painter.scale(target.width() / layout.reference.width(), target.height() / layout.reference.height());
}
}

SubtitleLayout SubtitleRenderer::layout(double displayAspect, const SubtitleStyle &style,
                                        const QVector<RenderCaption> &captions)
{
    SubtitleLayout result;
    if (!std::isfinite(displayAspect) || displayAspect <= 0) {
        result.overflow = !captions.isEmpty();
        return result;
    }
    result.reference = QSizeF(referenceHeight * displayAspect, referenceHeight);
    const QRectF safe(style.safeHorizontal * result.reference.width(), style.safeVertical * referenceHeight,
                      (1 - 2 * style.safeHorizontal) * result.reference.width(),
                      (1 - 2 * style.safeVertical) * referenceHeight);
    QFont font(style.family);
    font.setPixelSize(style.size);
    font.setWeight(style.weight);
    font.setHintingPreference(QFont::PreferNoHinting);
    qreal used = 0;
    for (const auto &caption : captions) {
        if (caption.text.isEmpty()) continue;
        SubtitleLayout::Box box{caption, {}, {}, {}};
        const qreal spacing = result.boxes.isEmpty() ? 0 : style.trackSpacing;
        if (!measure(box, font, style, QSizeF(safe.width(), safe.height() - used - spacing))) {
            result.overflow = true;
            continue;
        }
        used += box.rect.height() + spacing;
        result.boxes.append(std::move(box));
    }

    qreal y = safe.bottom() - used;
    for (auto &box : result.boxes) {
        const auto center = style.position * result.reference.width();
        box.rect.moveTo(qBound(safe.left(), center - box.rect.width() / 2, safe.right() - box.rect.width()), y);
        y += box.rect.height() + style.trackSpacing;
    }
    return result;
}

QImage SubtitleRenderer::rasterize(const SubtitleLayout &layout, const QSize &storageSize)
{
    if (layout.reference.isEmpty() || storageSize.isEmpty()
        || qint64(storageSize.width()) * storageSize.height() > maxRasterPixels) return {};
    QImage image(storageSize, QImage::Format_ARGB32_Premultiplied);
    if (image.isNull()) return {};
    image.fill(Qt::transparent);
    QPainter painter(&image);
    paint(painter, layout, QRectF(QPointF(), QSizeF(storageSize)));
    painter.end();
    return image;
}

void SubtitleRenderer::paint(QPainter &painter, const SubtitleLayout &layout, const QRectF &target)
{
    if (layout.reference.isEmpty() || target.isEmpty()) return;
    painter.save();
    painter.setRenderHint(QPainter::TextAntialiasing);
    painter.setRenderHint(QPainter::Antialiasing);
    enterReference(painter, layout, target);
    for (const auto &box : layout.boxes)
        for (const auto &run : box.paragraphs) run->draw(&painter, box.rect.topLeft() + box.paintOffset);
    painter.restore();
}

void SubtitleRenderer::paintGuides(QPainter &painter, const SubtitleLayout &layout,
                                   const QRectF &videoRect, const QVector<quint64> &selected)
{
    if (layout.reference.isEmpty() || videoRect.isEmpty()) return;
    painter.save();
    enterReference(painter, layout, videoRect);
    for (const auto &box : layout.boxes) {
        QPen pen(box.caption.color, 0);
        if (selected.contains(box.caption.id)) {
            pen.setWidthF(2);
            pen.setStyle(Qt::DashLine);
        }
        painter.setPen(pen);
        painter.drawRect(box.rect);
    }
    painter.restore();
}

QRectF SubtitleRenderer::fit(const QRectF &area, double displayAspect)
{
    if (area.isEmpty() || !std::isfinite(displayAspect) || displayAspect <= 0) return {};
    auto size = QSizeF(displayAspect, 1);
    size.scale(area.size(), Qt::KeepAspectRatio);
    QRectF result(QPointF(), size);
    result.moveCenter(area.center());
    return result;
}

#include "studioicons.h"

#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <cmath>

namespace {

void paintGlyph(QPainter &p, StudioIcons::Glyph glyph, const QColor &color)
{
    p.setRenderHint(QPainter::Antialiasing, true);
    QPen pen(color, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);

    using G = StudioIcons::Glyph;
    switch (glyph) {
    case G::Open: {
        QPainterPath path;
        path.moveTo(2.0, 4.5);
        path.lineTo(6.2, 4.5);
        path.lineTo(7.6, 6.0);
        path.lineTo(14.0, 6.0);
        path.lineTo(14.0, 12.8);
        path.lineTo(2.0, 12.8);
        path.closeSubpath();
        p.drawPath(path);
        break;
    }
    case G::Save:
        p.drawRect(QRectF(2.5, 2.5, 11.0, 11.0));
        p.drawRect(QRectF(5.0, 2.5, 6.0, 4.0));
        p.drawRect(QRectF(4.5, 9.0, 7.0, 4.5));
        break;
    case G::Video:
        p.drawRect(QRectF(2.0, 4.0, 8.8, 8.0));
        {
            QPolygonF lens{{11.0, 7.0}, {14.2, 5.0}, {14.2, 11.0}, {11.0, 9.0}};
            p.drawPolygon(lens);
        }
        break;
    case G::Undo: {
        QPainterPath path;
        path.moveTo(5.5, 4.0);
        path.lineTo(2.5, 7.0);
        path.lineTo(5.5, 10.0);
        p.drawPath(path);
        QPainterPath arc;
        arc.moveTo(3.0, 7.0);
        arc.lineTo(9.8, 7.0);
        arc.cubicTo(13.2, 7.0, 13.5, 12.2, 9.2, 12.2);
        arc.lineTo(6.5, 12.2);
        p.drawPath(arc);
        break;
    }
    case G::Redo: {
        QPainterPath path;
        path.moveTo(10.5, 4.0);
        path.lineTo(13.5, 7.0);
        path.lineTo(10.5, 10.0);
        p.drawPath(path);
        QPainterPath arc;
        arc.moveTo(13.0, 7.0);
        arc.lineTo(6.2, 7.0);
        arc.cubicTo(2.8, 7.0, 2.5, 12.2, 6.8, 12.2);
        arc.lineTo(9.5, 12.2);
        p.drawPath(arc);
        break;
    }
    case G::Add:
        p.drawLine(QPointF(8.0, 3.0), QPointF(8.0, 13.0));
        p.drawLine(QPointF(3.0, 8.0), QPointF(13.0, 8.0));
        break;
    case G::Remove:
        p.drawLine(QPointF(3.0, 4.5), QPointF(13.0, 4.5));
        p.drawLine(QPointF(6.0, 2.5), QPointF(10.0, 2.5));
        p.drawRect(QRectF(4.2, 4.5, 7.6, 9.0));
        p.drawLine(QPointF(6.7, 7.0), QPointF(6.7, 11.2));
        p.drawLine(QPointF(9.3, 7.0), QPointF(9.3, 11.2));
        break;
    case G::Split:
        p.drawLine(QPointF(8.0, 2.0), QPointF(8.0, 14.0));
        p.drawRect(QRectF(2.2, 5.2, 3.6, 5.6));
        p.drawRect(QRectF(10.2, 5.2, 3.6, 5.6));
        break;
    case G::Style:
        p.drawLine(QPointF(3.5, 13.0), QPointF(7.8, 3.0));
        p.drawLine(QPointF(7.8, 3.0), QPointF(12.2, 13.0));
        p.drawLine(QPointF(5.2, 9.6), QPointF(10.5, 9.6));
        break;
    case G::Placement:
        p.drawRect(QRectF(2.5, 2.5, 11.0, 11.0));
        p.drawLine(QPointF(8.0, 5.0), QPointF(8.0, 11.0));
        p.drawLine(QPointF(5.0, 8.0), QPointF(11.0, 8.0));
        break;
    case G::Snap:
        p.drawLine(QPointF(8.0, 2.0), QPointF(8.0, 14.0));
        p.drawLine(QPointF(2.0, 8.0), QPointF(14.0, 8.0));
        p.drawRect(QRectF(5.5, 5.5, 5.0, 5.0));
        break;
    case G::Export:
        p.drawLine(QPointF(8.0, 10.5), QPointF(8.0, 2.8));
        p.drawLine(QPointF(5.0, 5.8), QPointF(8.0, 2.8));
        p.drawLine(QPointF(11.0, 5.8), QPointF(8.0, 2.8));
        p.drawLine(QPointF(2.8, 10.5), QPointF(2.8, 13.2));
        p.drawLine(QPointF(2.8, 13.2), QPointF(13.2, 13.2));
        p.drawLine(QPointF(13.2, 13.2), QPointF(13.2, 10.5));
        break;
    case G::Play: {
        p.setBrush(color);
        p.setPen(Qt::NoPen);
        QPolygonF tri{{4.5, 3.0}, {13.0, 8.0}, {4.5, 13.0}};
        p.drawPolygon(tri);
        break;
    }
    case G::Pause:
        p.setBrush(color);
        p.setPen(Qt::NoPen);
        p.drawRect(QRectF(4.0, 3.0, 2.8, 10.0));
        p.drawRect(QRectF(9.2, 3.0, 2.8, 10.0));
        break;
    case G::Stop:
        p.setBrush(color);
        p.setPen(Qt::NoPen);
        p.drawRect(QRectF(3.8, 3.8, 8.4, 8.4));
        break;
    case G::Fullscreen:
        p.drawLine(QPointF(2.5, 6.0), QPointF(2.5, 2.5));
        p.drawLine(QPointF(2.5, 2.5), QPointF(6.0, 2.5));
        p.drawLine(QPointF(10.0, 2.5), QPointF(13.5, 2.5));
        p.drawLine(QPointF(13.5, 2.5), QPointF(13.5, 6.0));
        p.drawLine(QPointF(2.5, 10.0), QPointF(2.5, 13.5));
        p.drawLine(QPointF(2.5, 13.5), QPointF(6.0, 13.5));
        p.drawLine(QPointF(10.0, 13.5), QPointF(13.5, 13.5));
        p.drawLine(QPointF(13.5, 13.5), QPointF(13.5, 10.0));
        break;
    case G::Restore:
        p.drawRect(QRectF(3.0, 5.5, 7.5, 7.5));
        p.drawLine(QPointF(5.5, 5.5), QPointF(5.5, 3.0));
        p.drawLine(QPointF(5.5, 3.0), QPointF(13.0, 3.0));
        p.drawLine(QPointF(13.0, 3.0), QPointF(13.0, 10.5));
        p.drawLine(QPointF(13.0, 10.5), QPointF(10.5, 10.5));
        break;
    case G::EyeOn:
    case G::EyeOff: {
        QPainterPath eye;
        eye.moveTo(1.8, 8.0);
        eye.quadTo(8.0, 3.0, 14.2, 8.0);
        eye.quadTo(8.0, 13.0, 1.8, 8.0);
        p.drawPath(eye);
        p.drawEllipse(QPointF(8.0, 8.0), 2.0, 2.0);
        if (glyph == G::EyeOff) p.drawLine(QPointF(2.5, 13.5), QPointF(13.5, 2.5));
        break;
    }
    case G::LockOn:
    case G::LockOff:
        p.drawRect(QRectF(3.5, 7.5, 9.0, 6.0));
        {
            QPainterPath shackle;
            shackle.moveTo(5.5, 7.5);
            shackle.lineTo(5.5, 5.2);
            shackle.cubicTo(5.5, 2.8, 10.5, 2.8, 10.5, 5.2);
            if (glyph == G::LockOn) shackle.lineTo(10.5, 7.5);
            p.drawPath(shackle);
        }
        break;
    case G::ExportOn:
    case G::ExportOff:
        p.drawRect(QRectF(2.2, 3.5, 11.6, 9.0));
        p.drawLine(QPointF(5.0, 3.5), QPointF(5.0, 12.5));
        p.drawLine(QPointF(11.0, 3.5), QPointF(11.0, 12.5));
        if (glyph == G::ExportOff) p.drawLine(QPointF(2.2, 13.2), QPointF(13.8, 2.8));
        break;
    case G::Up:
        p.drawLine(QPointF(8.0, 12.8), QPointF(8.0, 3.4));
        p.drawLine(QPointF(4.4, 6.8), QPointF(8.0, 3.2));
        p.drawLine(QPointF(11.6, 6.8), QPointF(8.0, 3.2));
        break;
    case G::Down:
        p.drawLine(QPointF(8.0, 3.2), QPointF(8.0, 12.6));
        p.drawLine(QPointF(4.4, 9.2), QPointF(8.0, 12.8));
        p.drawLine(QPointF(11.6, 9.2), QPointF(8.0, 12.8));
        break;
    case G::Rename:
        p.drawLine(QPointF(3.0, 13.0), QPointF(5.8, 12.2));
        p.drawLine(QPointF(5.8, 12.2), QPointF(12.8, 5.2));
        p.drawLine(QPointF(12.8, 5.2), QPointF(10.8, 3.2));
        p.drawLine(QPointF(10.8, 3.2), QPointF(3.8, 10.2));
        p.drawLine(QPointF(3.8, 10.2), QPointF(3.0, 13.0));
        break;
    case G::Settings:
        p.drawEllipse(QPointF(8.0, 8.0), 2.6, 2.6);
        for (int i = 0; i < 8; ++i) {
            const double angle = i * 3.141592653589793 / 4.0;
            p.drawLine(QPointF(8.0 + 4.2 * std::cos(angle), 8.0 + 4.2 * std::sin(angle)),
                       QPointF(8.0 + 5.8 * std::cos(angle), 8.0 + 5.8 * std::sin(angle)));
        }
        break;
    }
}

QPixmap renderPixmap(StudioIcons::Glyph glyph, const QColor &color, int logicalSize, qreal dpr)
{
    QPixmap pixmap(int(std::round(logicalSize * dpr)), int(std::round(logicalSize * dpr)));
    pixmap.setDevicePixelRatio(dpr);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    const qreal scale = logicalSize / 16.0;
    painter.scale(scale, scale);
    paintGlyph(painter, glyph, color);
    painter.end();
    return pixmap;
}

} // namespace

namespace StudioIcons {

QIcon icon(Glyph glyph, int logicalSize)
{
    QIcon result;
    for (qreal dpr : {1.0, 1.5, 2.0}) {
        result.addPixmap(renderPixmap(glyph, QColor(QStringLiteral("#DCDCDC")), logicalSize, dpr), QIcon::Normal);
        result.addPixmap(renderPixmap(glyph, QColor(QStringLiteral("#FFFFFF")), logicalSize, dpr), QIcon::Active);
        result.addPixmap(renderPixmap(glyph, QColor(QStringLiteral("#626262")), logicalSize, dpr), QIcon::Disabled);
    }
    return result;
}

QIcon coloredIcon(Glyph glyph, const QColor &color, int logicalSize)
{
    QIcon result;
    for (qreal dpr : {1.0, 1.5, 2.0}) {
        result.addPixmap(renderPixmap(glyph, color, logicalSize, dpr), QIcon::Normal);
        result.addPixmap(renderPixmap(glyph, color.lighter(115), logicalSize, dpr), QIcon::Active);
        result.addPixmap(renderPixmap(glyph, QColor(QStringLiteral("#626262")), logicalSize, dpr), QIcon::Disabled);
    }
    return result;
}

} // namespace StudioIcons

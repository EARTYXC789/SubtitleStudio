#include "subtitlerenderer.h"

#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QGlyphRun>
#include <QFontInfo>
#include <QHash>
#include <QImageWriter>
#include <QPainter>
#include <QPen>
#include <QStorageInfo>
#include <QTextCharFormat>
#include <QTextLayout>
#include <QTextOption>
#include <algorithm>
#include <climits>
#include <cmath>
#include <set>
#include <utility>

namespace {
constexpr qsizetype maxCaptionCharacters = 65536;
constexpr qsizetype maxActiveCharacters = 262144;
constexpr qsizetype maxActiveBoxes = 512;
constexpr qint64 maxRasterPixels = 33554432;

bool genericFamily(const QString &family)
{
    const auto name = family.toCaseFolded();
    return name == QStringLiteral("sans serif") || name == QStringLiteral("sans-serif")
        || name == QStringLiteral("serif") || name == QStringLiteral("monospace");
}

bool measure(SubtitleLayout::Box &box, const QFont &font, const SubtitleStyle &style,
             const QSizeF &space, bool fixedWidth, bool fixedHeight)
{
    if (box.caption.text.size() > maxCaptionCharacters) return false;
    // Account for glyph bearings and the stroked outline at both edges.
    const qreal background = style.backgroundColor.alpha() ? style.backgroundPadding : 0;
    const bool shadow = style.shadowColor.alpha();
    const qreal padX = qMax(style.horizontalPadding, qreal(font.pixelSize()) / 3) + style.outlineWidth
        + background + (shadow ? std::abs(style.shadowX) + style.shadowBlur : 0);
    const qreal padY = style.verticalPadding + style.outlineWidth + background
        + (shadow ? std::abs(style.shadowY) + style.shadowBlur : 0);
    const qreal lineWidth = qMin(16000000.0, space.width() - 2 * padX);
    if (lineWidth < 1 || space.height() < 2 * padY) return false;

    QTextOption option;
    option.setWrapMode(box.caption.placement.wrap ? QTextOption::WrapAtWordBoundaryOrAnywhere : QTextOption::NoWrap);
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
    const qreal contentWidth = fixedWidth ? space.width() - 2 * padX : widest;
    const qreal naturalHeight = y - style.lineSpacing + padY;
    const qreal extraHeight = fixedHeight ? space.height() - naturalHeight : 0;
    const qreal offsetY = style.verticalAlignment.testFlag(Qt::AlignBottom) ? extraHeight
        : style.verticalAlignment.testFlag(Qt::AlignVCenter) ? extraHeight / 2 : 0;
    QRectF extent(0, 0, contentWidth + 2 * padX, naturalHeight + extraHeight);
    const qreal stroke = style.outlineWidth / 2;
    for (const auto &run : box.paragraphs) {
        for (int i = 0; i < run->lineCount(); ++i) {
            auto line = run->lineAt(i);
            const auto slack = contentWidth - line.naturalTextWidth();
            const auto offset = style.horizontalAlignment.testFlag(Qt::AlignRight) ? slack
                              : style.horizontalAlignment.testFlag(Qt::AlignHCenter) ? slack / 2 : 0;
            line.setPosition(QPointF(padX + offset, line.y() + offsetY));
            for (const auto &glyphs : line.glyphRuns()) {
                const auto ink = glyphs.boundingRect();
                if (ink.isValid()) extent = extent.united(ink.adjusted(-stroke,-stroke,stroke,stroke));
                if (shadow) box.shadowGlyphs.append(glyphs);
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

RenderCaption SubtitleRenderer::resolve(const SubtitleItem &cue, const SubtitleTrack &track,
                                        const SubtitleStyle &project, QColor guideColor)
{
    return {cue.text, guideColor, cue.id,
        SubtitleStyles::resolve(SubtitleStyles::resolve(project, track.styleOverride), cue.styleOverride),
        cue.placement, !track.locked};
}

QPointF SubtitleRenderer::anchorFraction(SubtitlePlacement::Anchor anchor)
{
    return QPointF((int(anchor) % 3) * 0.5, (int(anchor) / 3) * 0.5);
}

QPointF SubtitleRenderer::anchorPosition(const QRectF &box, SubtitlePlacement::Anchor anchor)
{
    const auto fraction = anchorFraction(anchor);
    return box.topLeft() + QPointF(box.width() * fraction.x(), box.height() * fraction.y());
}

QPointF SubtitleRenderer::toReference(const QPointF &point, const QRectF &videoRect, const QSizeF &space)
{
    if (videoRect.isEmpty()) return {};
    const auto delta = point - videoRect.topLeft();
    return {delta.x() * space.width() / videoRect.width(), delta.y() * space.height() / videoRect.height()};
}

QRectF SubtitleRenderer::toWidget(const QRectF &box, const QRectF &videoRect, const QSizeF &space)
{
    if (space.isEmpty()) return {};
    const qreal x = videoRect.width() / space.width(), y = videoRect.height() / space.height();
    return QRectF(videoRect.topLeft() + QPointF(box.x() * x, box.y() * y),
                  QSizeF(box.width() * x, box.height() * y));
}

SubtitleLayout SubtitleRenderer::layout(double displayAspect, const SubtitleStyle &style,
                                        const QVector<RenderCaption> &captions, const SubtitleLayout *previous)
{
    SubtitleLayout result;
    if (!std::isfinite(displayAspect) || displayAspect <= 0) {
        result.overflow = !captions.isEmpty();
        return result;
    }
    result.reference = QSizeF(referenceHeight * displayAspect, referenceHeight);
    // 參考空間一致時，才以穩定字幕 ID 對照先前的文字量測。
    QHash<quint64, const SubtitleLayout::Box *> measured;
    if (previous && previous->reference == result.reference) {
        measured.reserve(previous->boxes.size());
        for (const auto &box : previous->boxes) if (box.caption.id) measured.insert(box.caption.id, &box);
    }
    const QRectF frame(QPointF(), result.reference);
    QVector<int> automatic;
    qreal used = 0;
    qreal verticalMargin = 0;
    qsizetype characters = 0;
    for (const auto &caption : captions) {
        if (caption.text.isEmpty()) continue;
        if (caption.text.size() > maxCaptionCharacters || result.boxes.size() >= maxActiveBoxes
            || caption.text.size() > maxActiveCharacters - characters) {
            result.overflow = true;
            continue;
        }
        characters += caption.text.size();
        const auto &s = caption.resolvedStyle ? *caption.resolvedStyle : style;
        SubtitleLayout::Box box;
        box.caption = caption;
        box.caption.resolvedStyle = s;
        const auto &p = caption.placement;
        const qreal marginX = s.safeHorizontal * frame.width();
        const qreal marginY = s.safeVertical * frame.height();
        const qreal spacing = automatic.isEmpty() ? 0 : s.trackSpacing;
        const qreal stackMargin = qMax(verticalMargin, marginY);
        const bool fixedWidth = p.width > 0;
        const bool fixedHeight = p.height > 0;
        QSizeF available(fixedWidth ? p.width * frame.width() : frame.width() - 2 * marginX,
                         p.manual ? frame.height() : frame.height() - 2 * stackMargin - used - spacing);
        if (fixedWidth && !p.manual) available.setWidth(qMin(available.width(), frame.width() - 2 * marginX));
        if (fixedHeight) available.setHeight(qMin(available.height(), p.height * frame.height()));
        const auto *cached = measured.value(caption.id);
        if (cached && cached->caption.resolvedStyle == box.caption.resolvedStyle
            && cached->caption.text == caption.text && cached->caption.placement.wrap == p.wrap
            && (cached->caption.placement.width > 0) == fixedWidth
            && (cached->caption.placement.height > 0) == fixedHeight
            && cached->measureSpace.width() == available.width()
            && (fixedHeight ? cached->measureSpace.height() == available.height()
                            : cached->rect.height() <= available.height())) {
            box.rect.setSize(cached->rect.size());
            box.paintOffset = cached->paintOffset;
            box.paragraphs = cached->paragraphs;
            box.shadowGlyphs = cached->shadowGlyphs;
            box.actualFamily = cached->actualFamily;
        } else {
            QFont font(s.family);
            font.setPixelSize(s.size);
            font.setWeight(s.weight);
            font.setItalic(s.italic);
            font.setUnderline(s.underline);
            font.setStrikeOut(s.strikeOut);
            font.setLetterSpacing(QFont::AbsoluteSpacing, s.letterSpacing);
            font.setHintingPreference(QFont::PreferNoHinting);
            box.actualFamily = QFontInfo(font).family();
            if (!measure(box, font, s, available, fixedWidth, fixedHeight)) {
                result.overflow = true;
                continue;
            }
        }
        box.measureSpace = available;
        if (!genericFamily(s.family) && box.actualFamily.compare(s.family, Qt::CaseInsensitive) != 0) {
            const auto fallback = s.family + QStringLiteral(" → ") + box.actualFamily;
            if (!result.fontSubstitutions.contains(fallback)) result.fontSubstitutions.append(fallback);
        }
        if (p.manual) {
            const QPointF offset = anchorPosition(box.rect, p.anchor);
            const QPointF wanted(p.x * frame.width() - offset.x(), p.y * frame.height() - offset.y());
            box.rect.moveTo(qBound(0.0, wanted.x(), qMax(0.0, frame.width() - box.rect.width())),
                            qBound(0.0, wanted.y(), qMax(0.0, frame.height() - box.rect.height())));
            result.positionClamped |= (box.rect.topLeft() - wanted).manhattanLength() > 0.00001;
        } else {
            const auto left = qBound(marginX, s.position * frame.width() - box.rect.width() / 2,
                                     frame.width() - marginX - box.rect.width());
            box.rect.moveTo(left, used + spacing);
            used += box.rect.height() + spacing;
            verticalMargin = stackMargin;
            automatic.append(int(result.boxes.size()));
        }
        result.boxes.append(std::move(box));
    }

    for (int index : automatic) result.boxes[index].rect.translate(0, frame.height() - verticalMargin - used);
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
    const SubtitleStyle defaultStyle;
    for (auto it = layout.boxes.crbegin(); it != layout.boxes.crend(); ++it) {
        const auto &box = *it;
        const auto &style = box.caption.resolvedStyle ? *box.caption.resolvedStyle : defaultStyle;
        if (style.backgroundColor.alpha()) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(style.backgroundColor);
            painter.drawRoundedRect(box.rect, style.backgroundRadius, style.backgroundRadius);
        }
        const auto origin = box.rect.topLeft() + box.paintOffset;
        if (!box.shadowGlyphs.isEmpty()) {
            const QPointF offset(style.shadowX, style.shadowY);
            const auto blur = style.shadowBlur;
            // Bounded taps in reference space keep blur resolution-independent.
            const QPointF taps[]{{0,0}, {-1,0}, {1,0}, {0,-1}, {0,1}, {-0.7,-0.7}, {0.7,-0.7}, {-0.7,0.7}, {0.7,0.7}};
            QColor color = style.shadowColor;
            if (blur > 0) color.setAlphaF(1 - std::pow(1 - 0.95 * color.alphaF(), 1.0 / 9));
            painter.setPen(color);
            const int count = blur > 0 ? 9 : 1;
            for (int i = 0; i < count; ++i)
                for (const auto &glyphs : box.shadowGlyphs)
                    painter.drawGlyphRun(origin + offset + taps[i] * blur, glyphs);
        }
        for (const auto &run : box.paragraphs) run->draw(&painter, origin);
    }
    painter.restore();
}

void SubtitleRenderer::paintGuides(QPainter &painter, const SubtitleLayout &layout,
                                   const QRectF &videoRect, const QVector<quint64> &selected)
{
    if (layout.reference.isEmpty() || videoRect.isEmpty()) return;
    painter.save();
    enterReference(painter, layout, videoRect);
    for (const auto &box : layout.boxes) {
        if (!box.caption.editable) {
            QPen lockedPen(QColor(150, 150, 150, 180), 0);
            lockedPen.setStyle(Qt::DotLine);
            painter.setPen(lockedPen);
            painter.setBrush(Qt::NoBrush);
            painter.drawRect(box.rect);
            continue;
        }
        // Keep the subtitle drag/selection outline in its original track color.
        QPen pen(box.caption.color, 0);
        if (selected.contains(box.caption.id)) {
            pen.setWidthF(2);
            pen.setStyle(Qt::DashLine);
        }
        painter.setPen(pen);
        painter.setBrush(Qt::NoBrush);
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

namespace {
struct Event {
    qint64 time;
    int rank;
    bool start;
};

struct Cue {
    int row;
    int track;
    qint64 start;
    qint64 end;
    RenderCaption caption;
    int appearance = 0;
};

QByteArray appearanceKey(const RenderCaption &caption)
{
    QByteArray key;
    QDataStream stream(&key, QIODevice::WriteOnly);
    stream << caption.text;
    for (const auto &field : SubtitleStyles::properties()) stream << field.read(*caption.resolvedStyle);
    const auto &p = caption.placement;
    stream << p.manual << p.x << p.y << int(p.anchor) << p.width << p.height << p.wrap;
    return key;
}

class BoundedPngFile : public QFile {
public:
    BoundedPngFile(const QString &path, qint64 budget) : QFile(path), remaining(budget) {}
    bool hitLimit = false;
    qint64 bytesLeft() const { return remaining; }
protected:
    qint64 writeData(const char *data, qint64 length) override
    {
        if (length > remaining) {
            hitLimit = true;
            return -1;
        }
        const auto written = QFile::writeData(data, length);
        if (written > 0) remaining -= written;
        return written;
    }
private:
    qint64 remaining;
};

QString timestamp(qint64 milliseconds)
{
    return QStringLiteral("%1.%2").arg(milliseconds / 1000)
        .arg(milliseconds % 1000, 3, 10, QLatin1Char('0'));
}

bool samePng(const QDir &dir, const QString &first, const QString &second, const std::atomic_bool *cancel)
{
    QFile a(dir.filePath(first)), b(dir.filePath(second));
    if (a.size() != b.size() || !a.open(QIODevice::ReadOnly) || !b.open(QIODevice::ReadOnly)) return false;
    while (!a.atEnd()) {
        if (cancel && cancel->load()) return false;
        if (a.read(65536) != b.read(65536) || a.error() != QFileDevice::NoError
            || b.error() != QFileDevice::NoError) return false;
    }
    return b.atEnd();
}
}

SubtitleOverlay::Result SubtitleOverlay::prepare(
    const QString &directory, const QVector<SubtitleItem> &cues, const QVector<SubtitleTrack> &tracks,
    const SubtitleStyle &style, const QSize &storage, double displayAspect, qint64 videoEnd,
    const std::atomic_bool *cancel, Limits limits, const std::function<void(int)> &progress)
{
    const auto stopped = [cancel] { return cancel && cancel->load(); };
    const auto cancelled = Result{false, QStringLiteral("已取消字幕準備")};
    const auto diskError = Result{false, QStringLiteral("寫入字幕暫存檔失敗，請檢查空間及權限")};
    const auto limitError = Result{false, QStringLiteral("字幕暫存資源超出上限，請減少字幕事件或分批輸出")};
    if (stopped()) return cancelled;
    if (cues.size() > INT_MAX) return limitError;

    QVector<Cue> ordered;
    ordered.reserve(qBound(qsizetype(0), qsizetype(limits.cues), cues.size()));
    QHash<QByteArray, int> appearances;
    qint64 keyBytes = 0;
    for (int row = 0; row < cues.size(); ++row) {
        if (stopped()) return cancelled;
        const auto &cue = cues[row];
        const qint64 start = qMax(qint64(0), cue.startMs);
        const qint64 end = videoEnd > 0 ? qMin(videoEnd, cue.endMs) : cue.endMs;
        if (start >= end || cue.text.isEmpty()) continue;
        if (end > 9000000000000LL) return {false, QStringLiteral("字幕時間超出輸出範圍")};
        const int track = subtitleTrackIndex(tracks, cue.trackId);
        if (track < 0) return {false, QStringLiteral("字幕軌道不存在")};
        if (!tracks[track].exportEnabled) continue;
        if (ordered.size() >= limits.cues || ordered.size() >= INT_MAX / 2) return limitError;
        if (cue.text.size() > 65536)
            return {false, QStringLiteral("字幕 #%1 文字過長，請分割後再輸出").arg(cue.id)};
        auto caption = SubtitleRenderer::resolve(cue, tracks[track], style);
        if (qint64(storage.height()) * caption.resolvedStyle->size < 2160)
            return {false, QStringLiteral("影片像素高度不足以輸出字幕 #%1 的字級").arg(cue.id)};
        auto key = appearanceKey(caption);
        int appearance = appearances.value(key, -1);
        if (appearance < 0) {
            keyBytes += key.size();
            if (keyBytes > limits.workingBytes / 4) return limitError;
            appearance = int(appearances.size());
            appearances.insert(key, appearance);
        }
        ordered.append({row, track, start, end, std::move(caption), appearance});
    }
    appearances.clear();
    if (ordered.isEmpty()) return {};
    if (storage.isEmpty()) return limitError;
    // Conversion can hold both premultiplied and straight 32-bit rasters.
    const qint64 pixels = qint64(storage.width()) * storage.height();
    if (pixels > limits.workingBytes / 8)
        return {false, QStringLiteral("字幕暫存影像的像素記憶體需求超出上限")};
    std::sort(ordered.begin(), ordered.end(), [&cues](const Cue &a, const Cue &b) {
        return subtitlePriorityBefore(a.track, cues[a.row].startMs, a.row,
                                      b.track, cues[b.row].startMs, b.row);
    });

    QVector<Event> events;
    events.reserve(2 * ordered.size());
    for (int rank = 0; rank < ordered.size(); ++rank) {
        events.append({ordered[rank].start, rank, true});
        events.append({ordered[rank].end, rank, false});
    }
    std::sort(events.begin(), events.end(), [](const Event &a, const Event &b) {
        if (a.time != b.time) return a.time < b.time;
        return a.start < b.start;
    });

    QDir dir(directory);
    QFile manifest(dir.filePath(QLatin1String(manifestName)));
    const QByteArray header = "ffconcat version 1.0\n";
    if (!manifest.open(QIODevice::WriteOnly | QIODevice::NewOnly) || manifest.write(header) != header.size())
        return diskError;

    QStorageInfo volume(dir.absolutePath());
    // Each appearance token is interned by exact serialized values. The ordered
    // vector includes layer order and multiplicity; QHash also compares keys.
    QHash<QVector<int>, QString> images;
    keyBytes = 0;
    std::set<int> active;
    qint64 diskBytes = 0;
    int cursor = 0;
    qint64 time = 0;
    int lastProgress = 0;
    QString previousImage;
    qint64 imageStart = 0;
    const auto writeEntry = [&manifest](const QString &name, qint64 duration) {
        QByteArray entry = "file " + name.toLatin1() + "\noption framerate 1000\n";
        if (duration > 0) entry += "duration " + timestamp(duration).toLatin1() + '\n';
        return manifest.write(entry) == entry.size();
    };
    while (true) {
        if (stopped()) return cancelled;
        while (cursor < events.size() && events[cursor].time == time) {
            const auto &event = events[cursor++];
            if (event.start) active.insert(event.rank);
            else active.erase(event.rank);
        }
        QVector<int> key;
        key.reserve(qsizetype(active.size()));
        for (int rank : active) key.append(ordered[rank].appearance);
        auto name = images.value(key);
        const bool existing = !name.isEmpty();
        if (!existing) {
            if (images.size() >= limits.images || diskBytes >= limits.bytes) return limitError;
            keyBytes += key.size() * qint64(sizeof(int));
            if (keyBytes > limits.workingBytes / 16) return limitError;
            const qint64 remaining = limits.bytes - diskBytes;
            volume.refresh();
            const qint64 freeBytes = volume.bytesAvailable();
            const bool diskLimited = volume.isReady() && freeBytes >= 0 && freeBytes < remaining;
            const qint64 budget = diskLimited ? freeBytes : remaining;
            if (budget <= 0) return diskError;
            QVector<RenderCaption> captions;
            captions.reserve(key.size());
            for (int rank : active) captions.append(ordered[rank].caption);
            const auto layout = SubtitleRenderer::layout(displayAspect, style, captions);
            if (layout.overflow)
                return {false, QStringLiteral("字幕在 %1 秒超出安全範圍，請縮小字級或調整字幕").arg(timestamp(time))};
            if (stopped()) return cancelled;
            auto frame = SubtitleRenderer::rasterize(layout, storage);
            if (frame.isNull()) return {false, QStringLiteral("字幕解析度超過影像記憶體上限")};
            // QPainter paints premultiplied samples, PNG stores straight RGBA.
            frame = frame.convertToFormat(QImage::Format_RGBA8888);
            if (frame.isNull()) return {false, QStringLiteral("無法配置字幕 RGBA 轉換記憶體")};
            name = QStringLiteral("caption-%1.png").arg(images.size());
            BoundedPngFile file(dir.filePath(name), budget);
            if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly | QIODevice::Unbuffered))
                return diskError;
            QImageWriter writer(&file, "png");
            if (!writer.write(frame) || file.hitLimit || !file.flush())
                return file.hitLimit && !diskLimited ? limitError : diskError;
            if (stopped()) return cancelled;
            const auto written = budget - file.bytesLeft();
            file.close();
            if (!previousImage.isEmpty() && samePng(dir, previousImage, name, cancel)) {
                if (!file.remove()) return diskError;
                name = previousImage;
            } else {
                diskBytes += written;
            }
            images.insert(key, name);
        }

        if (stopped()) return cancelled;
        if (existing && !previousImage.isEmpty() && name != previousImage && samePng(dir, previousImage, name, cancel))
            name = previousImage;
        if (stopped()) return cancelled;
        if (name != previousImage) {
            if (!previousImage.isEmpty() && !writeEntry(previousImage, time - imageStart))
                return diskError;
            previousImage = name;
            imageStart = time;
        }
        const int percent = int(100LL * cursor / events.size());
        if (progress && percent > lastProgress) {
            lastProgress = percent;
            progress(percent);
        }
        if (cursor == events.size()) break;
        time = events[cursor].time;
    }
    // The final transparent image clears the secondary stream for repeat-last.
    if (!writeEntry(previousImage, 0) || !manifest.flush()) return diskError;
    return {true, {}};
}

#include "subtitlerenderer.h"

#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFontInfo>
#include <QGlyphRun>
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
constexpr qsizetype maxActiveCharacters  = 262144;
constexpr qsizetype maxActiveBoxes       = 512;
constexpr qint64 maxRasterPixels         = 33554432;

bool isGenericFontFamily(const QString &family)
{
    const QString folded = family.toCaseFolded();
    return folded == QStringLiteral("sans serif")
        || folded == QStringLiteral("sans-serif")
        || folded == QStringLiteral("serif")
        || folded == QStringLiteral("monospace")
        || family == SubtitleStyles::automaticFontFamily;
}

// 量測單筆字幕字框並建立 QTextLayout 段落排版；超出可用空間時回傳 false 以觸發溢位提示。
bool measureCaptionBox(SubtitleLayout::Box &box,
                       const QFont &font,
                       const SubtitleStyle &style,
                       const QSizeF &space,
                       bool fixedWidth,
                       bool fixedHeight)
{
    if (box.caption.text.size() > maxCaptionCharacters) {
        return false;
    }

    // 預留字形懸伸（bearing）、描邊外擴、底框內距與陰影偏移／模糊所需的安全邊距。
    const qreal backgroundExtra = style.backgroundColor.alpha() ? style.backgroundPadding : 0.0;
    const bool hasShadow = (style.shadowColor.alpha() > 0);
    const qreal padX = qMax(style.horizontalPadding, qreal(font.pixelSize()) / 3.0)
        + style.outlineWidth
        + backgroundExtra
        + (hasShadow ? std::abs(style.shadowX) + style.shadowBlur : 0.0);
    const qreal padY = style.verticalPadding
        + style.outlineWidth
        + backgroundExtra
        + (hasShadow ? std::abs(style.shadowY) + style.shadowBlur : 0.0);

    const qreal lineWidth = qMin(16000000.0, space.width() - 2.0 * padX);
    if (lineWidth < 1.0 || space.height() < 2.0 * padY) {
        return false;
    }

    QTextOption option;
    option.setWrapMode(box.caption.placement.wrap
        ? QTextOption::WrapAtWordBoundaryOrAnywhere
        : QTextOption::NoWrap);
    option.setAlignment(Qt::AlignLeft | Qt::AlignAbsolute);

    QTextCharFormat format;
    format.setForeground(style.textColor);
    if (style.outlineWidth > 0.0) {
        format.setTextOutline(QPen(style.outlineColor,
                                   style.outlineWidth,
                                   Qt::SolidLine,
                                   Qt::RoundCap,
                                   Qt::RoundJoin));
    }

    QString normalizedText = box.caption.text;
    normalizedText.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    normalizedText.replace(QChar('\r'), QChar('\n'));
    normalizedText.replace(QChar(0x2028), QChar('\n'));
    normalizedText.replace(QChar(0x2029), QChar('\n'));

    qreal currentY = padY;
    qreal widestLine = 0.0;

    for (const QString &paragraph : normalizedText.split(QChar('\n'))) {
        // 空段落以單一空白參與排版，維持與一般文字相同的行高。
        auto layoutRun = std::make_shared<QTextLayout>(
            paragraph.isEmpty() ? QStringLiteral(" ") : paragraph, font);
        layoutRun->setTextOption(option);
        layoutRun->setFormats({QTextLayout::FormatRange{0, int(layoutRun->text().size()), format}});
        layoutRun->setCacheEnabled(true);

        layoutRun->beginLayout();
        bool exceedsSpace = false;
        for (QTextLine line = layoutRun->createLine(); line.isValid(); line = layoutRun->createLine()) {
            line.setLineWidth(lineWidth);
            const qreal width = line.naturalTextWidth();
            if (width > lineWidth || currentY + line.height() + padY > space.height()) {
                exceedsSpace = true;
                break;
            }
            line.setPosition(QPointF(padX, currentY));
            widestLine = qMax(widestLine, width);
            currentY += line.height() + style.lineSpacing;
        }
        layoutRun->endLayout();

        if (exceedsSpace) {
            return false;
        }
        box.paragraphs.append(std::move(layoutRun));
    }

    const qreal contentWidth = fixedWidth ? (space.width() - 2.0 * padX) : widestLine;
    const qreal naturalHeight = currentY - style.lineSpacing + padY;
    const qreal extraHeight = fixedHeight ? (space.height() - naturalHeight) : 0.0;
    const qreal offsetY = style.verticalAlignment.testFlag(Qt::AlignBottom)
        ? extraHeight
        : (style.verticalAlignment.testFlag(Qt::AlignVCenter) ? extraHeight / 2.0 : 0.0);

    QRectF extent(0.0, 0.0, contentWidth + 2.0 * padX, naturalHeight + extraHeight);
    const qreal halfStroke = style.outlineWidth / 2.0;

    // 依水平／垂直對齊調整每行偏移，並將實際字形筆畫邊界納入外框，防止斜體或特殊字形被裁切。
    for (const auto &layoutRun : box.paragraphs) {
        for (int lineIdx = 0; lineIdx < layoutRun->lineCount(); ++lineIdx) {
            QTextLine line = layoutRun->lineAt(lineIdx);
            const qreal slack = contentWidth - line.naturalTextWidth();
            const qreal offsetX = style.horizontalAlignment.testFlag(Qt::AlignRight)
                ? slack
                : (style.horizontalAlignment.testFlag(Qt::AlignHCenter) ? slack / 2.0 : 0.0);
            line.setPosition(QPointF(padX + offsetX, line.y() + offsetY));

            for (const QGlyphRun &glyphs : line.glyphRuns()) {
                const QRectF inkRect = glyphs.boundingRect();
                if (inkRect.isValid()) {
                    extent = extent.united(inkRect.adjusted(-halfStroke, -halfStroke, halfStroke, halfStroke));
                }
                if (hasShadow) {
                    box.shadowGlyphs.append(glyphs);
                }
            }
        }
    }

    if (extent.width() > space.width() || extent.height() > space.height()) {
        return false;
    }

    box.paintOffset = -extent.topLeft();
    box.rect = QRectF(QPointF(), extent.size());
    return true;
}

void enterReferenceSpace(QPainter &painter, const SubtitleLayout &layout, const QRectF &target)
{
    painter.setClipRect(target, Qt::IntersectClip);
    painter.translate(target.topLeft());
    painter.scale(target.width() / layout.reference.width(),
                  target.height() / layout.reference.height());
}

} // namespace

// ============================================================================
// SubtitleRenderer 座標換算、排版與繪製實作
// ============================================================================

RenderCaption SubtitleRenderer::resolve(const SubtitleItem &cue,
                                        const SubtitleTrack &track,
                                        const SubtitleStyle &project,
                                        QColor guideColor)
{
    return {
        cue.text,
        guideColor,
        cue.id,
        SubtitleStyles::resolveLayered(project, track.styleOverride, cue.styleOverride),
        cue.placement,
        !track.locked
    };
}

QPointF SubtitleRenderer::anchorFraction(SubtitlePlacement::Anchor anchor)
{
    // 九宮格錨點按列優先排列（0..8），欄與列各對應 0.0、0.5、1.0 比例位置。
    const int code = int(anchor);
    const int column = code % 3;
    const int row = code / 3;
    return QPointF(qreal(column) * 0.5, qreal(row) * 0.5);
}

QPointF SubtitleRenderer::anchorPosition(const QRectF &box, SubtitlePlacement::Anchor anchor)
{
    const QPointF fraction = anchorFraction(anchor);
    return box.topLeft() + QPointF(box.width() * fraction.x(), box.height() * fraction.y());
}

QPointF SubtitleRenderer::toReference(const QPointF &point, const QRectF &videoRect, const QSizeF &space)
{
    if (videoRect.isEmpty()) {
        return {};
    }
    const QPointF delta = point - videoRect.topLeft();
    return {
        delta.x() * space.width() / videoRect.width(),
        delta.y() * space.height() / videoRect.height()
    };
}

QRectF SubtitleRenderer::toWidget(const QRectF &box, const QRectF &videoRect, const QSizeF &space)
{
    if (space.isEmpty()) {
        return {};
    }
    const qreal scaleX = videoRect.width() / space.width();
    const qreal scaleY = videoRect.height() / space.height();
    return QRectF(videoRect.topLeft() + QPointF(box.x() * scaleX, box.y() * scaleY),
                  QSizeF(box.width() * scaleX, box.height() * scaleY));
}

SubtitleLayout SubtitleRenderer::layout(double displayAspect,
                                        const SubtitleStyle &style,
                                        const QVector<RenderCaption> &captions,
                                        const SubtitleLayout *previous)
{
    SubtitleLayout result;
    if (!std::isfinite(displayAspect) || displayAspect <= 0.0) {
        result.overflow = !captions.isEmpty();
        return result;
    }

    result.reference = QSizeF(referenceHeight * displayAspect, referenceHeight);

    // 參考空間尺寸未變時，以穩定字幕 ID 重用前一幀已完成排版的 QTextLayout，減少拖曳時重複組字成本。
    QHash<quint64, const SubtitleLayout::Box *> previousBoxes;
    if (previous && previous->reference == result.reference) {
        previousBoxes.reserve(previous->boxes.size());
        for (const SubtitleLayout::Box &box : previous->boxes) {
            if (box.caption.id != 0) {
                previousBoxes.insert(box.caption.id, &box);
            }
        }
    }

    const QRectF frame(QPointF(), result.reference);
    QVector<int> automaticBoxIndices;
    qreal usedAutoHeight = 0.0;
    qreal maxVerticalMargin = 0.0;
    qsizetype activeCharacters = 0;

    for (const RenderCaption &caption : captions) {
        if (caption.text.isEmpty()) {
            continue;
        }
        if (caption.text.size() > maxCaptionCharacters
            || result.boxes.size() >= maxActiveBoxes
            || caption.text.size() > maxActiveCharacters - activeCharacters) {
            result.overflow = true;
            continue;
        }
        activeCharacters += caption.text.size();

        const SubtitleStyle &effectiveStyle = caption.resolvedStyle ? *caption.resolvedStyle : style;
        SubtitleLayout::Box box;
        box.caption = caption;
        box.caption.resolvedStyle = effectiveStyle;

        const SubtitlePlacement &placement = caption.placement;
        const qreal marginX = effectiveStyle.safeHorizontal * frame.width();
        const qreal marginY = effectiveStyle.safeVertical * frame.height();
        const qreal spacing = automaticBoxIndices.isEmpty() ? 0.0 : effectiveStyle.trackSpacing;
        const qreal stackMargin = qMax(maxVerticalMargin, marginY);
        const bool fixedWidth = (placement.width > 0.0);
        const bool fixedHeight = (placement.height > 0.0);

        QSizeF available(
            fixedWidth ? (placement.width * frame.width()) : (frame.width() - 2.0 * marginX),
            placement.manual ? frame.height() : (frame.height() - 2.0 * stackMargin - usedAutoHeight - spacing));

        if (fixedWidth && !placement.manual) {
            available.setWidth(qMin(available.width(), frame.width() - 2.0 * marginX));
        }
        if (fixedHeight) {
            available.setHeight(qMin(available.height(), placement.height * frame.height()));
        }

        const SubtitleLayout::Box *cached = previousBoxes.value(caption.id, nullptr);
        const bool canReuseCached = cached
            && cached->caption.resolvedStyle == box.caption.resolvedStyle
            && cached->caption.text == caption.text
            && cached->caption.placement.wrap == placement.wrap
            && (cached->caption.placement.width > 0.0) == fixedWidth
            && (cached->caption.placement.height > 0.0) == fixedHeight
            && cached->measureSpace.width() == available.width()
            && (fixedHeight ? (cached->measureSpace.height() == available.height())
                            : (cached->rect.height() <= available.height()));

        if (canReuseCached) {
            box.rect.setSize(cached->rect.size());
            box.paintOffset = cached->paintOffset;
            box.paragraphs = cached->paragraphs;
            box.shadowGlyphs = cached->shadowGlyphs;
            box.actualFamily = cached->actualFamily;
        } else {
            QFont font(effectiveStyle.family);
            if (effectiveStyle.family == SubtitleStyles::automaticFontFamily) {
                font.setFamilies({QStringLiteral("Arial"), QStringLiteral("PMingLiU")});
            }
            font.setPixelSize(effectiveStyle.size);
            font.setWeight(effectiveStyle.weight);
            font.setItalic(effectiveStyle.italic);
            font.setUnderline(effectiveStyle.underline);
            font.setStrikeOut(effectiveStyle.strikeOut);
            font.setLetterSpacing(QFont::AbsoluteSpacing, effectiveStyle.letterSpacing);
            font.setHintingPreference(QFont::PreferNoHinting);
            box.actualFamily = QFontInfo(font).family();

            if (!measureCaptionBox(box, font, effectiveStyle, available, fixedWidth, fixedHeight)) {
                result.overflow = true;
                continue;
            }
        }

        box.measureSpace = available;
        if (!isGenericFontFamily(effectiveStyle.family)
            && box.actualFamily.compare(effectiveStyle.family, Qt::CaseInsensitive) != 0) {
            const QString substitution = effectiveStyle.family + QStringLiteral(" → ") + box.actualFamily;
            if (!result.fontSubstitutions.contains(substitution)) {
                result.fontSubstitutions.append(substitution);
            }
        }

        if (placement.manual) {
            const QPointF anchorOffset = anchorPosition(box.rect, placement.anchor);
            const QPointF desiredTopLeft(placement.x * frame.width() - anchorOffset.x(),
                                         placement.y * frame.height() - anchorOffset.y());
            box.rect.moveTo(
                qBound(0.0, desiredTopLeft.x(), qMax(0.0, frame.width() - box.rect.width())),
                qBound(0.0, desiredTopLeft.y(), qMax(0.0, frame.height() - box.rect.height())));
            result.positionClamped |= (box.rect.topLeft() - desiredTopLeft).manhattanLength() > 0.00001;
        } else {
            const qreal left = qBound(marginX,
                                      effectiveStyle.position * frame.width() - box.rect.width() / 2.0,
                                      frame.width() - marginX - box.rect.width());
            box.rect.moveTo(left, usedAutoHeight + spacing);
            usedAutoHeight += box.rect.height() + spacing;
            maxVerticalMargin = stackMargin;
            automaticBoxIndices.append(int(result.boxes.size()));
        }

        result.boxes.append(std::move(box));
    }

    // 自動堆疊字幕統一對齊至畫面底部安全邊界上方。
    const qreal autoBottomShift = frame.height() - maxVerticalMargin - usedAutoHeight;
    for (const int index : automaticBoxIndices) {
        result.boxes[index].rect.translate(0.0, autoBottomShift);
    }
    return result;
}

QImage SubtitleRenderer::rasterize(const SubtitleLayout &layout, const QSize &storageSize)
{
    if (layout.reference.isEmpty()
        || storageSize.isEmpty()
        || qint64(storageSize.width()) * storageSize.height() > maxRasterPixels) {
        return {};
    }

    QImage image(storageSize, QImage::Format_ARGB32_Premultiplied);
    if (image.isNull()) {
        return {};
    }
    image.fill(Qt::transparent);

    QPainter painter(&image);
    paint(painter, layout, QRectF(QPointF(), QSizeF(storageSize)));
    painter.end();
    return image;
}

void SubtitleRenderer::paint(QPainter &painter, const SubtitleLayout &layout, const QRectF &target)
{
    if (layout.reference.isEmpty() || target.isEmpty()) {
        return;
    }

    painter.save();
    painter.setRenderHint(QPainter::TextAntialiasing);
    painter.setRenderHint(QPainter::Antialiasing);
    enterReferenceSpace(painter, layout, target);

    const SubtitleStyle defaultStyle;
    // 由底層至頂層反向繪製，讓高優先順位的上層軌道覆蓋在最前方。
    for (auto it = layout.boxes.crbegin(); it != layout.boxes.crend(); ++it) {
        const SubtitleLayout::Box &box = *it;
        const SubtitleStyle &style = box.caption.resolvedStyle ? *box.caption.resolvedStyle : defaultStyle;

        if (style.backgroundColor.alpha() > 0) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(style.backgroundColor);
            painter.drawRoundedRect(box.rect, style.backgroundRadius, style.backgroundRadius);
        }

        const QPointF origin = box.rect.topLeft() + box.paintOffset;
        if (!box.shadowGlyphs.isEmpty()) {
            const QPointF shadowOffset(style.shadowX, style.shadowY);
            const qreal blurRadius = style.shadowBlur;
            // 在 1080p 參考空間採固定 9 點九宮採樣模擬模糊，確保預覽與不同輸出解析度的模糊半徑一致。
            static constexpr QPointF blurTaps[9]{
                {0.0, 0.0}, {-1.0, 0.0}, {1.0, 0.0}, {0.0, -1.0}, {0.0, 1.0},
                {-0.7, -0.7}, {0.7, -0.7}, {-0.7, 0.7}, {0.7, 0.7}
            };
            QColor shadowColor = style.shadowColor;
            if (blurRadius > 0.0) {
                const double perTapAlpha = 1.0 - std::pow(1.0 - 0.95 * double(shadowColor.alphaF()), 1.0 / 9.0);
                shadowColor.setAlphaF(float(perTapAlpha));
            }
            painter.setPen(shadowColor);

            const int tapCount = (blurRadius > 0.0) ? 9 : 1;
            for (int tap = 0; tap < tapCount; ++tap) {
                const QPointF tapOrigin = origin + shadowOffset + blurTaps[tap] * blurRadius;
                for (const QGlyphRun &glyphs : box.shadowGlyphs) {
                    painter.drawGlyphRun(tapOrigin, glyphs);
                }
            }
        }

        for (const auto &layoutRun : box.paragraphs) {
            layoutRun->draw(&painter, origin);
        }
    }
    painter.restore();
}

void SubtitleRenderer::paintGuides(QPainter &painter,
                                   const SubtitleLayout &layout,
                                   const QRectF &videoRect,
                                   const QVector<quint64> &selected)
{
    if (layout.reference.isEmpty() || videoRect.isEmpty()) {
        return;
    }

    painter.save();
    enterReferenceSpace(painter, layout, videoRect);

    for (const SubtitleLayout::Box &box : layout.boxes) {
        if (!box.caption.editable) {
            QPen lockedPen(QColor(150, 150, 150, 180), 0);
            lockedPen.setStyle(Qt::DotLine);
            painter.setPen(lockedPen);
            painter.setBrush(Qt::NoBrush);
            painter.drawRect(box.rect);
            continue;
        }

        // 選取與拖曳外框保留原本軌道代表色；被選取項目加粗為虛線框。
        QPen guidePen(box.caption.color, 0);
        if (selected.contains(box.caption.id)) {
            guidePen.setWidthF(2.0);
            guidePen.setStyle(Qt::DashLine);
        }
        painter.setPen(guidePen);
        painter.setBrush(Qt::NoBrush);
        painter.drawRect(box.rect);
    }
    painter.restore();
}

QRectF SubtitleRenderer::fit(const QRectF &area, double displayAspect)
{
    if (area.isEmpty() || !std::isfinite(displayAspect) || displayAspect <= 0.0) {
        return {};
    }
    QSizeF fittedSize(displayAspect, 1.0);
    fittedSize.scale(area.size(), Qt::KeepAspectRatio);
    QRectF result(QPointF(), fittedSize);
    result.moveCenter(area.center());
    return result;
}

// ============================================================================
// SubtitleOverlay 稀疏透明 PNG 圖層與 ffconcat 清單生成
// ============================================================================

namespace {

struct SweepEvent {
    qint64 time;
    int rank;
    bool start;
};

struct OverlayCue {
    int row;
    int track;
    qint64 start;
    qint64 end;
    RenderCaption caption;
    int appearance = 0;
};

// 將影響字幕視覺外觀的文字、完整樣式與定位參數直接序列化為唯一識別鍵，供 PNG 圖層去重共用。
QByteArray buildAppearanceKey(const RenderCaption &caption)
{
    QByteArray key;
    QDataStream stream(&key, QIODevice::WriteOnly);

    const SubtitleStyle fallbackStyle;
    const SubtitleStyle &s = caption.resolvedStyle ? *caption.resolvedStyle : fallbackStyle;
    stream << caption.text
           << s.family << s.size << int(s.weight)
           << s.textColor << s.outlineColor << s.outlineWidth
           << int(s.horizontalAlignment) << s.position
           << s.lineSpacing << s.trackSpacing
           << s.horizontalPadding << s.verticalPadding
           << s.safeHorizontal << s.safeVertical
           << s.italic << s.underline << s.strikeOut << s.letterSpacing
           << int(s.verticalAlignment)
           << s.backgroundColor << s.backgroundPadding << s.backgroundRadius
           << s.shadowColor << s.shadowX << s.shadowY << s.shadowBlur;

    const SubtitlePlacement &p = caption.placement;
    stream << p.manual << p.x << p.y << int(p.anchor) << p.width << p.height << p.wrap;
    return key;
}

// 具備嚴格位元組配額上限的 PNG 輸出檔案包裝器，超出暫存或磁碟剩餘預算時立即中止寫入。
class BoundedPngFile final : public QFile {
public:
    BoundedPngFile(const QString &path, qint64 budget)
        : QFile(path)
        , remaining(budget)
    {
    }

    bool hitLimit = false;
    qint64 bytesLeft() const { return remaining; }

protected:
    qint64 writeData(const char *data, qint64 length) override
    {
        if (length > remaining) {
            hitLimit = true;
            return -1;
        }
        const qint64 written = QFile::writeData(data, length);
        if (written > 0) {
            remaining -= written;
        }
        return written;
    }

private:
    qint64 remaining;
};

QString formatConcatTimestamp(qint64 milliseconds)
{
    return QStringLiteral("%1.%2")
        .arg(milliseconds / 1000)
        .arg(milliseconds % 1000, 3, 10, QLatin1Char('0'));
}

bool arePngFilesIdentical(const QDir &dir,
                          const QString &first,
                          const QString &second,
                          const std::atomic_bool *cancel)
{
    QFile fileA(dir.filePath(first));
    QFile fileB(dir.filePath(second));
    if (fileA.size() != fileB.size()
        || !fileA.open(QIODevice::ReadOnly)
        || !fileB.open(QIODevice::ReadOnly)) {
        return false;
    }

    while (!fileA.atEnd()) {
        if (cancel && cancel->load()) {
            return false;
        }
        if (fileA.read(65536) != fileB.read(65536)
            || fileA.error() != QFileDevice::NoError
            || fileB.error() != QFileDevice::NoError) {
            return false;
        }
    }
    return fileB.atEnd();
}

} // namespace

SubtitleOverlay::Result SubtitleOverlay::prepare(const QString &directory,
                                                 const QVector<SubtitleItem> &cues,
                                                 const QVector<SubtitleTrack> &tracks,
                                                 const SubtitleStyle &style,
                                                 const QSize &storage,
                                                 double displayAspect,
                                                 qint64 videoEnd,
                                                 const std::atomic_bool *cancel,
                                                 Limits limits,
                                                 const std::function<void(int)> &progress)
{
    const auto isCancelled = [cancel]() { return cancel && cancel->load(); };
    const auto makeCancelled = []() { return Result{false, QStringLiteral("已取消字幕準備")}; };
    const auto makeDiskError = []() { return Result{false, QStringLiteral("寫入字幕暫存檔失敗，請檢查空間及權限")}; };
    const auto makeLimitError = []() { return Result{false, QStringLiteral("字幕暫存資源超出上限，請減少字幕事件或分批輸出")}; };

    if (isCancelled()) {
        return makeCancelled();
    }
    if (cues.size() > INT_MAX) {
        return makeLimitError();
    }

    const QHash<quint64, int> trackRanks = subtitleTrackRanks(tracks);
    QVector<OverlayCue> ordered;
    ordered.reserve(qBound(qsizetype(0), qsizetype(limits.cues), cues.size()));

    QHash<QByteArray, int> appearanceIds;
    qint64 keyBytes = 0;

    for (int row = 0; row < cues.size(); ++row) {
        if (isCancelled()) {
            return makeCancelled();
        }

        const SubtitleItem &cue = cues[row];
        const qint64 start = qMax(qint64(0), cue.startMs);
        const qint64 end = (videoEnd > 0) ? qMin(videoEnd, cue.endMs) : cue.endMs;
        if (start >= end || cue.text.isEmpty()) {
            continue;
        }
        if (end > 9000000000000LL) {
            return {false, QStringLiteral("字幕時間超出輸出範圍")};
        }

        const int trackIndex = trackRanks.value(cue.trackId, -1);
        if (trackIndex < 0) {
            return {false, QStringLiteral("字幕軌道不存在")};
        }
        if (!tracks[trackIndex].exportEnabled) {
            continue;
        }
        if (ordered.size() >= limits.cues || ordered.size() >= INT_MAX / 2) {
            return makeLimitError();
        }
        if (cue.text.size() > maxCaptionCharacters) {
            return {false, QStringLiteral("字幕 #%1 文字過長，請分割後再輸出").arg(cue.id)};
        }

        RenderCaption caption = SubtitleRenderer::resolve(cue, tracks[trackIndex], style);
        const int effectiveFontSize = caption.resolvedStyle ? caption.resolvedStyle->size : style.size;
        if (qint64(storage.height()) * effectiveFontSize < 2160) {
            return {false, QStringLiteral("影片像素高度不足以輸出字幕 #%1 的字級").arg(cue.id)};
        }

        QByteArray key = buildAppearanceKey(caption);
        int appearance = appearanceIds.value(key, -1);
        if (appearance < 0) {
            keyBytes += key.size();
            if (keyBytes > limits.workingBytes / 4) {
                return makeLimitError();
            }
            appearance = int(appearanceIds.size());
            appearanceIds.insert(std::move(key), appearance);
        }
        ordered.append({row, trackIndex, start, end, std::move(caption), appearance});
    }
    appearanceIds.clear();

    if (ordered.isEmpty()) {
        return {};
    }
    if (storage.isEmpty()) {
        return makeLimitError();
    }

    // RGBA 格式轉換期間最多會同時持有預乘 Alpha 與非預乘 RGBA 兩張 32-bit 影像緩衝區（每像素共 8 bytes）。
    const qint64 pixels = qint64(storage.width()) * storage.height();
    if (pixels > limits.workingBytes / 8) {
        return {false, QStringLiteral("字幕暫存影像的像素記憶體需求超出上限")};
    }

    std::sort(ordered.begin(), ordered.end(), [&cues](const OverlayCue &a, const OverlayCue &b) {
        return subtitlePriorityBefore(a.track, cues[a.row].startMs, a.row,
                                      b.track, cues[b.row].startMs, b.row);
    });

    QVector<SweepEvent> events;
    events.reserve(2 * ordered.size());
    for (int rank = 0; rank < ordered.size(); ++rank) {
        events.append({ordered[rank].start, rank, true});
        events.append({ordered[rank].end, rank, false});
    }
    std::sort(events.begin(), events.end(), [](const SweepEvent &a, const SweepEvent &b) {
        if (a.time != b.time) {
            return a.time < b.time;
        }
        return a.start < b.start;
    });

    QDir dir(directory);
    QFile manifest(dir.filePath(QLatin1String(manifestName)));
    const QByteArray header = "ffconcat version 1.0\n";
    if (!manifest.open(QIODevice::WriteOnly | QIODevice::NewOnly)
        || manifest.write(header) != header.size()) {
        return makeDiskError();
    }

    QStorageInfo volume(dir.absolutePath());
    // 以依圖層順位排列的外觀代號陣列作為雜湊鍵，重用完全相同的透明字幕 PNG。
    QHash<QVector<int>, QString> cachedImages;
    keyBytes = 0;
    std::set<int> activeRanks;
    qint64 diskBytes = 0;
    qsizetype cursor = 0;
    qint64 currentTime = 0;
    int lastProgress = 0;
    QString previousImage;
    qint64 imageStartTime = 0;

    const auto writeManifestEntry = [&manifest](const QString &fileName, qint64 durationMs) {
        QByteArray entry = "file " + fileName.toLatin1() + "\noption framerate 1000\n";
        if (durationMs > 0) {
            entry += "duration " + formatConcatTimestamp(durationMs).toLatin1() + '\n';
        }
        return manifest.write(entry) == entry.size();
    };

    while (true) {
        if (isCancelled()) {
            return makeCancelled();
        }
        while (cursor < events.size() && events[cursor].time == currentTime) {
            const SweepEvent &event = events[cursor++];
            if (event.start) {
                activeRanks.insert(event.rank);
            } else {
                activeRanks.erase(event.rank);
            }
        }

        QVector<int> activeKey;
        activeKey.reserve(qsizetype(activeRanks.size()));
        for (const int rank : activeRanks) {
            activeKey.append(ordered[rank].appearance);
        }

        QString imageName = cachedImages.value(activeKey);
        const bool existedInCache = !imageName.isEmpty();

        if (!existedInCache) {
            if (cachedImages.size() >= limits.images || diskBytes >= limits.bytes) {
                return makeLimitError();
            }
            keyBytes += activeKey.size() * qint64(sizeof(int));
            if (keyBytes > limits.workingBytes / 16) {
                return makeLimitError();
            }

            const qint64 quotaRemaining = limits.bytes - diskBytes;
            volume.refresh();
            const qint64 freeBytes = volume.bytesAvailable();
            const bool diskLimited = volume.isReady() && freeBytes >= 0 && freeBytes < quotaRemaining;
            const qint64 writeBudget = diskLimited ? freeBytes : quotaRemaining;
            if (writeBudget <= 0) {
                return makeDiskError();
            }

            QVector<RenderCaption> captions;
            captions.reserve(activeKey.size());
            for (const int rank : activeRanks) {
                captions.append(ordered[rank].caption);
            }

            const SubtitleLayout currentLayout = SubtitleRenderer::layout(displayAspect, style, captions);
            if (currentLayout.overflow) {
                return {
                    false,
                    QStringLiteral("字幕在 %1 秒超出安全範圍，請縮小字級或調整字幕")
                        .arg(formatConcatTimestamp(currentTime))
                };
            }
            if (isCancelled()) {
                return makeCancelled();
            }

            QImage frame = SubtitleRenderer::rasterize(currentLayout, storage);
            if (frame.isNull()) {
                return {false, QStringLiteral("字幕解析度超過影像記憶體上限")};
            }

            // QPainter 使用預乘 Alpha 繪製，寫出 PNG 前須轉為非預乘 RGBA 供 FFmpeg alpha=straight 疊加。
            frame = frame.convertToFormat(QImage::Format_RGBA8888);
            if (frame.isNull()) {
                return {false, QStringLiteral("記憶體不足，無法建立透明字幕影像")};
            }

            imageName = QStringLiteral("caption-%1.png").arg(cachedImages.size());
            BoundedPngFile pngFile(dir.filePath(imageName), writeBudget);
            if (!pngFile.open(QIODevice::WriteOnly | QIODevice::NewOnly | QIODevice::Unbuffered)) {
                return makeDiskError();
            }

            QImageWriter writer(&pngFile, "png");
            if (!writer.write(frame) || pngFile.hitLimit || !pngFile.flush()) {
                return (pngFile.hitLimit && !diskLimited) ? makeLimitError() : makeDiskError();
            }
            if (isCancelled()) {
                return makeCancelled();
            }

            const qint64 bytesWritten = writeBudget - pngFile.bytesLeft();
            pngFile.close();

            // 若相鄰區間渲染出的 PNG 內容逐位元組完全相同，直接刪除新檔並合併為連續單一區段。
            if (!previousImage.isEmpty() && arePngFilesIdentical(dir, previousImage, imageName, cancel)) {
                if (!pngFile.remove()) {
                    return makeDiskError();
                }
                imageName = previousImage;
            } else {
                diskBytes += bytesWritten;
            }
            cachedImages.insert(activeKey, imageName);
        }

        if (isCancelled()) {
            return makeCancelled();
        }
        if (existedInCache
            && !previousImage.isEmpty()
            && imageName != previousImage
            && arePngFilesIdentical(dir, previousImage, imageName, cancel)) {
            imageName = previousImage;
        }
        if (isCancelled()) {
            return makeCancelled();
        }

        if (imageName != previousImage) {
            if (!previousImage.isEmpty() && !writeManifestEntry(previousImage, currentTime - imageStartTime)) {
                return makeDiskError();
            }
            previousImage = imageName;
            imageStartTime = currentTime;
        }

        const int percent = int(100LL * cursor / events.size());
        if (progress && percent > lastProgress) {
            lastProgress = percent;
            progress(percent);
        }
        if (cursor == events.size()) {
            break;
        }
        currentTime = events[cursor].time;
    }

    // 尾端寫入最後一張空白透明圖（無 duration），確保 FFmpeg repeatlast=1 在最後一筆字幕結束後清空畫面。
    if (!writeManifestEntry(previousImage, 0) || !manifest.flush()) {
        return makeDiskError();
    }
    return {true, {}};
}

#pragma once

#include "subtitlemodel.h"

#include <QGlyphRun>
#include <QImage>
#include <QPointF>
#include <QRectF>
#include <QSize>
#include <QSizeF>
#include <QString>
#include <QStringList>
#include <QVector>
#include <atomic>
#include <functional>
#include <memory>
#include <optional>

class QPainter;
class QTextLayout;

// ============================================================================
// 共用字幕渲染輸入與排版結果結構
// ============================================================================

// 單筆待繪製字幕快照：預覽與影片輸出共用，color 與 editable 僅供編輯外框使用。
struct RenderCaption {
    QString text;
    QColor color{};
    quint64 id = 0;
    std::optional<SubtitleStyle> resolvedStyle{};
    SubtitlePlacement placement{};
    bool editable = true;

    bool operator==(const RenderCaption &other) const
    {
        return text == other.text
            && color == other.color
            && id == other.id
            && resolvedStyle == other.resolvedStyle
            && placement == other.placement
            && editable == other.editable;
    }
    bool operator!=(const RenderCaption &other) const { return !(*this == other); }
};

// 1080p 參考空間排版結果：可等比縮放繪製至任意預覽矩形或輸出像素光柵。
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

// ============================================================================
// SubtitleRenderer：預覽、樣式示例與影片輸出共用的 1080p 排版繪製核心
// ============================================================================

namespace SubtitleRenderer {

inline constexpr qreal referenceHeight = 1080.0;

RenderCaption resolve(const SubtitleItem &cue,
                      const SubtitleTrack &track,
                      const SubtitleStyle &project,
                      QColor guideColor = {});

QPointF anchorFraction(SubtitlePlacement::Anchor anchor);
QPointF anchorPosition(const QRectF &box, SubtitlePlacement::Anchor anchor);
QPointF toReference(const QPointF &point, const QRectF &videoRect, const QSizeF &space);
QRectF toWidget(const QRectF &box, const QRectF &videoRect, const QSizeF &space);

// 顯示參考空間固定為高 1080、寬 1080 * DAR 的正方像素座標系；非方形像素影片於光柵化時縮放補償。
SubtitleLayout layout(double displayAspect,
                      const SubtitleStyle &style,
                      const QVector<RenderCaption> &captions,
                      const SubtitleLayout *previous = nullptr);

void paint(QPainter &painter, const SubtitleLayout &layout, const QRectF &target);
QImage rasterize(const SubtitleLayout &layout, const QSize &storageSize);
void paintGuides(QPainter &painter,
                 const SubtitleLayout &layout,
                 const QRectF &videoRect,
                 const QVector<quint64> &selected);
QRectF fit(const QRectF &area, double displayAspect);

} // namespace SubtitleRenderer

// ============================================================================
// SubtitleOverlay：MP4 匯出專用稀疏透明 PNG 圖層與 ffconcat 清單產生器
// ============================================================================

namespace SubtitleOverlay {

inline constexpr auto manifestName = "captions.ffconcat";

struct Limits {
    int cues = 20000;
    int images = 12000;
    qint64 bytes = 8LL * 1024 * 1024 * 1024;
    qint64 workingBytes = 256LL * 1024 * 1024;
};

struct Result {
    bool hasStream = false;
    QString error;
};

// 於輸出工作的獨立暫存資料夾內產生稀疏透明 PNG 與媒體相對毫秒時間的 ffconcat 清單。
Result prepare(const QString &directory,
               const QVector<SubtitleItem> &cues,
               const QVector<SubtitleTrack> &tracks,
               const SubtitleStyle &style,
               const QSize &storage,
               double displayAspect,
               qint64 videoEnd,
               const std::atomic_bool *cancel = nullptr,
               Limits limits = {},
               const std::function<void(int)> &progress = {});

} // namespace SubtitleOverlay

#include "timelinewidget.h"
#include "studiotheme.h"
#include "subtitlemodel.h"

#include <QApplication>
#include <QContextMenuEvent>
#include <QFocusEvent>
#include <QHash>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QScrollBar>
#include <QTimer>
#include <QWheelEvent>

#include <algorithm>
#include <climits>
#include <cmath>
#include <tuple>

namespace {

constexpr int rulerHeight         = 30;
constexpr int firstCueY           = 32;
constexpr int lanePitch           = 34;
constexpr int cueHeight           = 28;
constexpr int minimumCueWidth     = 2;
constexpr int snapTolerancePixels = 8;

// 用於快速去除完全重疊且被上層遮蔽的不透明字幕矩形，避免萬筆完全重疊時重複繪圖。
struct CoveredCueSpan {
    int x = 0;
    int y = 0;
    int width = 0;

    bool operator==(const CoveredCueSpan &rhs) const
    {
        return x == rhs.x && y == rhs.y && width == rhs.width;
    }
};

size_t qHash(const CoveredCueSpan &span, size_t seed = 0) noexcept
{
    return qHashMulti(seed, span.x, span.y, span.width);
}

} // namespace

// ============================================================================
// TimelineWidget 建構、索引維護與範圍計算
// ============================================================================

TimelineWidget::TimelineWidget(const QVector<SubtitleItem> *data, QWidget *parent)
    : QAbstractScrollArea(parent)
    , edgeTimer(new QTimer(this))
    , seekTimer(new QTimer(this))
    , items(data)
{
    setObjectName(QStringLiteral("timelineWidget"));
    setMinimumHeight(110);
    setMaximumHeight(420);
    setFrameShape(QFrame::NoFrame);
    setFocusPolicy(Qt::StrongFocus);
    viewport()->setMouseTracking(true);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOn);

    connect(horizontalScrollBar(), &QScrollBar::valueChanged, this, [this]() {
        visibleRowsDirty = true;
        // 區分程式內部跟隨捲動與使用者手動捲動；手動捲動時自動關閉 Auto Follow。
        if (!internalScroll) {
            setAutoFollow(false);
        }
        viewport()->update();
    });

    connect(verticalScrollBar(), &QScrollBar::valueChanged, this, [this]() {
        visibleRowsDirty = true;
        viewport()->update();
    });

    edgeTimer->setInterval(30);
    connect(edgeTimer, &QTimer::timeout, this, &TimelineWidget::edgeScroll);

    seekTimer->setSingleShot(true);
    seekTimer->setTimerType(Qt::PreciseTimer);
    connect(seekTimer, &QTimer::timeout, this, &TimelineWidget::flushSeek);

    rebuildCueIndex();
}

void TimelineWidget::setMedia(bool enabled, const QString &name)
{
    if (!enabled || name != videoName) {
        cancelDrag();
    }
    seeking = enabled;
    videoName = name;
    viewport()->update();
}

void TimelineWidget::dataChanged()
{
    // 先重建索引再取消拖曳，確保主視窗收到 editCancelled 回呼時時間軸索引已與最新模型一致。
    rebuildCueIndex();
    if (mode != Idle) {
        cancelDrag();
    }
    updateRanges();
    viewport()->update();
}

void TimelineWidget::rebuildCueIndex()
{
    const QHash<quint64, int> ranks = tracks ? subtitleTrackRanks(*tracks) : QHash<quint64, int>{};
    laneCount = tracks ? qMax(1, int(tracks->size())) : 1;

    const qsizetype cueCount = items ? items->size() : 0;
    lanes.resize(cueCount);
    cuesByLane.clear();
    cuesByLane.resize(laneCount);
    snapBoundaries.clear();
    snapBoundaries.reserve(2 * cueCount);
    visibleRowsDirty = true;

    for (int row = 0; row < cueCount; ++row) {
        const SubtitleItem &cue = items->at(row);
        const int lane = ranks.value(cue.trackId, 0);
        lanes[row] = lane;
        cuesByLane[lane].append(LaneCue{row, cue.startMs, qMax(cue.startMs, cue.endMs)});
        snapBoundaries.append(SnapBoundary{cue.startMs, row, false});
        snapBoundaries.append(SnapBoundary{cue.endMs, row, true});
    }

    // 同一毫秒維持模型列序由小到大，且起點排在終點之前，與舊版線性掃描的等距裁決完全相容。
    std::sort(snapBoundaries.begin(), snapBoundaries.end(),
              [](const SnapBoundary &a, const SnapBoundary &b) {
        return std::tie(a.timeMs, a.row, a.isEnd) < std::tie(b.timeMs, b.row, b.isEnd);
    });

    for (QVector<LaneCue> &lane : cuesByLane) {
        std::sort(lane.begin(), lane.end(), [](const LaneCue &a, const LaneCue &b) {
            return std::tie(a.startMs, a.row) < std::tie(b.startMs, b.row);
        });

        // 紀錄前綴最晚結束時間（furthestEndMs），確保從遠處開始、延伸覆蓋目前視窗的長字幕不會被漏判。
        qint64 furthestEndMs = 0;
        for (LaneCue &entry : lane) {
            furthestEndMs = qMax(furthestEndMs, entry.furthestEndMs);
            entry.furthestEndMs = furthestEndMs;
        }
    }
}

void TimelineWidget::setDuration(qint64 value)
{
    duration = qMax(qint64(0), value);
    updateRanges();
    viewport()->update();
}

void TimelineWidget::setPosition(qint64 value)
{
    const qint64 oldPlayheadX = position / scale - horizontalScrollBar()->value() + labelWidth;
    position = qMax(qint64(0), value);
    const qint64 newPlayheadX = position / scale - horizontalScrollBar()->value() + labelWidth;

    if (follow && mode == Idle && (newPlayheadX < labelWidth || newPlayheadX >= viewport()->width())) {
        internalScroll = true;
        horizontalScrollBar()->setValue(
            int(qMin(position / scale, qint64(horizontalScrollBar()->maximum()))));
        internalScroll = false;
        viewport()->update();
        return;
    }

    if (oldPlayheadX == newPlayheadX) {
        return;
    }

    // 一般播放僅局部重繪播放線移動前後的狹長區域，避免整張時間軸每幀全量重繪。
    for (const qint64 px : {oldPlayheadX, newPlayheadX}) {
        if (px >= labelWidth - 9 && px < viewport()->width() + 9) {
            viewport()->update(QRect(int(px) - 9, 0, 19, viewport()->height()));
        }
    }
}

void TimelineWidget::setSelection(const QSet<quint64> &ids)
{
    if (selected == ids) {
        return;
    }
    selected = ids;
    viewport()->update();
}

void TimelineWidget::setZoom(int millisecondsPerPixel)
{
    cancelDrag();
    scale = qBound(1, millisecondsPerPixel, 1000000);
    updateRanges();
    viewport()->update();
}

void TimelineWidget::updateRanges()
{
    visibleRowsDirty = true;
    qint64 timelineEndMs = qMax(duration, qint64(1000));
    if (items) {
        for (const SubtitleItem &cue : *items) {
            timelineEndMs = qMax(timelineEndMs, cue.endMs);
        }
    }

    // 超長時間軸自動提高最小 ms/px 倍率下限，防止水平捲軸整數範圍溢位。
    scale = qMax(scale, timelineEndMs / (INT_MAX - 1000) + 1);

    const int contentWidth = qMax(1, viewport()->width() - labelWidth);
    internalScroll = true;
    horizontalScrollBar()->setRange(
        0, int(qMax(qint64(0), timelineEndMs / scale + 20 - contentWidth)));
    horizontalScrollBar()->setPageStep(contentWidth);
    verticalScrollBar()->setRange(
        0, qMax(0, 70 + laneCount * lanePitch - viewport()->height()));
    internalScroll = false;

    emit zoomChanged(int(scale));
}

QRect TimelineWidget::timeRect(qint64 start, qint64 end, int lane) const
{
    const qint64 rawX = start / scale - horizontalScrollBar()->value() + labelWidth;
    // 先在 64 位元整數空間換算像素再夾限至 QRect 安全範圍，避免超長毫秒座標溢位截斷。
    const qint64 left = qBound(qint64(INT_MIN + 1), rawX, qint64(INT_MAX - 2));
    const qint64 width = qBound(qint64(minimumCueWidth),
                                (end - start) / scale,
                                qint64(INT_MAX) - qMax(qint64(0), left));
    const int top = firstCueY + lane * lanePitch - verticalScrollBar()->value();
    return QRect(int(left), top, int(width), cueHeight);
}

bool TimelineWidget::hasCueRow(int row) const
{
    return items && row >= 0 && row < items->size();
}

QRect TimelineWidget::cueRect(int row) const
{
    if (!hasCueRow(row)) {
        return {};
    }
    const SubtitleItem &cue = items->at(row);
    return timeRect(cue.startMs, cue.endMs, lanes.value(row));
}

qint64 TimelineWidget::tickInterval() const
{
    qint64 tickMs = 1000;
    while (tickMs / scale < 130) {
        tickMs *= 2;
    }
    return tickMs;
}

void TimelineWidget::resizeEvent(QResizeEvent *event)
{
    QAbstractScrollArea::resizeEvent(event);
    updateRanges();
}

// ============================================================================
// 時間軸畫面繪製（刻度尺、可見字幕過濾、遮蔽剔除、V1 參考軌與固定左欄）
// ============================================================================

void TimelineWidget::paintEvent(QPaintEvent *event)
{
    QPainter p(viewport());
    const QRect viewRect = viewport()->rect();
    p.fillRect(viewRect, QColor(QStringLiteral("#141414")));

    const int contentWidth = qMax(0, viewRect.width() - labelWidth);
    p.save();
    p.setClipRect(QRect(labelWidth, 0, contentWidth, viewRect.height()));

    // 1. 繪製上方時間刻度尺與垂直輔助格線
    p.fillRect(QRect(labelWidth, 0, contentWidth, rulerHeight), QColor(QStringLiteral("#1E1E1E")));
    p.setPen(QColor(QStringLiteral("#333333")));
    p.drawLine(labelWidth, rulerHeight - 1, viewRect.width(), rulerHeight - 1);

    const qint64 hOffset = horizontalScrollBar()->value();
    const qint64 majorTick = tickInterval();
    const qint64 firstTick = (hOffset * scale) / majorTick * majorTick;

    for (qint64 t = firstTick; t / scale - hOffset + labelWidth < viewRect.width(); t += majorTick) {
        const int majorX = int(t / scale - hOffset + labelWidth);
        p.setPen(QPen(QColor(QStringLiteral("#2A2A2A")), 1, Qt::DashLine));
        p.drawLine(majorX, rulerHeight, majorX, viewRect.height());

        p.setPen(QColor(QStringLiteral("#A4A4A4")));
        p.drawLine(majorX, 21, majorX, rulerHeight - 1);
        p.drawText(majorX + 4, 17, SubtitleItem::formatTime(t));

        for (int sub = 1; sub < 5; ++sub) {
            const int minorX = int((t + majorTick * sub / 5) / scale - hOffset + labelWidth);
            p.setPen(QColor(QStringLiteral("#525252")));
            p.drawLine(minorX, 25, minorX, rulerHeight - 1);
            p.setPen(QPen(QColor(QStringLiteral("#1D1D1D")), 1, Qt::DashLine));
            p.drawLine(minorX, rulerHeight, minorX, viewRect.height());
        }
    }

    // 2. 利用各軌二分搜尋索引重建目前捲動視窗內的可見字幕列（O(可見軌數 * log M + K log K)）
    if (visibleRowsDirty) {
        visibleRows.clear();
        if (items && !items->isEmpty() && !cuesByLane.isEmpty()) {
            const int vOffset = verticalScrollBar()->value();
            const int firstLane = qMax(0, (viewRect.top() + vOffset - firstCueY - cueHeight) / lanePitch);
            const int lastLane = qMin(int(cuesByLane.size()) - 1,
                                      (viewRect.bottom() + vOffset - firstCueY) / lanePitch);

            const qint64 leftTimePixel =
                qint64(qMax(0, viewRect.left() - labelWidth)) + hOffset - (minimumCueWidth - 1);
            const qint64 rightTimePixel =
                qint64(qMax(0, viewRect.right() - labelWidth)) + hOffset;

            for (int laneIdx = firstLane; laneIdx <= lastLane; ++laneIdx) {
                const QVector<LaneCue> &lane = cuesByLane.at(laneIdx);
                const auto endIt = std::upper_bound(
                    lane.cbegin(), lane.cend(), rightTimePixel,
                    [this](qint64 pixel, const LaneCue &entry) {
                        return pixel < entry.startMs / scale;
                    });
                const auto beginIt = std::lower_bound(
                    lane.cbegin(), endIt, leftTimePixel,
                    [this](const LaneCue &entry, qint64 pixel) {
                        return entry.furthestEndMs / scale < pixel;
                    });

                for (auto it = beginIt; it != endIt; ++it) {
                    if (cueRect(it->row).intersects(viewRect)) {
                        visibleRows.append(it->row);
                    }
                }
            }

            std::sort(visibleRows.begin(), visibleRows.end(), [this](int a, int b) {
                return std::tie((*items)[a].startMs, a) < std::tie((*items)[b].startMs, b);
            });
        }
        visibleRowsDirty = false;
    }

    // 3. 繪製軌道內容區的字幕方塊（先剔除被相同矩形完全遮住的下層方塊）
    p.setClipRect(QRect(labelWidth, rulerHeight, contentWidth, qMax(0, viewRect.height() - rulerHeight)));

    const QHash<quint64, int> trackRanks = tracks ? subtitleTrackRanks(*tracks) : QHash<quint64, int>{};
    const auto findTrack = [this, &trackRanks](quint64 trackId) -> const SubtitleTrack * {
        if (!tracks) {
            return nullptr;
        }
        const int idx = trackRanks.value(trackId, -1);
        return (idx >= 0 && idx < tracks->size()) ? &tracks->at(idx) : nullptr;
    };

    const auto drawCueBox = [&](const QRect &rect,
                                const QString &text,
                                bool highlighted,
                                bool invalid,
                                quint64 trackId,
                                bool isDraft) {
        const SubtitleTrack *track = findTrack(trackId);
        const bool locked = track && track->locked;
        const bool hidden = track && !track->visible;

        const QColor accent = invalid
            ? QColor(QStringLiteral("#EF4444"))
            : (isDraft ? StudioTheme::dragGuideColor() : subtitleTrackColor(trackId));

        const QColor fill = invalid
            ? QColor(QStringLiteral("#3A1A1A"))
            : (isDraft ? QColor(QStringLiteral("#3A1822"))
                       : (highlighted ? QColor(QStringLiteral("#3E3E3E"))
                                      : (locked ? QColor(QStringLiteral("#1C1C1C"))
                                                : QColor(QStringLiteral("#262626")))));

        QPen borderPen(accent, (highlighted || isDraft || invalid) ? 2 : 1);
        if (isDraft || hidden || locked) {
            borderPen.setStyle(Qt::DashLine);
        }
        p.setPen(borderPen);
        p.setBrush(fill);

        const QRect box = rect.adjusted(0, 1, 0, -1);
        p.drawRect(box);
        if (box.width() >= 6) {
            p.fillRect(QRect(box.left() + 1, box.top() + 1, 3, qMax(1, box.height() - 1)), accent);
        }

        p.setPen(locked
            ? QColor(QStringLiteral("#7A7A7A"))
            : (highlighted ? QColor(QStringLiteral("#FFFFFF")) : QColor(QStringLiteral("#E2E2E2"))));

        const QRect visibleBox = rect.intersected(QRect(labelWidth, 0, contentWidth, viewRect.height()));
        const QString displayLabel = locked
            ? (QStringLiteral("[鎖] ") + text.simplified())
            : text.simplified();
        const QString elided =
            fontMetrics().elidedText(displayLabel, Qt::ElideRight, qMax(0, visibleBox.width() - 12));
        p.drawText(visibleBox.adjusted(7, 0, -5, 0), Qt::AlignVCenter, elided);
    };

    QVector<int> drawOrder;
    drawOrder.reserve(visibleRows.size());
    if (selected.isEmpty()) {
        for (const int row : visibleRows) {
            if (hasCueRow(row)) {
                drawOrder.append(row);
            }
        }
    } else {
        for (const int row : visibleRows) {
            if (hasCueRow(row) && !selected.contains(items->at(row).id)) {
                drawOrder.append(row);
            }
        }
        for (const int row : visibleRows) {
            if (hasCueRow(row) && selected.contains(items->at(row).id)) {
                drawOrder.append(row);
            }
        }
    }

    QVector<int> paintRows;
    paintRows.reserve(drawOrder.size());
    QSet<CoveredCueSpan> coveredSpans;
    coveredSpans.reserve(drawOrder.size());

    for (auto it = drawOrder.crbegin(); it != drawOrder.crend(); ++it) {
        const int row = *it;
        if (moved && row == editRow) {
            continue;
        }
        const QRect rect = cueRect(row);
        if (!event->region().intersects(rect)) {
            continue;
        }
        const CoveredCueSpan span{rect.x(), rect.y(), rect.width()};
        if (!coveredSpans.contains(span)) {
            coveredSpans.insert(span);
            paintRows.append(row);
        }
    }

    for (auto it = paintRows.crbegin(); it != paintRows.crend(); ++it) {
        const SubtitleItem &cue = (*items)[*it];
        drawCueBox(cueRect(*it), cue.text, selected.contains(cue.id), false, cue.trackId, false);
    }

    if (moved && hasCueRow(editRow)) {
        const int draftLane = trackRanks.value(previewTrack, 0);
        const QString draftLabel = SubtitleItem::formatTime(previewStart)
            + QStringLiteral(" – ")
            + SubtitleItem::formatTime(previewEnd)
            + QStringLiteral("  ")
            + original.text;
        drawCueBox(timeRect(previewStart, previewEnd, draftLane),
                   draftLabel,
                   true,
                   !validEdit,
                   previewTrack,
                   true);
    }

    // 4. 繪製底部 V1 影片長度參考軌
    if (!videoName.isEmpty() && duration > 0) {
        const QRect videoTrackRect = timeRect(0, duration, laneCount);
        p.setPen(QColor(QStringLiteral("#484848")));
        p.setBrush(QColor(QStringLiteral("#222222")));
        p.drawRect(videoTrackRect);
        p.setPen(QColor(QStringLiteral("#A4A4A4")));
        const QString videoSummary =
            QStringLiteral("%1 [00:00:00,000 – %2]").arg(videoName, SubtitleItem::formatTime(duration));
        p.drawText(videoTrackRect.intersected(viewRect).adjusted(6, 0, -6, 0),
                   Qt::AlignVCenter,
                   videoSummary);
    }

    // 5. 繪製紅色播放指標線與頂端五邊形箭頭
    p.setClipRect(QRect(labelWidth, 0, contentWidth, viewRect.height()));
    const qint64 playheadX = position / scale - hOffset + labelWidth;
    if (playheadX >= labelWidth && playheadX < viewRect.width()) {
        const int px = int(playheadX);
        p.setPen(QPen(QColor(QStringLiteral("#EF4444")), 2));
        p.drawLine(px, 0, px, viewRect.height());
        p.setBrush(QColor(QStringLiteral("#EF4444")));
        p.drawPolygon(QPolygon({
            QPoint(px - 6, 0),
            QPoint(px + 6, 0),
            QPoint(px + 6, 8),
            QPoint(px, 14),
            QPoint(px - 6, 8)
        }));
    }
    p.restore();

    // 6. 繪製固定不隨水平捲動的左側軌道標籤欄
    p.fillRect(QRect(0, 0, labelWidth, viewRect.height()), QColor(QStringLiteral("#232323")));
    p.setPen(QColor(QStringLiteral("#333333")));
    p.drawLine(labelWidth - 1, 0, labelWidth - 1, viewRect.height());
    p.setClipRect(QRect(0, rulerHeight, labelWidth, qMax(0, viewRect.height() - rulerHeight)));

    for (int lane = 0; lane <= laneCount; ++lane) {
        const QRect labelRect(0,
                              firstCueY + lane * lanePitch - verticalScrollBar()->value(),
                              labelWidth - 4,
                              cueHeight);
        if (labelRect.bottom() < rulerHeight) {
            continue;
        }

        if (lane < laneCount && tracks && lane < tracks->size()) {
            const SubtitleTrack &track = tracks->at(lane);
            p.fillRect(QRect(0, labelRect.top() + 2, 3, labelRect.height() - 4),
                       subtitleTrackColor(track.id));

            QString stateFlags;
            if (!track.visible) {
                stateFlags += QStringLiteral("隱");
            }
            if (track.locked) {
                stateFlags += QStringLiteral("鎖");
            }
            if (!track.exportEnabled) {
                stateFlags += QStringLiteral("停");
            }

            const QString label = stateFlags.isEmpty()
                ? subtitleTrackLabel(track)
                : QStringLiteral("%1 [%2]").arg(track.name, stateFlags);
            p.setPen(track.locked ? QColor(QStringLiteral("#888888")) : subtitleTrackColor(track.id));
            p.drawText(labelRect.adjusted(7, 0, -2, 0),
                       Qt::AlignVCenter,
                       fontMetrics().elidedText(label, Qt::ElideRight, qMax(10, labelRect.width() - 9)));
        } else {
            p.setPen(QColor(QStringLiteral("#A4A4A4")));
            p.drawText(labelRect.adjusted(7, 0, -4, 0),
                       Qt::AlignVCenter,
                       (lane == laneCount) ? QStringLiteral("V1 影片") : QStringLiteral("S1"));
        }
    }

    p.setClipping(false);
    p.fillRect(QRect(0, 0, labelWidth - 1, rulerHeight - 1), QColor(QStringLiteral("#232323")));
    p.setPen(QColor(QStringLiteral("#333333")));
    p.drawLine(0, rulerHeight - 1, labelWidth, rulerHeight - 1);
    p.setPen(QColor(QStringLiteral("#A4A4A4")));
    p.drawText(QRect(7, 0, labelWidth - 8, rulerHeight - 1), Qt::AlignVCenter, tr("字幕軌道"));
}

// ============================================================================
// 座標轉換、二分搜尋吸附（snapDelta）與互動拖曳邏輯
// ============================================================================

qint64 TimelineWidget::rawTimeAt(int x) const
{
    return (qint64(x) - labelWidth + horizontalScrollBar()->value()) * scale;
}

qint64 TimelineWidget::targetAt(int x) const
{
    return qBound(qint64(0), rawTimeAt(x), duration);
}

void TimelineWidget::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton || event->pos().x() < labelWidth) {
        return;
    }

    setFocus();
    pointer = event->pos();
    pressPoint = pointer;
    pressTime = rawTimeAt(pointer.x());
    moved = false;
    horizontalDrag = false;

    const qint64 playheadX = position / scale - horizontalScrollBar()->value() + labelWidth;
    const int hit = hitCue(pointer);

    // 刻度區點擊或空白處鄰近播放線時啟動播放線拖曳；字幕重疊於播放線上時則優先選取字幕。
    if (seeking && (pointer.y() < rulerHeight || (hit < 0 && qAbs(pointer.x() - playheadX) <= 7))) {
        mode = Playhead;
        resetSeek();
        edgeTimer->start();
        return;
    }

    if (hit >= 0) {
        const quint64 id = (*items)[hit].id;
        const bool toggleSelection = event->modifiers().testFlag(Qt::ControlModifier);
        emit selectionRequested(id, toggleSelection);
        emit subtitleClicked(id);
        if (toggleSelection) {
            return;
        }

        // selectionRequested 為同步訊號，需確認接收端未在回呼期間移除或重排此字幕。
        if (!hasCueRow(hit) || items->at(hit).id != id) {
            return;
        }
        const int trackIdx = tracks ? subtitleTrackIndex(*tracks, items->at(hit).trackId) : -1;
        if (trackIdx >= 0 && (*tracks)[trackIdx].locked) {
            return;
        }

        editRow = hit;
        original = (*items)[hit];
        previewStart = original.startMs;
        previewEnd = original.endMs;
        previewTrack = original.trackId;
        mode = cueMode(hit, pointer, event->modifiers().testFlag(Qt::AltModifier));
        validEdit = true;
        return;
    }

    if (seeking) {
        emit seekRequested(targetAt(pointer.x()));
    }
}

qint64 TimelineWidget::snapDelta(qint64 startMs, qint64 endMs, bool both) const
{
    if (!snapping) {
        return 0;
    }

    qint64 bestDistanceMs = snapTolerancePixels * scale + 1;
    qint64 resultMs = 0;

    const auto considerFixedTarget = [&](qint64 targetMs) {
        const auto testEdge = [&](qint64 edgeMs) {
            const qint64 deltaMs = targetMs - edgeMs;
            if (qAbs(deltaMs) < bestDistanceMs) {
                bestDistanceMs = qAbs(deltaMs);
                resultMs = deltaMs;
            }
        };
        testEdge(startMs);
        if (both) {
            testEdge(endMs);
        }
    };

    // 等距裁決優先順序：影片起點（0）→ 影片結尾 → 播放線 → 其他字幕邊界 → 次刻度線。
    considerFixedTarget(0);
    if (!videoName.isEmpty()) {
        considerFixedTarget(duration);
    }
    considerFixedTarget(position);

    const SnapBoundary *bestBoundary = nullptr;
    const auto considerBoundary = [&](const SnapBoundary &boundary, qint64 edgeMs) {
        const qint64 deltaMs = boundary.timeMs - edgeMs;
        const qint64 distanceMs = qAbs(deltaMs);
        const bool winsTie = (distanceMs == bestDistanceMs)
            && bestBoundary
            && (std::tie(boundary.row, boundary.isEnd) < std::tie(bestBoundary->row, bestBoundary->isEnd));

        if (distanceMs < bestDistanceMs || winsTie) {
            bestDistanceMs = distanceMs;
            bestBoundary = &boundary;
            resultMs = deltaMs;
        }
    };

    const auto byTime = [](const SnapBoundary &boundary, qint64 timeMs) {
        return boundary.timeMs < timeMs;
    };

    const auto considerNearestBoundaries = [&](qint64 edgeMs) {
        const auto first = snapBoundaries.cbegin();
        const auto last = snapBoundaries.cend();
        const auto split = std::lower_bound(first, last, edgeMs, byTime);

        auto right = split;
        while (right != last && right->row == editRow) {
            ++right;
        }
        if (right != last) {
            considerBoundary(*right, edgeMs);
        }

        // 左側先找到最近的有效毫秒值，再跳回該時間群組的第一筆非自身邊界，保留較小模型列號優先權。
        auto left = split;
        while (left != first) {
            --left;
            if (left->row == editRow) {
                continue;
            }
            auto earliest = std::lower_bound(first, left, left->timeMs, byTime);
            while (earliest->row == editRow) {
                ++earliest;
            }
            considerBoundary(*earliest, edgeMs);
            break;
        }
    };

    considerNearestBoundaries(startMs);
    if (both) {
        considerNearestBoundaries(endMs);
    }

    const qint64 minorTickMs = tickInterval() / 5;
    const auto considerMinorTicks = [&](qint64 edgeMs) {
        const qint64 tickMs = qMax(qint64(0), edgeMs / minorTickMs * minorTickMs);
        considerFixedTarget(tickMs);
        considerFixedTarget(tickMs + minorTickMs);
    };
    considerMinorTicks(startMs);
    if (both) {
        considerMinorTicks(endMs);
    }

    return resultMs;
}

void TimelineWidget::updateDrag()
{
    if (mode == Idle) {
        return;
    }
    if (mode == Playhead) {
        const qint64 targetMs = targetAt(pointer.x());
        setPosition(targetMs);
        emit previewRequested(targetMs);
        if (mode == Playhead) {
            pendingSeek = targetMs;
            flushSeek();
        }
        return;
    }
    if (!hasCueRow(editRow)) {
        cancelDrag();
        return;
    }

    const int dragThreshold = QApplication::startDragDistance();
    if (!moved && (pointer - pressPoint).manhattanLength() < dragThreshold) {
        return;
    }

    moved = true;
    edgeTimer->start();
    if (qAbs(pointer.x() - pressPoint.x()) >= dragThreshold) {
        horizontalDrag = true;
    }

    const qint64 deltaMs = horizontalDrag ? (rawTimeAt(pointer.x()) - pressTime) : 0;
    previewStart = original.startMs;
    previewEnd = original.endMs;
    previewTrack = original.trackId;

    const bool hasMedia = !videoName.isEmpty();
    const qint64 lastSrtTimeMs = SubtitleTimePolicy::limit - 1;
    const qint64 lastEditTimeMs = hasMedia
        ? qMin(lastSrtTimeMs, qMax(duration, original.endMs))
        : lastSrtTimeMs;

    // 只有水平位移超過系統拖曳門檻時才調整時間與吸附；純垂直跨軌不會改變字幕既有時間或超界長度。
    if (mode == MoveCue) {
        if (horizontalDrag) {
            const qint64 cueDurationMs = original.endMs - original.startMs;
            if (cueDurationMs > lastEditTimeMs) {
                validEdit = false;
                viewport()->update();
                return;
            }
            const qint64 latestStartMs = lastEditTimeMs - cueDurationMs;
            previewStart = qBound(qint64(0), original.startMs + deltaMs, latestStartMs);
            const qint64 snapMs = snapDelta(previewStart, previewStart + cueDurationMs, true);
            previewStart = qBound(qint64(0), previewStart + snapMs, latestStartMs);
            previewEnd = previewStart + cueDurationMs;
        }
        if (tracks && !tracks->isEmpty()) {
            const int lane = qBound(0,
                                    (pointer.y() - firstCueY + verticalScrollBar()->value()) / lanePitch,
                                    int(tracks->size()) - 1);
            previewTrack = tracks->at(lane).id;
        }
    } else if (mode == TrimStart && horizontalDrag) {
        const qint64 latestStartMs = qMax(qint64(0), qMin(lastEditTimeMs, original.endMs - 1));
        previewStart = qBound(qint64(0), original.startMs + deltaMs, latestStartMs);
        previewStart = qBound(qint64(0),
                              previewStart + snapDelta(previewStart, previewStart, false),
                              latestStartMs);
    } else if (mode == TrimEnd && horizontalDrag) {
        const qint64 earliestEndMs = original.startMs + 1;
        const qint64 latestEndMs = qMax(earliestEndMs, lastEditTimeMs);
        previewEnd = qBound(earliestEndMs, original.endMs + deltaMs, latestEndMs);
        previewEnd = qBound(earliestEndMs,
                            previewEnd + snapDelta(previewEnd, previewEnd, false),
                            latestEndMs);
    }

    validEdit = SubtitleTimePolicy::editAllowed(previewStart,
                                                previewEnd,
                                                original.startMs,
                                                original.endMs,
                                                hasMedia ? duration : -1);

    const int destinationTrack = tracks ? subtitleTrackIndex(*tracks, previewTrack) : -1;
    if (destinationTrack >= 0 && (*tracks)[destinationTrack].locked) {
        validEdit = false;
        previewStart = original.startMs;
        previewEnd = original.endMs;
        previewTrack = original.trackId;
    }

    emit cuePreviewRequested(original.id, previewStart, previewEnd, previewTrack);
    viewport()->update();
}

void TimelineWidget::mouseMoveEvent(QMouseEvent *event)
{
    pointer = event->pos();
    if (mode != Idle) {
        updateDrag();
        return;
    }

    viewport()->setCursor(Qt::ArrowCursor);
    if (pointer.x() < labelWidth) {
        return;
    }
    if (pointer.y() < rulerHeight) {
        viewport()->setCursor(Qt::PointingHandCursor);
        return;
    }

    const int row = hitCue(pointer);
    if (row >= 0) {
        const Mode hoverMode = cueMode(row, pointer, event->modifiers().testFlag(Qt::AltModifier));
        viewport()->setCursor(hoverMode == MoveCue ? Qt::SizeAllCursor : Qt::SizeHorCursor);
        return;
    }

    const qint64 playheadX = position / scale - horizontalScrollBar()->value() + labelWidth;
    if (seeking && qAbs(pointer.x() - playheadX) <= 7) {
        viewport()->setCursor(Qt::PointingHandCursor);
    }
}

void TimelineWidget::mouseReleaseEvent(QMouseEvent *event)
{
    if (mode == Idle || event->button() != Qt::LeftButton) {
        return;
    }

    pointer = event->pos();
    if (mode != Playhead) {
        updateDrag();
    }

    const Mode finishedMode = mode;
    mode = Idle;
    edgeTimer->stop();

    if (finishedMode == Playhead) {
        const qint64 target = targetAt(pointer.x());
        const bool needsFinalSeek = seeking && (target != lastSeek);
        resetSeek();
        if (needsFinalSeek) {
            emit seekRequested(target);
        }
    } else if (moved && validEdit) {
        emit cueEditRequested(original.id, previewStart, previewEnd, previewTrack);
    } else if (!moved && seeking) {
        emit seekRequested(targetAt(pointer.x()));
    }

    editRow = -1;
    moved = false;
    emit editCancelled();
    viewport()->update();
}

void TimelineWidget::flushSeek()
{
    // 播放線拖曳定位以 50 ms 節流，並於滑鼠暫停按住時由單次計時器補送最後目標位置。
    if (mode != Playhead || !seeking || pendingSeek < 0 || pendingSeek == lastSeek) {
        seekTimer->stop();
        pendingSeek = -1;
        return;
    }

    const qint64 remainingMs = throttle.isValid() ? (50 - throttle.elapsed()) : 0;
    if (remainingMs > 0) {
        if (!seekTimer->isActive()) {
            seekTimer->start(int(remainingMs));
        }
        return;
    }

    seekTimer->stop();
    lastSeek = pendingSeek;
    pendingSeek = -1;
    throttle.start();
    emit seekRequested(lastSeek);
}

void TimelineWidget::resetSeek()
{
    seekTimer->stop();
    pendingSeek = -1;
    lastSeek = -1;
    throttle.invalidate();
}

void TimelineWidget::cancelDrag()
{
    resetSeek();
    if (mode == Idle) {
        return;
    }
    mode = Idle;
    editRow = -1;
    moved = false;
    edgeTimer->stop();
    emit editCancelled();
    viewport()->update();
}

void TimelineWidget::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape && mode != Idle) {
        cancelDrag();
        event->accept();
    } else {
        QAbstractScrollArea::keyPressEvent(event);
    }
}

void TimelineWidget::edgeScroll()
{
    if (mode == Idle || (mode != Playhead && !moved)) {
        return;
    }

    const int oldX = horizontalScrollBar()->value();
    const int oldY = verticalScrollBar()->value();

    internalScroll = true;
    const int dx = (pointer.x() < labelWidth + 20)
        ? -16
        : ((pointer.x() > viewport()->width() - 20) ? 16 : 0);
    if (mode == Playhead || horizontalDrag) {
        horizontalScrollBar()->setValue(oldX + dx);
    }
    if (mode != Playhead) {
        const int dy = (pointer.y() < 40)
            ? -10
            : ((pointer.y() > viewport()->height() - 20) ? 10 : 0);
        verticalScrollBar()->setValue(oldY + dy);
    }
    internalScroll = false;

    if (oldX != horizontalScrollBar()->value() || oldY != verticalScrollBar()->value()) {
        updateDrag();
    }
}

// ============================================================================
// 命中判定、右鍵選單與滾輪錨點縮放
// ============================================================================

int TimelineWidget::hitCue(QPoint point) const
{
    if (!items || point.x() < labelWidth || point.y() < rulerHeight) {
        return -1;
    }

    const qint64 laneY = qint64(point.y()) + verticalScrollBar()->value() - firstCueY;
    if (laneY < 0
        || laneY / lanePitch >= cuesByLane.size()
        || laneY % lanePitch >= cueHeight) {
        return -1;
    }

    const QVector<LaneCue> &lane = cuesByLane.at(laneY / lanePitch);
    const qint64 timePixel = qint64(point.x()) - labelWidth + horizontalScrollBar()->value();

    const auto last = std::upper_bound(
        lane.cbegin(), lane.cend(), timePixel,
        [this](qint64 pixel, const LaneCue &entry) {
            return pixel < entry.startMs / scale;
        });

    // 極短字幕至少繪製為 2 像素寬，向左放寬 1 像素納入候選，再以實際 cueRect().contains() 精確確認。
    const auto first = std::lower_bound(
        lane.cbegin(), last, timePixel - (minimumCueWidth - 1),
        [this](const LaneCue &entry, qint64 pixel) {
            return entry.furthestEndMs / scale < pixel;
        });

    int bestRow = -1;
    for (auto candidate = first; candidate != last; ++candidate) {
        const int row = candidate->row;
        if (!cueRect(row).contains(point)) {
            continue;
        }
        if (bestRow < 0) {
            bestRow = row;
            continue;
        }

        const SubtitleItem &current = items->at(row);
        const SubtitleItem &previous = items->at(bestRow);
        const bool currentSelected = selected.contains(current.id);
        const bool previousSelected = selected.contains(previous.id);

        // 重疊命中優先級：已選取字幕優先 → 起點較晚者優先 → 模型列號較後者優先。
        if (std::tie(currentSelected, current.startMs, row)
            > std::tie(previousSelected, previous.startMs, bestRow)) {
            bestRow = row;
        }
    }
    return bestRow;
}

TimelineWidget::Mode TimelineWidget::cueMode(int row, QPoint point, bool forceMove) const
{
    const QRect rect = cueRect(row);
    if (forceMove || rect.width() < 6) {
        return MoveCue;
    }
    const int trimMargin = qMin(5, rect.width() / 4);
    if (point.x() - rect.left() < trimMargin) {
        return TrimStart;
    }
    if (rect.right() - point.x() < trimMargin) {
        return TrimEnd;
    }
    return MoveCue;
}

void TimelineWidget::focusOutEvent(QFocusEvent *event)
{
    cancelDrag();
    QAbstractScrollArea::focusOutEvent(event);
}

bool TimelineWidget::viewportEvent(QEvent *event)
{
    if (event->type() == QEvent::UngrabMouse) {
        cancelDrag();
    }
    return QAbstractScrollArea::viewportEvent(event);
}

void TimelineWidget::contextMenuEvent(QContextMenuEvent *event)
{
    cancelDrag();
    const QPoint pos = event->pos();
    const int laneY = pos.y() - firstCueY + verticalScrollBar()->value();

    // 明確排除刻度尺與第一軌上方的 2px 緩衝空隙（防止 C++ 負數整數除法向零截斷誤中第 0 軌）。
    if (pos.x() < labelWidth || pos.y() < rulerHeight || laneY < 0 || !tracks) {
        return;
    }
    const int lane = laneY / lanePitch;
    if (lane < 0 || lane >= tracks->size()) {
        return;
    }

    const int row = hitCue(pos);
    const quint64 cueId = (row < 0) ? 0 : (*items)[row].id;
    emit contextRequested(event->globalPos(),
                          cueId,
                          qMax(qint64(0), rawTimeAt(pos.x())),
                          (*tracks)[lane].id);
    event->accept();
}

void TimelineWidget::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) {
        return;
    }
    cancelDrag();
    const int row = hitCue(event->pos());
    if (row >= 0) {
        const quint64 id = (*items)[row].id;
        emit selectionRequested(id, false);
        emit editRequested(id);
        event->accept();
    }
}

void TimelineWidget::wheelEvent(QWheelEvent *event)
{
    const QPoint delta = event->angleDelta().isNull() ? event->pixelDelta() : event->angleDelta();
    if (event->modifiers().testFlag(Qt::ShiftModifier)) {
        const int step = (delta.y() != 0) ? delta.y() : delta.x();
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() - step);
    } else if (event->position().x() < labelWidth || event->modifiers().testFlag(Qt::AltModifier)) {
        verticalScrollBar()->setValue(verticalScrollBar()->value() - delta.y());
    } else {
        if (delta.y() == 0) {
            event->ignore();
            return;
        }
        // 以滑鼠游標所在的時間毫秒為固定錨點進行等比縮放，縮放後回填捲軸使游標下方的時間點不偏移。
        const int cursorX = qMax(labelWidth, int(event->position().x()));
        const qint64 anchorTimeMs = qMax(qint64(0), rawTimeAt(cursorX));

        int nextScale = int(std::round(
            qBound(1.0, double(scale) * std::pow(1.15, -delta.y() / 120.0), 1000.0)));
        if (nextScale == scale) {
            nextScale = qBound(1, nextScale + (delta.y() > 0 ? -1 : 1), 1000);
        }
        setZoom(nextScale);

        internalScroll = true;
        const qint64 alignedScroll = qBound(qint64(0),
                                            anchorTimeMs / scale - cursorX + labelWidth,
                                            qint64(horizontalScrollBar()->maximum()));
        horizontalScrollBar()->setValue(int(alignedScroll));
        internalScroll = false;
    }
    event->accept();
}

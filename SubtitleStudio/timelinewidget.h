#pragma once

#include "subtitlemodel.h"

#include <QAbstractScrollArea>
#include <QElapsedTimer>
#include <QPoint>
#include <QRect>
#include <QSet>

class QTimer;

// ============================================================================
// TimelineWidget：多軌字幕時間軸繪製、二分搜尋吸附／命中與節流播放線定位元件
// ============================================================================

// 時間軸僅唯讀借用主視窗的字幕與軌道模型；拖曳過程只維護暫時提案，放開滑鼠後才發送單次編輯請求。
class TimelineWidget : public QAbstractScrollArea {
    Q_OBJECT
    friend struct Week3Checks;
    friend struct TrackChecks;

public:
    explicit TimelineWidget(const QVector<SubtitleItem> *items, QWidget *parent = nullptr);

    static constexpr int labelWidth = 96;

    void setTracks(const QVector<SubtitleTrack> *value)
    {
        tracks = value;
        dataChanged();
    }

    void setSnapping(bool value)
    {
        snapping = value;
        if (mode != Idle) {
            updateDrag();
        }
    }

    void setAutoFollow(bool enabled)
    {
        if (follow == enabled) {
            return;
        }
        follow = enabled;
        emit autoFollowChanged(enabled);
    }

    void setMedia(bool enabled, const QString &name);
    // 字幕增刪、時間／軌道變更或載入專案後，模型擁有者須呼叫此函式以重建吸附與命中索引。
    void dataChanged();
    void setDuration(qint64 value);
    void setPosition(qint64 value);
    void setSelection(const QSet<quint64> &ids);
    void setZoom(int millisecondsPerPixel);

    bool isInteracting() const { return mode != Idle; }
    bool isScrubbing() const { return mode == Playhead; }
    int zoomValue() const { return int(scale); }
    bool snappingEnabled() const { return snapping; }
    bool autoFollowEnabled() const { return follow; }

signals:
    void zoomChanged(int millisecondsPerPixel);
    void selectionRequested(quint64 cueId, bool toggle);
    void editRequested(quint64 cueId);
    void contextRequested(const QPoint &global, quint64 cueId, qint64 time, quint64 trackId);
    void autoFollowChanged(bool enabled);
    void previewRequested(qint64 position);
    void seekRequested(qint64 position);
    void subtitleClicked(quint64 cueId);
    void cueEditRequested(quint64 cueId, qint64 start, qint64 end, quint64 trackId);
    void cuePreviewRequested(quint64 cueId, qint64 start, qint64 end, quint64 trackId);
    void editCancelled();

protected:
    void contextMenuEvent(QContextMenuEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;
    bool viewportEvent(QEvent *event) override;

private:
    enum Mode {
        Idle,
        Playhead,
        MoveCue,
        TrimStart,
        TrimEnd
    } mode = Idle;

    struct SnapBoundary {
        qint64 timeMs;
        int row;
        bool isEnd;
    };

    struct LaneCue {
        int row;
        qint64 startMs;
        qint64 furthestEndMs;
    };

    int hitCue(QPoint point) const;
    Mode cueMode(int row, QPoint point, bool forceMove) const;
    qint64 targetAt(int x) const;
    qint64 rawTimeAt(int x) const;
    qint64 tickInterval() const;
    qint64 snapDelta(qint64 start, qint64 end, bool both) const;

    void updateDrag();
    void edgeScroll();
    void cancelDrag();
    void flushSeek();
    void resetSeek();
    void rebuildCueIndex();
    void updateRanges();
    bool hasCueRow(int row) const;
    QRect cueRect(int row) const;
    QRect timeRect(qint64 start, qint64 end, int lane) const;

    bool follow = true;
    bool internalScroll = false;
    bool seeking = false;
    bool snapping = true;
    bool moved = false;
    bool validEdit = false;

    QString videoName;
    QElapsedTimer throttle;
    QTimer *edgeTimer = nullptr;
    QTimer *seekTimer = nullptr;
    qint64 pendingSeek = -1;
    qint64 lastSeek = -1;

    QPoint pressPoint;
    QPoint pointer;
    qint64 pressTime = 0;
    qint64 previewStart = 0;
    qint64 previewEnd = 0;
    quint64 previewTrack = 1;
    int editRow = -1;
    SubtitleItem original;
    bool horizontalDrag = false;

    // 字幕與軌道資料由主視窗擁有；索引只存整數列號與毫秒時間，不持有元素位址以免容器擴容失效。
    const QVector<SubtitleItem> *items = nullptr;
    const QVector<SubtitleTrack> *tracks = nullptr;

    QVector<SnapBoundary> snapBoundaries;
    QVector<QVector<LaneCue>> cuesByLane;
    QVector<int> lanes;
    QVector<int> visibleRows;
    bool visibleRowsDirty = true;

    QSet<quint64> selected;
    qint64 duration = 0;
    qint64 position = 0;
    qint64 scale = 50;
    int laneCount = 1;
};

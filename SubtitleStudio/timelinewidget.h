#pragma once
#include <QRect>
#include <QPoint>
#include <QAbstractScrollArea>
#include <QSet>
#include <QElapsedTimer>
#include "subtitlemodel.h"
class QTimer;

// 時間軸借用字幕模型，拖曳期間只保存提案，放開後由主視窗決定是否提交。
class TimelineWidget : public QAbstractScrollArea {
    Q_OBJECT
    friend struct Week3Checks;
    friend struct TrackChecks;
public:
    explicit TimelineWidget(const QVector<SubtitleItem> *items, QWidget *parent = nullptr);
    static constexpr int labelWidth = 96;
    void setTracks(const QVector<SubtitleTrack> *value) { tracks = value; dataChanged(); }
    void setSnapping(bool value) { snapping = value; if (mode != Idle) updateDrag(); }
    void setAutoFollow(bool enabled) { if (follow == enabled) return; follow = enabled; emit autoFollowChanged(enabled); }
    void setMedia(bool enabled, const QString &name);
    // 新增、刪除、時間或軌道變更後，模型擁有者須通知時間軸重建索引。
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
    void contextMenuEvent(QContextMenuEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override;
    void wheelEvent(QWheelEvent *) override;
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void focusOutEvent(QFocusEvent *event) override;
    bool viewportEvent(QEvent *event) override;
private:
    enum Mode { Idle, Playhead, MoveCue, TrimStart, TrimEnd } mode = Idle;
    bool follow = true, internalScroll = false, seeking = false, snapping = true, moved = false, validEdit = false;
    QString videoName;
    QElapsedTimer throttle;
    QTimer *edgeTimer;
    QTimer *seekTimer;
    qint64 pendingSeek = -1, lastSeek = -1;
    QPoint pressPoint, pointer;
    qint64 pressTime = 0, previewStart = 0, previewEnd = 0;
    quint64 previewTrack = 1;
    int editRow = -1;
    SubtitleItem original;
    bool horizontalDrag = false;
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
    // 由主視窗擁有，時間軸只保存列號與毫秒值，不保存元素指標。
    const QVector<SubtitleItem> *items;
    const QVector<SubtitleTrack> *tracks = nullptr;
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
    QVector<SnapBoundary> snapBoundaries;
    QVector<QVector<LaneCue>> cuesByLane;
    QVector<int> lanes, visibleRows;
    bool visibleRowsDirty = true;
    QSet<quint64> selected;
    qint64 duration = 0, position = 0, scale = 50;
    int laneCount = 1;
};

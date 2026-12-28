#include "mainwindow.h"
#include "projectfile.h"
#include "timelinewidget.h"
#include "videopreviewwidget.h"

#include <QAction>
#include <QApplication>
#include <QBoxLayout>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QDebug>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFileInfo>
#include <QFocusEvent>
#include <QFontMetricsF>
#include <QFrame>
#include <QKeyEvent>
#include <QLabel>
#include <QMediaPlayer>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPointer>
#include <QPushButton>
#include <QScrollBar>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTextLayout>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <QVideoSink>
#include <cstdio>
#include <cstdlib>

static void check(bool ok, const char *why)
{
    if (!ok) {
        qCritical() << why;
        std::exit(1);
    }
}

static bool waitFor(const std::function<bool()> &predicate)
{
    QElapsedTimer timer;
    timer.start();
    while (!predicate() && timer.elapsed() < 8000) {
        QApplication::processEvents();
        QThread::msleep(10);
    }
    return predicate();
}

struct TrackChecks {
    static void sendMouse(TimelineWidget *t, QEvent::Type type, QPoint p)
    {
        QMouseEvent e(type,
                      QPointF(p),
                      QPointF(p),
                      type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                      type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton,
                      Qt::NoModifier);
        QApplication::sendEvent(t->viewport(), &e);
    }

    static void dragTimeline(TimelineWidget *t, QPoint from, QPoint to, bool cancel = false)
    {
        sendMouse(t, QEvent::MouseButtonPress, from);
        sendMouse(t, QEvent::MouseMove, to);
        if (cancel) {
            QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
            QApplication::sendEvent(t, &esc);
        }
        sendMouse(t, QEvent::MouseButtonRelease, to);
    }

    // 驗證時間軸二分搜尋吸附邊界、等距優先順序、跨捲軸命中及上界空隙右鍵防呆
    static void timelineIndexes()
    {
        QVector<SubtitleItem> cues{
            {1, 1100, 1500, QStringLiteral("first"), 1, 1, {}, {}},
            {2, 1000, 1500, QStringLiteral("left"), 1, 2, {}, {}},
            {3, 1100, 1600, QStringLiteral("same start"), 1, 3, {}, {}}
        };
        QVector<SubtitleTrack> tracks;
        TimelineWidget timeline(&cues);
        timeline.setZoom(10);

        check(timeline.snapDelta(1050, 1050, false) == 50, "same distance uses earlier model row");
        timeline.editRow = 0;
        check(timeline.snapDelta(1050, 1050, false) == -50, "excluded row cannot win an equal-distance tie");
        check(timeline.snapDelta(1090, 1090, false) == 10, "another subtitle retains a shared start");
        check(timeline.snapDelta(1510, 1510, false) == -10, "another subtitle retains a shared end");

        timeline.setPosition(1000);
        check(timeline.snapDelta(1050, 1050, false) == -50, "playhead wins a tie with another subtitle");
        timeline.setPosition(0);

        cues = {{1, 1100, 1500, QStringLiteral("only"), 1, 1, {}, {}}};
        timeline.dataChanged();
        check(timeline.snapDelta(1090, 1090, false) == 0, "dragged cue cannot snap to itself");

        timeline.editRow = -1;
        check(timeline.snapDelta(1020, 1020, false) == 80, "eight-pixel boundary is inclusive");
        check(timeline.snapDelta(1019, 1019, false) == 0, "boundary outside tolerance does not snap");

        cues[0].startMs = 1050;
        timeline.dataChanged();
        check(timeline.snapDelta(1000, 1100, true) == 50, "same target and distance use the moving start first");

        TimelineWidget noModel(nullptr);
        noModel.dataChanged();
        check(noModel.cueRect(0).isNull() && noModel.hitCue(QPoint(140, 40)) == -1,
              "missing subtitle model has no cues");

        timeline.setTracks(&tracks);
        check(timeline.cueRect(-1).isNull() && timeline.cueRect(1).isNull(),
              "invalid cue rows have no rectangle");
        check(timeline.hitCue(timeline.cueRect(0).center()) == 0,
              "empty tracks preserve fallback lane before painting");

        // 回歸驗證：未知 previewTrack 繪製拖曳草稿時安全退回第 0 軌，不產生負座標越界
        timeline.moved = true;
        timeline.editRow = 0;
        timeline.previewStart = 1050;
        timeline.previewEnd = 1500;
        timeline.previewTrack = 999;
        timeline.viewport()->grab();
        timeline.moved = false;
        timeline.editRow = -1;

        for (quint64 id = 1; id <= 30; ++id) {
            SubtitleTrack track;
            track.id = id;
            tracks.append(track);
        }
        cues = {
            {1, 1000, 24000, QStringLiteral("long"), 10, 1, {}, {}},
            {2, 20000, 23000, QStringLiteral("same time older"), 10, 2, {}, {}},
            {3, 20000, 23000, QStringLiteral("same time newer"), 10, 3, {}, {}},
            {4, 21200, 21201, QStringLiteral("minimum width"), 10, 4, {}, {}},
            {5, 20000, 100000, QStringLiteral("other lane"), 11, 5, {}, {}}
        };
        timeline.setTracks(&tracks);

        // 回歸驗證：刻度尺（y < 30）與第一軌（y >= 32）之間的 2px 空隙（y = 30..31）右鍵不得因負數除法誤中第 0 軌
        int contextHits = 0;
        quint64 contextTrackId = 0;
        QObject::connect(&timeline, &TimelineWidget::contextRequested, &timeline,
                         [&](const QPoint &, quint64, qint64, quint64 trkId) {
                             ++contextHits;
                             contextTrackId = trkId;
                         });
        for (const int gapY : {30, 31}) {
            QContextMenuEvent gapMenu(QContextMenuEvent::Mouse,
                                      QPoint(TimelineWidget::labelWidth + 20, gapY),
                                      QPoint(TimelineWidget::labelWidth + 20, gapY));
            QApplication::sendEvent(timeline.viewport(), &gapMenu);
        }
        check(contextHits == 0, "2px gap above first lane does not trigger lane 0 context menu");
        {
            QContextMenuEvent validMenu(QContextMenuEvent::Mouse,
                                        QPoint(TimelineWidget::labelWidth + 20, 32),
                                        QPoint(TimelineWidget::labelWidth + 20, 32));
            QApplication::sendEvent(timeline.viewport(), &validMenu);
            check(contextHits == 1 && contextTrackId == 1, "first lane top pixel triggers track 1 context menu");
        }

        timeline.setZoom(20);
        timeline.horizontalScrollBar()->setValue(950);
        timeline.verticalScrollBar()->setValue(200);
        check(timeline.horizontalScrollBar()->value() == 950
                  && timeline.verticalScrollBar()->value() == 200,
              "both scroll offsets are active");

        const QPoint overlap = timeline.cueRect(1).topLeft() + QPoint(5, 8);
        check(timeline.hitCue(overlap) == 2, "same start and selection state prefer the later document row");

        timeline.setSelection({1});
        check(timeline.hitCue(overlap) == 0, "selected long subtitle still wins after zoom and scrolling");
        timeline.setSelection({});

        const QRect narrow = timeline.cueRect(3);
        check(narrow.width() == 2 && timeline.hitCue(QPoint(narrow.right(), narrow.center().y())) == 3,
              "hit search retains the second pixel of a short subtitle");
        check(timeline.hitCue(QPoint(overlap.x(), timeline.cueRect(2).bottom() + 1)) == -1,
              "gap between lanes cannot hit a subtitle");
        check(timeline.hitCue(timeline.cueRect(4).topLeft() + QPoint(5, 8)) == 4,
              "hit stays within the target lane");
    }

    // 驗證雙模式預覽（編輯預覽／純輸出預覽）對軌道重排、復原與拖曳暫時提案的顯示隔離
    static void previewPriority()
    {
        MainWindow window;
        window.tracks = {{1, QStringLiteral("Upper"), {}}, {2, QStringLiteral("Lower"), {}}};
        window.subtitles = {
            {1, 1000, 3000, QStringLiteral("moving"), 2, 0, {}, {}},
            {2, 1000, 3000, QStringLiteral("upper"), 1, 0, {}, {}}
        };
        window.refreshTracks();
        window.refreshTable();

        VideoPreviewWidget *preview = window.preview;
        preview->setEditingGuides(true);
        window.updatePreviews(2000);
        check(preview->captions().size() == 2
                  && preview->captions().first().text == QLatin1String("upper"),
              "preview uses track order");

        check(window.moveTrack(2, -1), "move lower track up");
        window.updatePreviews(2000);
        check(preview->captions().value(0).text == QLatin1String("moving"), "preview follows track reorder");

        window.history->undo();
        window.updatePreviews(2000);
        check(preview->captions().value(0).text == QLatin1String("upper"), "preview follows track reorder undo");

        window.history->redo();
        window.updatePreviews(2000);
        check(preview->captions().value(0).text == QLatin1String("moving"), "preview follows track reorder redo");
        window.history->undo();

        window.previewRow = 0;
        window.dragStart = 4000;
        window.dragEnd = 6000;
        window.dragTrack = 1;
        window.updatePreviews(4500);
        check(preview->captions().size() == 1
                  && preview->captions().first().text == QLatin1String("moving")
                  && preview->captions().first().color == subtitleTrackColor(1),
              "editing preview uses draft time and track");

        window.updatePreviews(2000);
        check(preview->captions().size() == 1
                  && preview->captions().first().text == QLatin1String("upper"),
              "editing preview removes the saved interval");

        preview->setEditingGuides(false);
        window.updatePreviews(4500);
        check(preview->captions().isEmpty(), "output preview excludes the draft interval");

        window.updatePreviews(2000);
        check(preview->captions().size() == 2
                  && preview->captions().first().text == QLatin1String("upper"),
              "output preview uses saved interval and lower track");

        StudioProject loaded;
        loaded.cues = {{1, 5100, 6200, QStringLiteral("loaded"), 1, 1, {}, {}}};
        loaded.nextCueId = 2;
        window.applyProject(loaded, QStringLiteral("index-load.ssp"));
        check(window.timeline->snapDelta(5070, 5070, false) == 30
                  && window.timeline->hitCue(window.timeline->cueRect(0).center()) == 0
                  && window.timeline->cueRect(1).isNull(),
              "loading a project replaces both indexes");
    }

    static void run()
    {
        timelineIndexes();
        previewPriority();

        // 1. 多軌時間區間查找優先順序驗證
        QVector<SubtitleTrack> layers{{2, QStringLiteral("upper")}, {1, QStringLiteral("lower")}};
        const QVector<SubtitleItem> cues{
            {1, 0, 5000, QStringLiteral("lower"), 1},
            {2, 1000, 2000, QStringLiteral("upper"), 2},
            {3, 1500, 1800, QStringLiteral("upper later"), 2}
        };
        SubtitleLookup index;
        index.rebuild(cues, layers);
        check(index.find(500) == 0 && index.find(1200) == 1 && index.find(1600) == 2,
              "track and same-track precedence");
        check(index.find(1800) == 1 && index.find(2000) == 0 && index.find(5000) == -1,
              "nested and lower layer restored at exclusive end");

        std::reverse(layers.begin(), layers.end());
        index.rebuild(cues, layers);
        check(index.find(1600) == 0, "reordered layer priority");

        // 2. 載入影片後之軌道互動、索引同步與拖曳清理驗證
        MainWindow w;
        w.show();
        QApplication::processEvents();
        w.addTrack();
        check(w.tracks.size() == 2 && w.tracks[0].id != w.tracks[1].id, "unique track identity");

        const quint64 secondTrack = w.tracks[1].id;
        check(w.moveTrack(secondTrack, -1) && w.tracks.first().id == secondTrack, "track reorder");
        check(w.moveTrack(secondTrack, 1), "restore track order");

        TimelineWidget *t = w.timeline;
        auto *table = w.findChild<QTableWidget *>(QStringLiteral("subtitleTable"));

        w.player->setSource(QUrl::fromLocalFile(QStringLiteral(TEST_DATA_DIR "/week2_fixture.mp4")));
        check(waitFor([&]() { return w.videoReady() && w.player->isSeekable(); }), "video loaded");
        w.player->pause();
        check(waitFor([&]() { return !w.preview->videoRect().isEmpty(); }), "first frame converted");

        // 回歸驗證：清單跨軌右鍵點擊未鎖定軌道列時，即使先前選取在鎖定軌道，右鍵選單仍對應被點擊列所屬軌道並允許新增
        {
            SubtitleTrack lockFirst = w.tracks[0];
            lockFirst.locked = true;
            w.changeTrack(QStringLiteral("lock S1"), lockFirst);
            w.subtitles = {
                {1, 500, 1500, QStringLiteral("locked cue"), 1, 101},
                {2, 2000, 3500, QStringLiteral("unlocked cue"), secondTrack, 102}
            };
            w.refreshTable();
            table->selectRow(0);
            QApplication::processEvents();

            bool addEnabledInMenu = false;
            QTimer::singleShot(15, &w, [&]() {
                if (auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget())) {
                    if (!menu->actions().isEmpty()) {
                        addEnabledInMenu = menu->actions().first()->isEnabled();
                    }
                    menu->close();
                }
            });
            const QRect row1Rect = table->visualItemRect(table->item(1, 3));
            emit table->customContextMenuRequested(row1Rect.center());
            check(addEnabledInMenu, "table right-click on unlocked track row uses clicked row track");

            lockFirst.locked = false;
            w.changeTrack(QStringLiteral("unlock S1"), lockFirst);
            w.history->clear();
        }

        const auto seed = [&]() {
            w.seek(0);
            w.subtitles = {
                {1, 1000, 3000, QStringLiteral("move"), 1},
                {2, 5000, 6000, QStringLiteral("anchor"), secondTrack}
            };
            w.refreshTable();
            w.modified = false;
            t->setZoom(10);
            t->setSnapping(false);
            t->horizontalScrollBar()->setValue(0);
            t->verticalScrollBar()->setValue(0);
            t->setPosition(0);
        };

        {
            seed();
            t->setSnapping(true);
            table->clearSelection();
            t->setSelection({});
            const auto snapAt = [t](qint64 positionMs) {
                return t->snapDelta(positionMs, positionMs, false);
            };
            check(snapAt(2450) == -50, "baseline uses ruler before a cue is inserted");
            check(w.insertCue({3, 2470, 2800, QStringLiteral("indexed"), 1, 0, {}, {}}),
                  "insert subtitle for timing index");
            const quint64 id = w.subtitles.last().id;
            check(snapAt(2450) == 20 && t->hitCue(t->cueRect(2).center()) == 2,
                  "insert updates both indexes");

            check(w.commitCueEdit(2, 2610, 2900, 1), "move and trim indexed cue");
            check(snapAt(2590) == 20 && snapAt(2450) == -50, "timing edit replaces old boundaries");

            w.history->undo();
            check(snapAt(2450) == 20, "timing undo restores old boundary");
            w.history->redo();
            check(snapAt(2590) == 20, "timing redo restores new boundary");

            table->selectRow(w.tableRowForCueId(id));
            w.removeSubtitle();
            check(w.cueRow(id) == -1 && snapAt(2590) == 0 && t->cueRect(2).isNull(),
                  "deletion removes both index entries");

            w.history->undo();
            check(snapAt(2590) == 20 && t->hitCue(t->cueRect(2).center()) == 2,
                  "deletion undo restores both indexes");
            w.history->redo();
            check(w.cueRow(id) == -1 && snapAt(2590) == 0, "deletion redo invalidates restored boundary");
            w.history->clear();
        }

        // 播放線節流定位於放開、失焦與換片時的一致清理驗證
        {
            TimelineWidget scrub(&cues);
            scrub.resize(480, 150);
            scrub.setMedia(true, QStringLiteral("first"));
            scrub.setDuration(10000);
            scrub.setZoom(10);

            QVector<qint64> seeks;
            QObject::connect(&scrub, &TimelineWidget::seekRequested, &scrub,
                             [&](qint64 time) { seeks.append(time); });

            const QPoint origin(TimelineWidget::labelWidth + 40, 5);
            for (const int cleanup : {0, 1, 2}) {
                seeks.clear();
                sendMouse(&scrub, QEvent::MouseButtonPress, origin);
                sendMouse(&scrub, QEvent::MouseMove, origin + QPoint(10, 0));
                scrub.throttle.restart();
                sendMouse(&scrub, QEvent::MouseMove, origin + QPoint(20, 0));
                check(seeks == QVector<qint64>{500} && scrub.seekTimer->isActive(), "last move is queued");

                if (cleanup == 0) {
                    check(waitFor([&]() { return seeks.size() == 2; }), "timer delivers stationary scrub");
                    sendMouse(&scrub, QEvent::MouseButtonRelease, origin + QPoint(20, 0));
                    check(seeks == QVector<qint64>{500, 600}, "release at last target does not duplicate seek");
                } else if (cleanup == 1) {
                    QFocusEvent focusOut(QEvent::FocusOut);
                    QApplication::sendEvent(&scrub, &focusOut);
                } else {
                    scrub.setMedia(true, QStringLiteral("second"));
                }
                check(!scrub.isInteracting() && !scrub.seekTimer->isActive() && scrub.pendingSeek < 0,
                      "scrub cleanup clears pending seek and timer");
            }
        }

        // 3. 水平移動、跨軌移動、左右裁邊、Esc 取消、吸附與邊緣自動捲動驗證
        seed();
        w.seek(1500);
        w.move(w.pos() + QPoint(20, 10));
        QApplication::processEvents();

        seed();
        QRect r = t->cueRect(0);
        dragTimeline(t, r.center(), r.center() + QPoint(50, 0));
        check(w.subtitles[0].startMs == 1500 && w.subtitles[0].endMs == 3500 && w.modified,
              "horizontal drag preserves length and commits");
        check(table->item(0, 1)->text() == SubtitleItem::formatTime(1500), "drag updates table");

        w.modified = false;
        r = t->cueRect(0);
        dragTimeline(t, r.center(), r.center() + QPoint(0, 34));
        check(w.subtitles[0].trackId == secondTrack && w.modified, "vertical drag changes explicit track");
        check(table->item(0, 4)->text() == w.tracks[1].name, "track column synchronized");

        seed();
        r = t->cueRect(0);
        dragTimeline(t, QPoint(r.left() + 1, r.center().y()), QPoint(r.left() + 31, r.center().y()));
        check(w.subtitles[0].startMs == 1300 && w.subtitles[0].endMs == 3000, "left trim");

        seed();
        r = t->cueRect(0);
        dragTimeline(t, QPoint(r.right() - 1, r.center().y()), QPoint(r.right() + 39, r.center().y()));
        check(w.subtitles[0].startMs == 1000 && w.subtitles[0].endMs == 3400, "right trim");

        seed();
        r = t->cueRect(0);
        dragTimeline(t, r.center(), r.center() + QPoint(100, 34), true);
        check(w.subtitles[0].startMs == 1000 && w.subtitles[0].trackId == 1 && !w.modified,
              "Escape cancels all tentative data");

        dragTimeline(t, r.center(), r.center());
        check(!w.modified, "click does not dirty");
        check(!w.commitCueEdit(0, -1, 3000, 1)
                  && !w.commitCueEdit(0, 3000, 3000, 1)
                  && !w.commitCueEdit(0, 1000, 9000, 1)
                  && !w.modified,
              "invalid edits atomic and clean");

        seed();
        r = t->cueRect(0);
        dragTimeline(t, r.center(), r.center() - QPoint(500, 0));
        check(w.subtitles[0].startMs == 0 && w.subtitles[0].endMs == 2000, "negative drag clamps");

        seed();
        r = t->cueRect(0);
        dragTimeline(t, r.center(), r.center() + QPoint(900, 0));
        check(w.subtitles[0].endMs == 8000 && w.subtitles[0].startMs == 6000, "drag clamps media end");

        seed();
        t->setSnapping(true);
        r = t->cueRect(0);
        dragTimeline(t, r.center(), r.center() + QPoint(195, 0));
        check(w.subtitles[0].endMs == 5000, "cue boundary snaps within pixel tolerance");

        seed();
        r = t->cueRect(0);
        dragTimeline(t, r.center(), r.center() + QPoint(195, 0));
        check(w.subtitles[0].endMs == 4950, "snapping off preserves exact movement");

        seed();
        t->setZoom(50);
        t->setPosition(0);
        t->setSnapping(true);
        r = t->cueRect(0);
        dragTimeline(t, r.center(), r.center() + QPoint(38, 0));
        check(w.subtitles[0].endMs == 5000, "snap pixel tolerance scales with zoom");

        seed();
        t->setSnapping(true);
        t->editRow = 0;
        t->position = 4500;
        check(t->snapDelta(4490, 4490, false) == 10, "playhead snap candidate");
        check(t->snapDelta(30, 30, false) == -30, "media start snap candidate");
        check(t->snapDelta(7970, 7970, false) == 30, "media end snap candidate");
        check(t->snapDelta(3970, 3970, false) == 30, "ruler snap candidate");
        t->setSnapping(false);
        check(t->snapDelta(4490, 4490, false) == 0, "disabled snap bypasses every candidate");
        t->editRow = -1;

        seed();
        t->setAutoFollow(true);
        r = t->cueRect(0);
        sendMouse(t, QEvent::MouseButtonPress, r.center());
        sendMouse(t, QEvent::MouseMove, QPoint(t->viewport()->width() - 2, r.center().y()));
        t->setDuration(200000);
        t->edgeScroll();
        check(t->horizontalScrollBar()->value() > 0 && t->follow,
              "edge auto scroll preserves Auto Follow");
        t->cancelDrag();

        seed();
        for (int i = 3; i < 15; ++i) {
            w.tracks.append({quint64(i), QStringLiteral("S%1").arg(i)});
        }
        w.refreshTracks();
        w.refreshTable();
        t->setAutoFollow(true);
        r = t->cueRect(0);
        sendMouse(t, QEvent::MouseButtonPress, r.center());
        sendMouse(t, QEvent::MouseMove, QPoint(r.center().x(), t->viewport()->height() - 1));
        t->edgeScroll();
        check(t->verticalScrollBar()->value() > 0 && t->follow, "vertical edge scroll retains follow");
        t->cancelDrag();
        w.tracks.resize(2);
        w.refreshTracks();

        seed();
        t->setDuration(200000);
        t->setPosition(0);
        const QImage labelsImage =
            t->viewport()->grab(QRect(0, 0, TimelineWidget::labelWidth, t->viewport()->height())).toImage();
        t->horizontalScrollBar()->setValue(50);
        check(t->viewport()->grab(QRect(0, 0, TimelineWidget::labelWidth, t->viewport()->height())).toImage()
                  == labelsImage,
              "track labels remain fixed under horizontal scroll");

        t->setZoom(20);
        t->horizontalScrollBar()->setValue(25);
        r = t->cueRect(0);
        check(qAbs(t->rawTimeAt(r.left()) - w.subtitles[0].startMs) < 20,
              "zoom and scroll preserve cue time coordinates");

        seed();
        w.subtitles[0].endMs = 9000;
        w.refreshTable();
        check(w.subtitles[0].endMs == 9000, "existing outside-media data preserved");
        w.modified = false;
        w.addSubtitle();
        check(w.subtitles.last().endMs <= 8000, "new cue constrained to media");

        w.subtitles = {{1, 9000, 10000, QStringLiteral("outside"), 1}};
        w.refreshTable();
        w.seek(w.player->duration());
        w.modified = false;
        w.addSubtitle();
        check(w.subtitles.size() == 1 && !w.modified, "no room add leaves document clean");

        // 4. 驗證長按未移動不捲動、垂直微晃不觸發裁邊或吸附
        seed();
        t->setDuration(200000);
        w.subtitles[0].startMs = (t->viewport()->width() - TimelineWidget::labelWidth - 10) * 10LL;
        w.subtitles[0].endMs = w.subtitles[0].startMs + 2000;
        w.refreshTable();
        r = t->cueRect(0);

        const int stationaryScroll = t->horizontalScrollBar()->value();
        sendMouse(t, QEvent::MouseButtonPress, QPoint(r.left() + 1, r.center().y()));
        QElapsedTimer hold;
        hold.start();
        while (hold.elapsed() < 120) {
            QApplication::processEvents();
            QThread::msleep(5);
        }
        check(!t->edgeTimer->isActive()
                  && !t->moved
                  && t->horizontalScrollBar()->value() == stationaryScroll,
              "long press near viewport edge does not scroll");
        t->cancelDrag();

        for (const int jitter : {0, 2, -2}) {
            for (const bool leftEdge : {true, false}) {
                seed();
                t->setSnapping(true);
                w.subtitles[0].startMs = 1030;
                w.subtitles[0].endMs = 3030;
                w.refreshTable();
                r = t->cueRect(0);
                const QPoint edge(leftEdge ? (r.left() + 1) : (r.right() - 1), r.center().y());
                sendMouse(t, QEvent::MouseButtonPress, edge);
                check(!t->edgeTimer->isActive(), "cue press does not start edge timer");
                t->edgeScroll();
                check(!t->moved, "stationary tick cannot initiate drag");
                sendMouse(t, QEvent::MouseMove, edge + QPoint(jitter, 34));
                sendMouse(t, QEvent::MouseButtonRelease, edge + QPoint(jitter, 34));
                check(w.subtitles[0].startMs == 1030 && w.subtitles[0].endMs == 3030,
                      "vertical trim preserves exact endpoints");
            }
        }

        seed();
        table->selectRow(0);
        w.trackSelector->setCurrentIndex(1);
        w.moveTrack(secondTrack, -1);
        check(w.trackSelector->currentData().toULongLong() == secondTrack,
              "refresh preserves explicit editing track");
        w.moveTrack(secondTrack, 1);

        for (const int jitter : {0, 2, -2}) {
            seed();
            t->setSnapping(true);
            w.subtitles[0].startMs = 1030;
            w.subtitles[0].endMs = 3030;
            w.refreshTable();
            r = t->cueRect(0);
            dragTimeline(t, r.center(), r.center() + QPoint(jitter, 34));
            check(w.subtitles[0].startMs == 1030
                      && w.subtitles[0].endMs == 3030
                      && w.subtitles[0].trackId == secondTrack,
                  "vertical snapping and jitter preserve exact times");
        }

        seed();
        t->setSnapping(true);
        r = t->cueRect(0);
        dragTimeline(t, r.center(), r.center() + QPoint(195, 34));
        check(w.subtitles[0].endMs == 5000 && w.subtitles[0].trackId == secondTrack, "diagonal snapping");

        seed();
        w.subtitles[0].endMs = 9000;
        w.refreshTable();
        r = t->cueRect(0);
        dragTimeline(t, r.center(), r.center() + QPoint(0, 34));
        check(w.subtitles[0].startMs == 1000
                  && w.subtitles[0].endMs == 9000
                  && w.subtitles[0].trackId == secondTrack,
              "out of media vertical move retains duration");

        for (const int zoom : {10, 50, 100}) {
            seed();
            w.subtitles[0].endMs = 1200;
            w.refreshTable();
            t->setZoom(zoom);
            r = t->cueRect(0);
            t->setPosition(1000);
            check(t->cueMode(0, r.center(), false) == TimelineWidget::MoveCue,
                  "short cue retains central move area");
            dragTimeline(t, r.center(), r.center() + QPoint(20, 0));
            check(w.subtitles[0].startMs == 1000 + 20 * zoom
                      && w.subtitles[0].endMs == 1200 + 20 * zoom,
                  "short cue overlapping playhead moves");
            check(t->cueMode(0, t->cueRect(0).topLeft(), true) == TimelineWidget::MoveCue,
                  "Alt forces move");
            if (r.width() >= 6) {
                check(t->cueMode(0, t->cueRect(0).topLeft(), false) == TimelineWidget::TrimStart,
                      "adaptive short cue trim");
            }
        }

        for (int cleanup = 0; cleanup < 3; ++cleanup) {
            seed();
            r = t->cueRect(0);
            sendMouse(t, QEvent::MouseButtonPress, r.center());
            sendMouse(t, QEvent::MouseMove, r.center() + QPoint(20, 0));
            if (cleanup == 0) {
                QFocusEvent e(QEvent::FocusOut);
                QApplication::sendEvent(t, &e);
            } else if (cleanup == 1) {
                t->setMedia(false, QString());
            } else {
                t->setZoom(20);
            }
            check(!t->isInteracting()
                      && !t->edgeTimer->isActive()
                      && !w.modified
                      && w.subtitles[0].startMs == 1000,
                  "focus media zoom cancel proposal and timer");
            t->setMedia(true, QStringLiteral("fixture"));
        }

        seed();
        w.subtitles[1] = w.subtitles[0];
        w.refreshTable();
        table->selectRow(0);
        table->setCurrentCell(0, 3);
        r = t->cueRect(0);
        check(t->hitCue(r.center()) == 0, "selected overlapping cue receives edit");

        for (const qint64 pos : {0LL, 4000LL, 7900LL}) {
            seed();
            w.seek(pos);
            w.findChild<QComboBox *>(QStringLiteral("trackSelector"))->setCurrentIndex(1);
            w.modified = false;
            w.addSubtitle();
            check(w.subtitles.size() == 3
                      && w.subtitles.last().startMs == pos
                      && w.subtitles.last().endMs == qMin(pos + 2000, 8000LL)
                      && w.subtitles.last().trackId == secondTrack
                      && w.modified,
                  "add at playhead on chosen track");
            check(w.subtitles[0].startMs == 1000 && w.subtitles[1].endMs == 6000,
                  "add retains existing cues");
        }

        seed();
        table->selectRow(0);
        w.addTrack();
        check(w.findChild<QComboBox *>(QStringLiteral("trackSelector"))->currentData().toULongLong() == 1,
              "adding track preserves current editing track");
        w.tracks.resize(2);
        w.refreshTracks();

        // 5. 驗證多軌預覽疊加、全螢幕切換元件順序保持與溢出提示
        seed();
        w.subtitles[1].startMs = 1500;
        w.subtitles[1].endMs = 2500;
        w.refreshTable();
        table->item(0, 3)->setText(QStringLiteral("top edited"));
        w.syncPosition(2000);
        check(w.preview->captions().value(0).text == QLatin1String("top edited"),
              "cell edit preserves track priority in rebuilt lookup");

        check(w.moveTrack(secondTrack, -1), "raise lower track");
        w.syncPosition(2000);
        check(w.preview->captions().value(0).text == QLatin1String("anchor"),
              "window preview follows track reorder");
        check(w.moveTrack(secondTrack, 1), "restore priority");

        w.subtitles = {
            {1, 1000, 3000, QStringLiteral("bottom"), secondTrack},
            {2, 1000, 3000, QStringLiteral("Top subtitle 中文 日本語 with several words\nSecond line"), 1}
        };
        w.refreshTable();

        VideoPreviewWidget *video = w.preview;
        QVideoSink *sink = video->videoSink();
        auto *overflow = w.findChild<QLabel *>(QStringLiteral("previewOverflow"));

        const auto checkPreview = [&]() {
            w.syncPosition(2000);
            const QRectF fit = video->videoRect();
            const SubtitleLayout &layout = video->captionLayout();
            const QRectF reference(QPointF(), layout.reference);
            check(!fit.isEmpty() && QRectF(video->rect()).contains(fit) && layout.boxes.size() == 2,
                  "both captions fit in the local video rectangle");

            const SubtitleLayout::Box &upper = layout.boxes[0];
            const SubtitleLayout::Box &lower = layout.boxes[1];
            check(upper.caption.text == w.subtitles[1].text
                      && lower.caption.text == w.subtitles[0].text
                      && upper.caption.color == subtitleTrackColor(1)
                      && lower.caption.color == subtitleTrackColor(secondTrack),
                  "track priority and individual outline colors");
            check(reference.contains(upper.rect)
                      && reference.contains(lower.rect)
                      && upper.rect.bottom() < lower.rect.top(),
                  "Fit bounds and caption order");

            const QFont lowerFont = lower.paragraphs.first()->font();
            const QFontMetricsF metrics(lowerFont);
            const qreal horizontalPadding = qMax(video->subtitleStyle().horizontalPadding,
                                                 lowerFont.pixelSize() / 3.0);
            check(lower.rect.width() < upper.rect.width()
                      && upper.rect.width() <= reference.width() * 0.9
                      && lower.rect.width()
                             <= metrics.horizontalAdvance(lower.caption.text)
                                    + 2 * (horizontalPadding
                                           + video->subtitleStyle().outlineWidth)
                                    + 1,
                  "individual text widths and Fit 90 percent cap");
            check(qAbs(lower.rect.center().x() - reference.center().x()) <= 1
                      && qAbs(upper.rect.center().x() - reference.center().x()) <= 1,
                  "captions centered independently");
            check(upper.rect.height() > metrics.height()
                      && lower.paragraphs.first()->font().pixelSize() == video->subtitleStyle().size,
                  "multiline text and minimum logical font size retained");
        };

        w.resize(1120, 820);
        QApplication::processEvents();
        checkPreview();

        auto *previewPanelLayout = w.findChild<QVBoxLayout *>(QStringLiteral("previewPanelLayout"));
        const int overflowIdxBefore = previewPanelLayout->indexOf(w.previewOverflow);
        const int alertIdxBefore = previewPanelLayout->indexOf(w.mediaAlertBar);

        w.toggleFullscreen();
        QApplication::processEvents();
        checkPreview();
        check(w.fullscreenWindow
                  && video->window() == w.fullscreenWindow
                  && !video->isWindow()
                  && video->videoSink() == sink,
              "fullscreen reuses the child preview and sink");

        w.toggleFullscreen();
        QApplication::processEvents();
        check(previewPanelLayout->indexOf(w.previewOverflow) == overflowIdxBefore
                  && previewPanelLayout->indexOf(w.mediaAlertBar) == alertIdxBefore,
              "exiting fullscreen restores exact previewOverflow and mediaAlertBar order");

        w.resize(900, 680);
        QApplication::processEvents();
        checkPreview();

        const QRectF localFit = video->videoRect();
        w.move(QPoint(-900, 120));
        QApplication::processEvents();
        check(video->videoRect() == localFit, "desktop position does not affect logical Fit geometry");

        w.subtitles[0].text = QStringLiteral("Line\n").repeated(500) + QStringLiteral("Last");
        w.refreshTable();
        w.syncPosition(2000);
        check(video->captionLayout().boxes.size() == 1
                  && video->captionLayout().boxes[0].caption.color == subtitleTrackColor(1)
                  && !overflow->isHidden(),
              "oversized lower track is omitted with an overflow notice");

        w.subtitles[0].text = QStringLiteral("short");
        w.subtitles[1].text = QStringLiteral("Line\n").repeated(500) + QStringLiteral("Last");
        w.refreshTable();
        w.syncPosition(2000);
        check(video->captionLayout().boxes.size() == 1
                  && video->captionLayout().boxes[0].caption.text == QLatin1String("short")
                  && !overflow->isHidden(),
              "oversized upper track does not block short lower caption");

        w.subtitles[1].text = QString::fromUtf8("長字幕 English 日本語 ").repeated(10);
        w.refreshTable();
        checkPreview();

        w.subtitles = {
            {1, 1000, 2000, QStringLiteral("first"), 1},
            {2, 2000, 3000, QStringLiteral("later"), 1}
        };
        w.refreshTable();
        w.syncPosition(1500);
        check(video->captions().value(0).text == QLatin1String("first"), "first cue is selected");
        w.syncPosition(2500);
        check(video->captions().value(0).text == QLatin1String("later"), "later cue replaces the first");

        w.subtitles.clear();
        w.refreshTable();
        check(video->captions().isEmpty() && video->captionLayout().boxes.isEmpty(),
              "removing cues clears paint state");

        // 6. 驗證軌道刪除確認對話框、SRT 匯出不污染 Clean State 與超長時間軸／萬筆重疊拖曳效能
        seed();
        table->item(0, 4)->setData(Qt::UserRole, QVariant::fromValue(secondTrack));
        check(w.subtitles[0].trackId == secondTrack && t->lanes[0] == 1,
              "table track edit updates timeline");

        w.subtitles = cues;
        w.refreshTable();
        QTimer::singleShot(10, &w, []() {
            auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            check(box != nullptr, "delete confirmation");
            box->button(QMessageBox::Cancel)->click();
        });
        w.findChild<QComboBox *>(QStringLiteral("trackSelector"))->setCurrentIndex(1);
        w.findChild<QPushButton *>(QStringLiteral("deleteTrackButton"))->click();
        check(w.tracks.size() == 2, "delete cancellation preserves tracks");

        QTimer::singleShot(10, &w, []() {
            auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            check(box != nullptr, "delete confirmation");
            box->button(QMessageBox::Yes)->click();
        });
        w.findChild<QPushButton *>(QStringLiteral("deleteTrackButton"))->click();
        check(w.tracks.size() == 1 && w.subtitles.size() == 3, "track deletion retains cues");
        for (const SubtitleItem &cue : w.subtitles) {
            check(cue.trackId == 1, "deleted track cues reassigned");
        }
        check(!w.deleteTrack(1), "last track retained");

        w.addTrack();
        QTemporaryDir exportedDir;
        QString exportError;
        w.currentPath = exportedDir.filePath(QStringLiteral("project.ssp"));
        w.modified = true;
        const QString projectPath = w.currentPath;
        const int historyIndex = w.history->index();

        QTimer::singleShot(10, &w, []() {
            auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            check(box != nullptr, "SRT metadata warning");
            box->button(QMessageBox::Cancel)->click();
        });
        w.exportFile();
        check(w.modified && w.currentPath == projectPath && w.history->index() == historyIndex,
              "cancel export warning preserves document");

        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const QString uiExport = exportedDir.filePath(QStringLiteral("ui-export.srt"));
        QTimer::singleShot(10, &w, [&w, uiExport]() {
            auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            check(box != nullptr, "SRT metadata confirmation");
            box->button(QMessageBox::Save)->click();
            QTimer::singleShot(20, &w, [uiExport]() {
                auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
                check(dialog != nullptr, "SRT save dialog");
                dialog->selectFile(uiExport);
                QMetaObject::invokeMethod(dialog, "accept");
            });
        });
        w.exportFile();
        check(QFileInfo::exists(uiExport) && w.modified && w.currentPath == projectPath,
              "confirmed UI SRT export preserves project dirty state");
        check(w.exportSrtTo(exportedDir.filePath(QStringLiteral("export.srt")), exportError)
                  && w.modified
                  && w.currentPath == projectPath
                  && w.history->index() == historyIndex,
              "SRT export preserves project and dirty state");

        QVector<SubtitleItem> exportRead;
        check(SrtFileHandler::load(exportedDir.filePath(QStringLiteral("export.srt")), exportRead, exportError)
                  && exportRead.size() == w.subtitles.size(),
              "UI export retains all rows");

        w.modified = false;
        w.currentPath.clear();
        w.tracks.resize(1);
        w.refreshTracks();

        QTemporaryDir dir;
        QString error;
        QVector<SubtitleItem> loaded;
        check(SrtFileHandler::save(dir.filePath(QStringLiteral("tracks.srt")), cues, error)
                  && SrtFileHandler::load(dir.filePath(QStringLiteral("tracks.srt")), loaded, error)
                  && loaded.size() == cues.size(),
              "SRT retains every cue");
        for (int i = 0; i < cues.size(); ++i) {
            check(cues[i].text == loaded[i].text
                      && cues[i].startMs == loaded[i].startMs
                      && loaded[i].trackId == 1,
                  "SRT initializes explicit S1 without content loss");
        }

        t->setDuration(3600000000000LL);
        t->setAutoFollow(true);
        t->setPosition(3599999999000LL);
        check(t->position == 3599999999000LL && t->horizontalScrollBar()->value() > 0,
              "long absolute time remains representable");

        t->setDuration(w.player->duration());
        t->setZoom(10);
        t->horizontalScrollBar()->setValue(0);

        if (!qEnvironmentVariable("TRACK_CAPTURE").isEmpty()) {
            w.subtitles = {{1, 1000, 4000, QStringLiteral("Hello, world!"), 1}};
            w.refreshTable();
            w.seek(2200);
            QApplication::processEvents();
            check(w.grab().save(qEnvironmentVariable("TRACK_CAPTURE")), "capture saved");
        }

        for (const int n : {100, 1000, 10000}) {
            QVector<SubtitleItem> overlapping;
            overlapping.reserve(n);
            for (int i = 0; i < n; ++i) {
                overlapping.append({i + 1, 0, 100000, QString::number(i), 1});
            }

            QElapsedTimer clock;
            clock.start();
            index.rebuild(overlapping, w.tracks);
            const qint64 buildNs = clock.nsecsElapsed();
            check(index.find(50000) == n - 1, "extreme overlap deterministic");

            w.subtitles = overlapping;
            clock.restart();
            w.refreshTable();
            const qint64 refreshMs = clock.elapsed();

            clock.restart();
            for (int i = 0; i < 1000; ++i) {
                w.syncPosition(i);
            }
            const qint64 syncMs = clock.elapsed();

            t->setZoom(100);
            t->horizontalScrollBar()->setValue(0);
            t->setPosition(0);
            t->setSnapping(true);

            const QRect block = t->cueRect(n - 1);
            sendMouse(t, QEvent::MouseButtonPress, block.center());
            clock.restart();
            for (int i = 0; i < 100; ++i) {
                sendMouse(t, QEvent::MouseMove, block.center() + QPoint(20 + (i % 10), 0));
                t->viewport()->repaint();
            }
            const qint64 dragMs = clock.elapsed();
            t->cancelDrag();

            qInfo() << "DRAG_PERF" << n << "100_move_preview_paint_ms" << dragMs;
            qInfo() << "TRACK_PERF" << n << "index_ns" << buildNs << "table_ms" << refreshMs
                    << "1000_sync_ms" << syncMs;
        }
        w.modified = false;
    }
};

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    qInstallMessageHandler([](QtMsgType, const QMessageLogContext &, const QString &message) {
        std::fprintf(stderr, "%s\n", message.toUtf8().constData());
    });
    TrackChecks::run();
    return 0;
}

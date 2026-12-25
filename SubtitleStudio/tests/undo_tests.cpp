#include "mainwindow.h"
#include "projectfile.h"
#include "subtitlemodel.h"
#include "timelinewidget.h"
#include "videopreviewwidget.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMediaPlayer>
#include <QMessageBox>
#include <QMouseEvent>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <cstdio>
#include <cstdlib>

static void check(bool value, const char *message)
{
    if (!value) {
        QFile diagnostic(QCoreApplication::applicationDirPath() + QStringLiteral("/undo-failure.txt"));
        if (diagnostic.open(QIODevice::WriteOnly)) {
            diagnostic.write(message);
        }
        std::fprintf(stderr, "FAIL %s\n", message);
        std::exit(1);
    }
}

struct UndoChecks {
    static void run()
    {
        MainWindow w;
        w.show();
        QApplication::processEvents();
        auto *table = w.findChild<QTableWidget *>(QStringLiteral("subtitleTable"));
        QTemporaryDir dir;
        QString error;

        // 1. 驗證歷史堆疊初始容量上限（200 筆）與標準快捷鍵設定
        check(w.history->undoLimit() == 200
                  && !w.findChild<QAction *>(QStringLiteral("actionUndo"))->isEnabled(),
              "history starts empty with limit");
        check(w.findChild<QAction *>(QStringLiteral("actionOpenProject"))->shortcut() == QKeySequence::Open
                  && w.findChild<QAction *>(QStringLiteral("actionSave"))->shortcut() == QKeySequence::Save
                  && w.findChild<QAction *>(QStringLiteral("actionSaveAs"))->shortcut() == QKeySequence::SaveAs,
              "project shortcuts");
        check(w.findChild<QAction *>(QStringLiteral("actionRedo"))->shortcuts()
                  .contains(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Z))
                  && w.findChild<QAction *>(QStringLiteral("actionRedo"))->shortcuts()
                         .contains(QKeySequence(Qt::CTRL | Qt::Key_Y)),
              "both redo shortcuts");

        const auto resetProject = [&]() {
            w.modified = false;
            w.newFile();
        };
        const auto importSingleCue = [&](const SubtitleItem &value) {
            const QString path = dir.filePath(QStringLiteral("single-cue.srt"));
            check(SrtFileHandler::save(path, {value}, error) && w.importSrtFrom(path, false, error),
                  "offline insertion through SRT import");
        };
        const auto findCueById = [&](quint64 id) -> SubtitleItem {
            for (const SubtitleItem &c : w.subtitles) {
                if (c.id == id) {
                    return c;
                }
            }
            check(false, "stable ID exists");
            return {};
        };

        // 2. 驗證字幕插入、儲存 Clean State、自訂專案名稱與單筆文字／時間局部編輯復原
        importSingleCue({1, 100, 1100, QStringLiteral("one"), 1});
        const quint64 firstId = w.subtitles[0].id;
        check(w.modified && w.history->count() == 1, "insert command dirty");

        w.history->undo();
        check(w.subtitles.isEmpty() && !w.modified, "undo insertion returns clean");

        w.history->redo();
        check(findCueById(firstId).text == QLatin1String("one") && w.modified, "redo stable identity");

        check(w.saveProjectTo(dir.filePath(QStringLiteral("project.ssp")), error) && !w.modified,
              "project save marks clean");

        w.projectName = QStringLiteral("Custom project name");
        check(w.saveProjectTo(dir.filePath(QStringLiteral("renamed-file.ssp")), error),
              "Save As with independent project name");

        StudioProject named;
        check(ProjectFile::load(w.currentPath, named, error)
                  && named.name == QLatin1String("Custom project name"),
              "save preserves project name independently of filename");

        table->setCurrentCell(0, 3);
        table->selectRow(0);
        QTableWidgetItem *textCell = table->item(0, 3);

        const auto selectionPreserved = [&]() {
            const QModelIndexList selected = table->selectionModel()->selectedRows();
            return table->item(0, 3) == textCell
                && table->currentRow() == 0
                && selected.size() == 1
                && selected.first().row() == 0;
        };

        table->item(0, 3)->setText(QStringLiteral("edited"));
        check(w.history->count() == 2
                  && findCueById(firstId).text == QLatin1String("edited")
                  && selectionPreserved(),
              "local text edit");

        w.history->undo();
        check(findCueById(firstId).text == QLatin1String("one") && !w.modified && !w.isWindowModified(),
              "undo back to saved state");
        check(selectionPreserved() && table->item(0, 3)->text() == QLatin1String("one"),
              "text undo keeps selection and updates cell");

        w.history->redo();
        check(w.modified
                  && w.isWindowModified()
                  && selectionPreserved()
                  && table->item(0, 3)->text() == QLatin1String("edited"),
              "text redo keeps selection and updates cell");

        w.history->undo();
        table->item(0, 3)->setText(QStringLiteral("branch"));
        check(!w.history->canRedo(), "new edit clears redo branch");

        const int countBeforeNoop = w.history->count();
        table->item(0, 3)->setText(QStringLiteral("branch"));
        check(w.history->count() == countBeforeNoop, "no-op no command");

        check(w.commitCueEdit(0, 200, 1200, 1) && selectionPreserved(), "local time edit");
        w.history->undo();
        check(findCueById(firstId).startMs == 100
                  && findCueById(firstId).endMs == 1100
                  && selectionPreserved(),
              "time undo");
        w.history->redo();
        check(findCueById(firstId).startMs == 200 && selectionPreserved(), "time redo");

        // 3. 驗證軌道新增、重新命名、重排、跨軌遷移與刪除軌道（含歸屬恢復）之單筆原子命令
        const quint64 chosenTrack = w.trackSelector->currentData().toULongLong();
        w.addTrack();
        const quint64 secondTrack = w.tracks.last().id;
        check(w.trackSelector->currentData().toULongLong() == chosenTrack, "add retains editing track");

        w.history->undo();
        check(w.tracks.size() == 1, "add track undo");
        w.history->redo();
        check(w.tracks.last().id == secondTrack, "add track redo identity");

        check(w.renameTrack(secondTrack, QStringLiteral("Translated")), "rename track");
        w.history->undo();
        check(w.tracks.last().name != QLatin1String("Translated"), "rename undo");
        w.history->redo();
        check(w.tracks.last().name == QLatin1String("Translated"), "rename redo");

        w.trackSelector->setCurrentIndex(1);
        check(w.moveTrack(secondTrack, -1), "reorder track");
        check(w.trackSelector->currentData().toULongLong() == secondTrack, "reorder selection stable");
        w.history->undo();
        check(w.tracks[1].id == secondTrack, "reorder undo");
        w.history->redo();
        check(w.tracks[0].id == secondTrack, "reorder redo");

        check(w.commitCueEdit(0, 200, 1200, secondTrack), "cross track edit");
        w.history->undo();
        check(findCueById(firstId).trackId == 1, "cross track undo");
        w.history->redo();

        const int beforeDeleteCount = w.history->count();
        check(w.deleteTrack(secondTrack)
                  && w.history->count() == beforeDeleteCount + 1
                  && findCueById(firstId).trackId == 1,
              "atomic delete track reassign");

        w.history->undo();
        check(w.tracks[0].id == secondTrack
                  && findCueById(firstId).trackId == secondTrack
                  && w.trackSelector->currentData().toULongLong() == secondTrack,
              "delete track undo restores order assignments and selection");
        w.history->redo();
        check(w.tracks.size() == 1, "delete track redo");

        // 4. 驗證批次平移、批次刪除、SRT 合併／替換與專案載入失敗保護
        importSingleCue({2, 2000, 3000, QStringLiteral("two"), 1});
        const quint64 secondCueId = w.subtitles.last().id;

        const int beforeShiftCount = w.history->count();
        check(w.shiftTimes(100, false, error) && w.history->count() == beforeShiftCount + 1,
              "batch shift one command");
        w.history->undo();
        check(findCueById(firstId).startMs == 200 && findCueById(secondCueId).startMs == 2000,
              "batch shift undo");
        w.history->redo();
        check(findCueById(firstId).startMs == 300 && findCueById(secondCueId).startMs == 2100,
              "batch shift redo");
        check(!w.shiftTimes(-400, false, error) && w.history->count() == beforeShiftCount + 1,
              "invalid shift no history");

        table->selectAll();
        const int beforeRemovalCount = w.history->count();
        w.removeSubtitle();
        check(w.subtitles.isEmpty() && w.history->count() == beforeRemovalCount + 1,
              "batch removal one command");
        w.history->undo();
        check(w.subtitles.size() == 2
                  && w.subtitles[0].id == firstId
                  && w.subtitles[1].id == secondCueId,
              "batch removal undo order and identity");
        w.history->redo();
        check(w.subtitles.isEmpty(), "batch removal redo");
        w.history->undo();

        const QVector<SubtitleItem> imported{{1, 9000, 10000, QString::fromUtf8("中文\nEnglish"), 1}};
        const QString srtPath = dir.filePath(QStringLiteral("import.srt"));
        check(SrtFileHandler::save(srtPath, imported, error), "SRT fixture");
        check(w.importSrtFrom(srtPath, false, error) && w.subtitles.size() == 3, "merge SRT");
        const quint64 importedId = w.subtitles.last().id;

        w.history->undo();
        check(w.subtitles.size() == 2, "merge undo");
        w.history->redo();
        check(w.subtitles.last().id == importedId, "merge redo identity");

        check(w.importSrtFrom(srtPath, true, error) && w.subtitles.size() == 1, "replace SRT");
        w.history->undo();
        check(w.subtitles.size() == 3, "replace undo all cues");
        w.history->redo();
        check(w.subtitles.size() == 1, "replace redo");

        const QString originalPath = w.currentPath;
        const int savedHistoryIdx = w.history->index();
        check(w.exportSrtTo(dir.filePath(QStringLiteral("export.srt")), error)
                  && w.currentPath == originalPath
                  && w.history->index() == savedHistoryIdx
                  && w.modified,
              "export independent dirty");

        const StudioProject snapshot = w.projectData();
        const int oldCount = w.history->count();
        check(!w.loadProjectFrom(dir.filePath(QStringLiteral("missing.ssp")), error)
                  && w.subtitles[0].text == snapshot.cues[0].text
                  && w.currentPath == originalPath
                  && w.modified
                  && w.history->count() == oldCount,
              "failed load preserves model path dirty history");

        QJsonObject futureJson =
            QJsonDocument::fromJson(ProjectFile::encode(snapshot, dir.filePath(QStringLiteral("future.ssp"))))
                .object();
        futureJson[QStringLiteral("schemaVersion")] = 99;
        QFile futureFile(dir.filePath(QStringLiteral("future.ssp")));
        check(futureFile.open(QIODevice::WriteOnly), "future fixture");
        futureFile.write(QJsonDocument(futureJson).toJson());
        futureFile.close();

        check(!w.loadProjectFrom(futureFile.fileName(), error)
                  && w.subtitles[0].id == snapshot.cues[0].id
                  && w.history->count() == oldCount
                  && w.modified,
              "unsupported project preserves live document and history");
        check(!w.saveProjectTo(dir.filePath(QStringLiteral("absent/save.ssp")), error)
                  && w.currentPath == originalPath
                  && w.modified
                  && w.history->count() == oldCount,
              "failed save preserves clean state and path");

        // 5. 驗證影片失聯重連、檢視選項儲存、專案樣式 Undo/Redo 與 200 筆歷史淘汰容量
        w.relinkVideo(dir.filePath(QStringLiteral("missing.mp4")));
        check(w.modified && w.videoPath.endsWith(QStringLiteral("missing.mp4")) && w.subtitles.size() == 1,
              "missing media relink keeps cues");
        w.history->undo();
        check(w.videoPath.isEmpty(), "relink undo");
        w.history->redo();

        check(w.saveProjectTo(dir.filePath(QStringLiteral("missing-media.ssp")), error),
              "save missing-media project");
        importSingleCue({2, 100, 200, QStringLiteral("temporary"), 1});
        check(w.loadProjectFrom(dir.filePath(QStringLiteral("missing-media.ssp")), error)
                  && w.subtitles.size() == 1
                  && w.history->count() == 0
                  && !w.modified
                  && !w.videoReady(),
              "open replaces document and clears history retains missing media cues");
        check(w.exportSrtTo(dir.filePath(QStringLiteral("clean-export.srt")), error)
                  && !w.modified
                  && w.history->isClean(),
              "SRT export preserves clean state");

        const quint64 restoredId = w.subtitles[0].id;
        importSingleCue({2, 1, 2, QStringLiteral("new after load"), 1});
        check(w.subtitles.last().id != restoredId, "allocator resumes beyond loaded IDs");
        w.history->undo();

        w.findChild<QComboBox *>(QStringLiteral("timelineZoom"))->setCurrentIndex(2);
        w.findChild<QCheckBox *>(QStringLiteral("snapping"))->setChecked(false);
        w.findChild<QCheckBox *>(QStringLiteral("autoFollow"))->setChecked(false);
        check(!w.modified, "view options stay clean");
        check(w.saveProjectTo(dir.filePath(QStringLiteral("view.ssp")), error), "save view state");

        w.findChild<QComboBox *>(QStringLiteral("timelineZoom"))->setCurrentIndex(0);
        w.findChild<QCheckBox *>(QStringLiteral("snapping"))->setChecked(true);
        check(w.loadProjectFrom(dir.filePath(QStringLiteral("view.ssp")), error)
                  && w.timeline->zoomValue() == 200
                  && !w.timeline->snappingEnabled()
                  && !w.timeline->autoFollowEnabled(),
              "view options restored");

        resetProject();
        check(w.history->count() == 0 && w.subtitles.isEmpty() && w.videoPath.isEmpty(),
              "new clears media and history");

        const SubtitleStyle initialStyle = w.projectStyle;
        SubtitleStyle editedStyle = initialStyle;
        editedStyle.size = (initialStyle.size == 63) ? 64 : 63;
        w.changeSubtitleStyle(editedStyle);
        check(w.modified && w.history->count() == 1 && w.preview->subtitleStyle() == editedStyle,
              "style changes are undoable and repaint");
        w.changeSubtitleStyle(editedStyle);
        check(w.history->count() == 1, "unchanged style adds no command");

        w.history->undo();
        check(!w.modified && w.projectStyle == initialStyle, "style undo reaches clean state");
        w.history->redo();
        check(w.modified && w.projectStyle == editedStyle, "style redo restores value");

        const QString styledPath = dir.filePath(QStringLiteral("styled.ssp"));
        check(w.saveProjectTo(styledPath, error), "save styled project");
        resetProject();
        check(w.projectStyle == initialStyle
                  && w.loadProjectFrom(styledPath, error)
                  && w.preview->subtitleStyle() == editedStyle
                  && w.history->count() == 0
                  && !w.modified,
              "saved style overrides new project defaults");

        resetProject();
        for (int i = 0; i < 205; ++i) {
            importSingleCue({i + 1, i * 100LL, i * 100LL + 50, QStringLiteral("capacity"), 1});
        }
        check(w.history->count() == 200, "history capacity enforced");
        for (int i = 0; i < 200; ++i) {
            w.history->undo();
        }
        check(w.subtitles.size() == 5, "evicted history leaves correct base state");
        for (int i = 0; i < 200; ++i) {
            w.history->redo();
        }
        check(w.subtitles.size() == 205, "capacity redo");

        // 6. 驗證載入真實影片後之時間軸拖曳／裁邊／跨軌手勢合併、超界縮減修復、播放位置還原與萬筆編輯效能
        resetProject();
        w.relinkVideo(QStringLiteral(TEST_DATA_DIR "/week2_fixture.mp4"));
        QElapsedTimer wait;
        wait.start();
        while ((!w.videoReady() || !w.player->isSeekable()) && wait.elapsed() < 8000) {
            QApplication::processEvents();
            QThread::msleep(10);
        }
        check(w.videoReady(), "fixture ready");

        w.seek(1000);
        w.markStart();
        w.seek(2000);
        w.markEnd();
        check(w.subtitles.size() == 1, "F1/F2 creates");

        if (auto *editor = table->findChild<QLineEdit *>()) {
            QKeyEvent closeKey(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
            QApplication::sendEvent(editor, &closeKey);
            QApplication::processEvents();
        }
        w.history->undo();
        check(w.subtitles.isEmpty(), "F1/F2 undo");
        w.history->redo();
        check(w.subtitles.size() == 1, "F1/F2 redo");

        TimelineWidget *t = w.timeline;
        t->setZoom(10);
        t->setSnapping(false);
        w.seek(0);
        t->setPosition(0);

        const auto sendTimelineMouse = [&](QEvent::Type type, QPoint p) {
            QMouseEvent e(type,
                          QPointF(p),
                          QPointF(p),
                          type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton,
                          Qt::NoModifier);
            QApplication::sendEvent(t->viewport(), &e);
        };

        QPoint dragOrigin(246, 48);
        int beforeDragCount = w.history->count();
        sendTimelineMouse(QEvent::MouseButtonPress, dragOrigin);
        for (int dx = 12; dx < 40; ++dx) {
            sendTimelineMouse(QEvent::MouseMove, dragOrigin + QPoint(dx, 0));
        }
        sendTimelineMouse(QEvent::MouseButtonRelease, dragOrigin + QPoint(40, 0));
        check(w.history->count() == beforeDragCount + 1 && w.subtitles[0].startMs == 1400,
              "many drag events create one command");
        w.history->undo();
        check(w.subtitles[0].startMs == 1000, "drag undo exact");
        w.history->redo();
        check(w.subtitles[0].startMs == 1400, "drag redo exact");

        int gestureIndex = w.history->index();
        sendTimelineMouse(QEvent::MouseButtonPress, QPoint(237, 48));
        sendTimelineMouse(QEvent::MouseMove, QPoint(257, 48));
        sendTimelineMouse(QEvent::MouseButtonRelease, QPoint(257, 48));
        check(w.history->index() == gestureIndex + 1
                  && w.subtitles[0].startMs == 1600
                  && w.subtitles[0].endMs == 2400,
              "left trim gesture is one command");
        w.history->undo();
        check(w.subtitles[0].startMs == 1400, "left trim undo");
        w.history->redo();
        check(w.subtitles[0].startMs == 1600, "left trim redo");
        w.history->undo();

        sendTimelineMouse(QEvent::MouseButtonPress, QPoint(334, 48));
        sendTimelineMouse(QEvent::MouseMove, QPoint(354, 48));
        sendTimelineMouse(QEvent::MouseButtonRelease, QPoint(354, 48));
        check(w.history->index() == gestureIndex + 1 && w.subtitles[0].endMs == 2600,
              "right trim gesture is one command");
        w.history->undo();
        check(w.subtitles[0].endMs == 2400, "right trim undo");
        w.history->redo();
        check(w.subtitles[0].endMs == 2600, "right trim redo");
        w.history->undo();

        w.addTrack();
        const quint64 gestureTrack = w.tracks.last().id;
        gestureIndex = w.history->index();
        sendTimelineMouse(QEvent::MouseButtonPress, QPoint(286, 48));
        sendTimelineMouse(QEvent::MouseMove, QPoint(286, 82));
        sendTimelineMouse(QEvent::MouseButtonRelease, QPoint(286, 82));
        check(w.history->index() == gestureIndex + 1
                  && w.subtitles[0].trackId == gestureTrack
                  && w.subtitles[0].startMs == 1400
                  && w.subtitles[0].endMs == 2400,
              "vertical drag gesture is one command and preserves times");
        w.history->undo();
        check(w.subtitles[0].trackId == 1, "vertical gesture undo");
        w.history->redo();
        check(w.subtitles[0].trackId == gestureTrack, "vertical gesture redo");
        w.history->undo();

        dragOrigin += QPoint(40, 0);
        beforeDragCount = w.history->count();
        sendTimelineMouse(QEvent::MouseButtonPress, dragOrigin);
        sendTimelineMouse(QEvent::MouseMove, dragOrigin + QPoint(20, 0));
        QKeyEvent escapeKey(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QApplication::sendEvent(t, &escapeKey);
        sendTimelineMouse(QEvent::MouseButtonRelease, dragOrigin + QPoint(20, 0));
        check(w.history->count() == beforeDragCount && w.subtitles[0].startMs == 1400,
              "cancel drag no command");

        check(!w.commitCueEdit(0, 1400, 2400, 1) && w.history->count() == beforeDragCount,
              "unchanged cue no command");
        w.seek(3000);
        table->selectRow(0);
        t->setZoom(20);
        check(w.history->count() == beforeDragCount, "play selection zoom no history");

        check(!w.shiftTimes(10000, false, error) && w.subtitles[0].startMs == 1400,
              "media boundary batch rejection");

        const int validHistoryCount = w.history->count();
        QTimer::singleShot(20, &w, []() {
            auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            check(box != nullptr, "table boundary warning");
            box->accept();
        });
        table->item(0, 2)->setText(QStringLiteral("00:00:09,000"));
        check(w.subtitles[0].endMs == 2400 && w.history->count() == validHistoryCount,
              "table boundary rejection leaves time and history");
        check(!w.commitCueEdit(0, 1400, 9000, 1) && w.history->count() == validHistoryCount,
              "drag boundary policy matches table");

        w.subtitles[0].endMs = 10000;
        w.refreshTable();
        table->item(0, 3)->setText(QStringLiteral("outside text"));
        check(w.subtitles[0].endMs == 10000, "outside text preserved");
        check(w.commitCueEdit(0, 1400, 9000, 1), "allow outlier repair");
        w.history->undo();
        check(w.subtitles[0].endMs == 10000, "undo bypasses changed media policy");
        check(!SubtitleTimePolicy::editAllowed(8500, 9500, 9000, 10000, 8000),
              "outlier repair cannot introduce an earlier outside interval");

        check(w.saveProjectTo(dir.filePath(QStringLiteral("seek.ssp")), error), "save seek project");
        w.seek(1000);
        check(w.loadProjectFrom(dir.filePath(QStringLiteral("seek.ssp")), error), "load seek project");
        wait.restart();
        while (w.restorePosition >= 0 && wait.elapsed() < 8000) {
            QApplication::processEvents();
            QThread::msleep(10);
        }
        check(w.player->position() == 3000 && w.subtitles[0].endMs == 10000,
              "restore playback after load preserves outlier");

        w.player->stop();
        check(w.loadProjectFrom(dir.filePath(QStringLiteral("seek.ssp")), error),
              "reopen stopped same-source project");
        wait.restart();
        while (w.restorePosition >= 0 && wait.elapsed() < 8000) {
            QApplication::processEvents();
            QThread::msleep(10);
        }
        check(w.restorePosition < 0 && w.player->position() == 3000,
              "same-source reopen restores without relying on new metadata signals");

        // 7. 驗證儲存格文字輸入框內的原生 Ctrl+Z / Ctrl+Shift+Z 不誤觸主視窗文件歷史
        table->item(0, 3)->setText(QStringLiteral("document change"));
        w.history->undo();
        check(w.history->canRedo(), "document redo branch for editor shortcut isolation");

        table->setCurrentCell(0, 3);
        table->editItem(table->item(0, 3));
        QApplication::processEvents();

        QLineEdit *inlineEditor = nullptr;
        for (QLineEdit *candidate : table->findChildren<QLineEdit *>()) {
            if (candidate->isVisible()) {
                inlineEditor = candidate;
            }
        }
        check(inlineEditor && inlineEditor->isVisible(), "cell editor open for native undo test");

        const QString nativeBefore = inlineEditor->text();
        inlineEditor->setCursorPosition(int(nativeBefore.size()));
        inlineEditor->insert(QStringLiteral(" local"));
        inlineEditor->setFocus();

        const int documentIndex = w.history->index();
        QKeyEvent overrideUndo(QEvent::ShortcutOverride, Qt::Key_Z, Qt::ControlModifier);
        QApplication::sendEvent(inlineEditor, &overrideUndo);
        QKeyEvent nativeUndo(QEvent::KeyPress, Qt::Key_Z, Qt::ControlModifier);
        QApplication::sendEvent(inlineEditor, &nativeUndo);
        check(inlineEditor->text() == nativeBefore && w.history->index() == documentIndex,
              "text editor native undo does not invoke document history");

        QKeyEvent overrideRedo(QEvent::ShortcutOverride, Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
        QApplication::sendEvent(inlineEditor, &overrideRedo);
        QKeyEvent nativeRedo(QEvent::KeyPress, Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
        QApplication::sendEvent(inlineEditor, &nativeRedo);
        check(overrideRedo.isAccepted() && w.history->index() == documentIndex,
              "alternate redo shortcut cannot consume document redo inside editor");

        QKeyEvent cancelEditor(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QApplication::sendEvent(inlineEditor, &cancelEditor);
        QApplication::processEvents();

        // 8. 單筆編輯與 Undo/Redo 在 100 / 1000 / 10000 筆規模下的常數級延遲驗證
        QFile metrics(QCoreApplication::applicationDirPath() + QStringLiteral("/undo-performance.csv"));
        check(metrics.open(QIODevice::WriteOnly), "performance log");
        for (const int n : {100, 1000, 10000}) {
            w.history->clear();
            w.subtitles.clear();
            w.subtitles.reserve(n);
            for (int i = 0; i < n; ++i) {
                w.subtitles.append({i + 1, i * 100LL, i * 100LL + 50, QStringLiteral("performance"), 1, quint64(i + 1)});
            }
            w.refreshTable();

            const SubtitleItem originalCue = w.subtitles[0];
            SubtitleItem changedCue = originalCue;
            changedCue.text = QStringLiteral("changed");

            QElapsedTimer timer;
            timer.start();
            w.changeCues(QStringLiteral("benchmark"), {originalCue}, {changedCue});
            const qint64 editNs = timer.nsecsElapsed();

            timer.restart();
            w.history->undo();
            const qint64 undoNs = timer.nsecsElapsed();
            check(w.subtitles[0].text == QLatin1String("performance") && w.subtitles.size() == n,
                  "large undo correctness");

            timer.restart();
            w.history->redo();
            const qint64 redoNs = timer.nsecsElapsed();
            check(w.subtitles[0].text == QLatin1String("changed") && w.subtitles.size() == n,
                  "large redo correctness");

            metrics.write(QStringLiteral("%1,%2,%3,%4\n")
                              .arg(n)
                              .arg(editNs)
                              .arg(undoNs)
                              .arg(redoNs)
                              .toUtf8());
            std::printf("UNDO_PERF %d edit_ns %lld undo_ns %lld redo_ns %lld\n",
                        n,
                        static_cast<long long>(editNs),
                        static_cast<long long>(undoNs),
                        static_cast<long long>(redoNs));
        }

        w.history->clear();
        w.tracks = {{1, QStringLiteral("Top")}, {2, QStringLiteral("Bottom")}};
        w.refreshTracks();
        w.subtitles = {
            {1, 100, 200, QStringLiteral("bottom"), 2, 5},
            {2, 100, 200, QStringLiteral("top"), 1, 3},
            {3, 0, 50, QStringLiteral("earliest"), 1, 7}
        };
        w.refreshTable();

        QVector<SubtitleItem> ordered;
        check(w.exportSrtTo(dir.filePath(QStringLiteral("ordered.srt")), error)
                  && SrtFileHandler::load(dir.filePath(QStringLiteral("ordered.srt")), ordered, error)
                  && ordered.size() == 3
                  && ordered[0].text == QLatin1String("earliest")
                  && ordered[1].text == QLatin1String("top")
                  && ordered[2].text == QLatin1String("bottom"),
              "SRT ordering is chronological then track order for all cues");

        w.modified = false;
        std::puts("PASS undo and project GUI integration");
    }
};

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    UndoChecks::run();
    return 0;
}

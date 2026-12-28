#include "mainwindow.h"
#include "autosubtitle.h"
#include "timelinewidget.h"
#include "videoexporter.h"
#include "videopreviewwidget.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QDebug>
#include <QDialog>
#include <QElapsedTimer>
#include <QFontComboBox>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMediaPlayer>
#include <QMimeData>
#include <QMouseEvent>
#include <QPushButton>
#include <QScrollBar>
#include <QSlider>
#include <QTableWidget>
#include <QThread>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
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

struct PlayerChecks {
    static void checkAutoSubtitleSegmentation()
    {
        const auto parse = [](const QString &text, qint64 end = 5000) {
            const QJsonObject segment{
                {QStringLiteral("offsets"), QJsonObject{{QStringLiteral("from"), 1000},
                                                       {QStringLiteral("to"), end}}},
                {QStringLiteral("text"), text},
            };
            const QJsonObject result{{QStringLiteral("transcription"), QJsonArray{segment}}};
            return AutoSubtitleDialog::parseResult(QJsonDocument(result).toJson());
        };

        const auto spoken = parse(QStringLiteral("「你好！」今天真的很好。"));
        check(spoken.size() == 2 && spoken[0].text == QStringLiteral("「你好！」")
                  && spoken[1].text == QStringLiteral("今天真的很好。"),
              "whisper sentence punctuation keeps closing quotes with the sentence");
        check(spoken[0].startMs == 1000 && spoken[0].endMs == 2000
                  && spoken[1].startMs == 2000 && spoken[1].endMs == 5000,
              "whisper cue time follows the spoken character counts and preserves the full interval");

        const auto english = parse(QStringLiteral("Dr. Lin paid 3.14. Is that right? It is."));
        check(english.size() == 3 && english[0].text == QStringLiteral("Dr. Lin paid 3.14.")
                  && english[1].text == QStringLiteral("Is that right?"),
              "whisper sentence punctuation preserves abbreviations and decimals");

        const auto longEnglish = parse(QStringLiteral("A subtitle can stay with this clause, then continue with the next words."));
        check(longEnglish.size() == 2 && longEnglish[0].text == QStringLiteral("A subtitle can stay with this clause,")
                  && longEnglish[1].text == QStringLiteral("then continue with the next words."),
              "whisper long sentences prefer a phrase break");

        const auto longChinese = parse(QString(60, u'字'), 7000);
        check(longChinese.size() == 3 && longChinese[0].text.size() == 24
                  && longChinese[1].text.size() == 24 && longChinese[2].text.size() == 12
                  && longChinese[0].endMs == 3400 && longChinese[1].endMs == 5800
                  && longChinese[2].endMs == 7000,
              "whisper long Chinese text splits at fullwidth boundaries with proportional timing");

        const auto veryShort = parse(QStringLiteral("好！真的嗎？"), 1001);
        check(veryShort.size() == 1 && veryShort[0].text == QStringLiteral("好！真的嗎？")
                  && veryShort[0].startMs == 1000 && veryShort[0].endMs == 1001,
              "whisper extremely short intervals retain all text in a valid cue");
    }

    static void run()
    {
        checkAutoSubtitleSegmentation();

        // 1. 驗證各長寬比來源於 16:9 容器內的等比置中計算
        const QSize testSources[]{
            QSize(1920, 1080),
            QSize(1080, 1920),
            QSize(640, 480),
            QSize(2520, 1080)
        };
        for (const QSize &source : testSources) {
            const QRect container(10, 20, 640, 360);
            const QRect fitted = AspectRatioWidget::fitRect(container, source);
            check(container.contains(fitted), "Fit contains full source");
            check(qAbs(fitted.width() * double(source.height()) / source.width() - fitted.height()) < 1.1,
                  "Fit aspect preserved");
            check(qAbs(fitted.center().x() - container.center().x()) <= 1
                      && qAbs(fitted.center().y() - container.center().y()) <= 1,
                  "Fit centered");
        }

        // 2. 驗證未載入影片時所有媒體相依動作（輸出、新增、打軸、貼上、剪下、全螢幕）皆安全停用
        MainWindow w;
        w.resize(1180, 820);
        w.show();
        QApplication::processEvents();

        check(w.projectStyle.family == SubtitleStyles::automaticFontFamily && w.projectStyle.size == 72
                  && w.projectStyle.weight == QFont::ExtraBold,
              "new project uses the language-aware family, size 72, and weight 800");
        auto *cueStyleAction = w.findChild<QAction *>(QStringLiteral("actionCueStyle"));
        auto *quickPanel = w.findChild<QWidget *>(QStringLiteral("quickStylePanel"));
        check(cueStyleAction && !cueStyleAction->isVisible() && quickPanel && quickPanel->isHidden(),
              "cue style menu and quick panel are initially hidden without a selection");

        auto *trackStyleAction = w.findChild<QAction *>(QStringLiteral("actionTrackStyle"));
        check(trackStyleAction && trackStyleAction->isEnabled(), "track style action available");
        bool checkedStyleDialog = false;
        QTimer::singleShot(0, &w, [&]() {
            auto *dialog = w.findChild<QDialog *>(QStringLiteral("subtitleStyleDialog"));
            check(dialog, "track style dialog opened");
            auto *family = dialog->findChild<QComboBox *>(QStringLiteral("styleValue_family"));
            auto *mode = dialog->findChild<QComboBox *>(QStringLiteral("styleMode_italic"));
            auto *italic = dialog->findChild<QCheckBox *>(QStringLiteral("styleValue_italic"));
            check(family && family->currentData().toString() == SubtitleStyles::automaticFontFamily,
                  "style dialog has an inline family chooser");
            check(mode && italic && !italic->isEnabled(), "boolean checkbox respects inheritance mode");
            mode->setCurrentIndex(1);
            italic->setChecked(true);
            check(italic->isEnabled(), "boolean checkbox can be edited in override mode");
            checkedStyleDialog = true;
            dialog->accept();
        });
        trackStyleAction->trigger();
        check(checkedStyleDialog && w.tracks.first().styleOverride.value(QStringLiteral("italic")).toBool(),
              "checkbox applies the chosen track override");
        w.history->undo();
        w.history->clear();

        auto *exportAction = w.findChild<QAction *>(QStringLiteral("actionExportVideo"));
        check(exportAction && !exportAction->isEnabled(), "no video export disabled");
        w.exportVideo();
        check(!w.exporter->busy(), "direct export guarded without video");

        auto *add = w.findChild<QAction *>(QStringLiteral("actionAddCue"));
        check(!add->isEnabled(), "empty add disabled");

        for (const int key : {Qt::Key_F1, Qt::Key_F2}) {
            QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier);
            QKeyEvent release(QEvent::KeyRelease, key, Qt::NoModifier);
            QApplication::sendEvent(&w, &press);
            QApplication::sendEvent(&w, &release);
        }
        check(!w.findChild<QAction *>(QStringLiteral("actionMarkStart"))->isEnabled()
                  && !w.findChild<QAction *>(QStringLiteral("actionMarkEnd"))->isEnabled(),
              "no video shortcuts disabled");

        add->trigger();
        w.addSubtitle();
        w.markStart();
        w.markEnd();
        w.seek(1000);
        check(w.subtitles.isEmpty() && w.pendingStart < 0, "no media guards including direct calls");

        auto *mime = new QMimeData;
        mime->setData(
            "application/x-subtitlestudio-cues+json",
            R"({"version":1,"cues":[{"start":0,"end":500,"lane":0,"text":"one"},{"start":100,"end":700,"lane":1,"text":"two"}]})");
        QApplication::clipboard()->setMimeData(mime);
        w.refreshClipboard();
        w.addTrack();
        w.history->setClean();

        auto *paste = w.findChild<QAction *>(QStringLiteral("actionPasteCues"));
        const quint64 nextId = w.nextCueId;
        const int editIndex = w.history->index();
        const int editCount = w.history->count();

        check(!paste->isEnabled() && w.clipboardItems.size() == 2,
              "no media disables a valid multi-track clipboard");
        paste->trigger();
        w.pasteSubtitles(0, 1);
        w.addSubtitleAt(0, 1);
        check(!w.insertCue({1, 0, 100, QStringLiteral("blocked"), 1}),
              "internal insertion rejects missing video");

        w.toggleFullscreen();
        check(!w.fullscreenWindow
                  && !w.findChild<QToolButton *>(QStringLiteral("fullscreenButton"))->isEnabled(),
              "no media disables fullscreen");
        check(w.subtitles.isEmpty()
                  && w.nextCueId == nextId
                  && w.history->index() == editIndex
                  && w.history->count() == editCount
                  && !w.modified,
              "no-media operations preserve allocator and history");

        for (const char *name : {"actionOpen", "actionImport", "actionSave"}) {
            check(w.findChild<QAction *>(QLatin1String(name))->isEnabled(),
                  "independent operations retained");
        }

        // 3. 驗證離線純複製、禁止剪下，以及行內文字輸入框原生 Ctrl+X 隔離保護
        auto *table = w.findChild<QTableWidget *>(QStringLiteral("subtitleTable"));
        w.subtitles = {{1, 0, 500, QStringLiteral("offline copy"), 1}};
        w.refreshTable();
        table->selectRow(0);
        w.updateState();

        auto *cut = w.findChild<QAction *>(QStringLiteral("actionCutCues"));
        check(!cut->isEnabled() && w.findChild<QAction *>(QStringLiteral("actionCopyCues"))->isEnabled(),
              "offline copy allowed, cut disabled");
        w.copySubtitles(false);
        check(QApplication::clipboard()->text() == QLatin1String("offline copy"), "offline pure copy");

        const quint64 offlineId = w.subtitles[0].id;
        const quint64 offlineNext = w.nextCueId;
        const int offlineIndex = w.history->index();
        const int offlineCount = w.history->count();
        const bool offlineDirty = w.modified;

        cut->trigger();
        w.copySubtitles(true);
        check(w.subtitles.size() == 1
                  && w.subtitles[0].id == offlineId
                  && w.nextCueId == offlineNext
                  && w.history->index() == offlineIndex
                  && w.history->count() == offlineCount
                  && w.modified == offlineDirty,
              "offline cut preserves IDs history and dirty state");

        QLineEdit native(&w);
        native.setText(QStringLiteral("native cut"));
        native.selectAll();
        QKeyEvent overrideCut(QEvent::ShortcutOverride, Qt::Key_X, Qt::ControlModifier);
        QApplication::sendEvent(&native, &overrideCut);
        QKeyEvent nativeCut(QEvent::KeyPress, Qt::Key_X, Qt::ControlModifier);
        QApplication::sendEvent(&native, &nativeCut);
        check(overrideCut.isAccepted()
                  && native.text().isEmpty()
                  && w.subtitles.size() == 1
                  && w.history->index() == offlineIndex,
              "native Ctrl X leaves document intact");

        // 4. 載入有效影片後驗證跨軌批次貼上、剪下復原、50ms 拖曳節流定位與 Auto Follow
        w.subtitles.clear();
        w.nextCueId = nextId;
        w.refreshTable();
        QApplication::clipboard()->setMimeData(new QMimeData);

        auto *restoreMime = new QMimeData;
        restoreMime->setData(
            "application/x-subtitlestudio-cues+json",
            R"({"version":1,"cues":[{"start":0,"end":500,"lane":0,"text":"one"},{"start":100,"end":700,"lane":1,"text":"two"}]})");
        QApplication::clipboard()->setMimeData(restoreMime);

        const QUrl fixture = QUrl::fromLocalFile(QStringLiteral(TEST_DATA_DIR "/week2_fixture.mp4"));
        w.player->setSource(fixture);
        check(!add->isEnabled(), "loading disabled");
        check(waitFor([&]() { return add->isEnabled() && w.player->isSeekable(); }), "loaded enables");
        check(paste->isEnabled(), "loading a valid video immediately enables paste");

        w.pasteSubtitles(0, w.tracks.last().id);
        w.pasteSubtitles(w.player->duration() - 600, 1);
        check(w.subtitles.isEmpty()
                  && w.nextCueId == nextId
                  && w.history->index() == editIndex
                  && w.history->count() == editCount
                  && !w.modified,
              "batch rejection is atomic for track and time bounds");

        w.pasteSubtitles(0, 1);
        check(w.subtitles.size() == 2
                  && w.subtitles[0].id == nextId
                  && w.subtitles[1].id == nextId + 1
                  && w.history->index() == editIndex + 1,
              "successful batch allocates both IDs in one command");

        w.history->setClean();
        table->selectRow(0);
        w.updateState();
        check(cut->isEnabled(), "valid media restores cut");

        const quint64 cutId = w.subtitles[0].id;
        const quint64 allocator = w.nextCueId;
        w.copySubtitles(true);
        check(w.subtitles.size() == 1 && w.modified, "cut deletes after verified clipboard write");

        w.history->undo();
        check(w.subtitles.size() == 2 && w.subtitles[0].id == cutId && !w.modified,
              "cut undo restores ID and clean state");

        w.history->redo();
        check(w.subtitles.size() == 1 && w.modified && w.nextCueId == allocator,
              "cut redo preserves allocator");

        w.history->undo();
        w.history->undo();

        w.player->play();
        check(waitFor([&]() { return w.player->position() > 100; }), "playing");
        w.player->pause();
        check(add->isEnabled(), "paused enabled");

        // 5. 驗證播放線拖曳節流、自動跟隨、播放結束重播及錯誤來源復原
        TimelineWidget *tl = w.timeline;
        tl->setZoom(10);
        tl->setDuration(100000);
        tl->setPosition(0);

        int seekCount = 0;
        qint64 finalSeek = -1;
        QObject::connect(tl, &TimelineWidget::seekRequested, &w, [&](qint64 t) {
            ++seekCount;
            finalSeek = t;
        });

        const auto sendScrubEvent = [&](QEvent::Type type,
                                        int x,
                                        Qt::MouseButton button,
                                        Qt::MouseButtons buttons) {
            QMouseEvent e(type,
                          QPointF(x + TimelineWidget::labelWidth, 5),
                          QPointF(x + TimelineWidget::labelWidth, 5),
                          button,
                          buttons,
                          Qt::NoModifier);
            QApplication::sendEvent(tl->viewport(), &e);
        };

        sendScrubEvent(QEvent::MouseButtonPress, 0, Qt::LeftButton, Qt::LeftButton);
        for (int x = 10; x <= 200; x += 10) {
            sendScrubEvent(QEvent::MouseMove, x, Qt::NoButton, Qt::LeftButton);
        }
        check(seekCount <= 2, "scrub seek throttled");
        check(waitFor([&]() { return finalSeek == 2000; }),
              "stationary held playhead delivers last seek before release");

        sendScrubEvent(QEvent::MouseButtonRelease, 201, Qt::LeftButton, Qt::NoButton);
        check(finalSeek == 2010 && w.player->position() == 2010, "release exact seek");

        tl->setAutoFollow(true);
        tl->setPosition(50000);
        check(tl->horizontalScrollBar()->value() == 5000, "follow aligns absolute position");

        tl->horizontalScrollBar()->setValue(100);
        tl->setPosition(51000);
        check(tl->horizontalScrollBar()->value() == 100, "manual scrolling suppresses follow");

        tl->setAutoFollow(true);
        tl->setPosition(100000);
        check(tl->horizontalScrollBar()->value() == tl->horizontalScrollBar()->maximum(),
              "end clamps scroll");

        w.seek(-500);
        check(w.player->position() == 0, "negative seek clamps");
        w.seek(999999);
        check(w.player->position() == w.player->duration(), "end seek clamps");

        w.seek(7900);
        w.player->play();
        check(waitFor([&]() { return w.player->mediaStatus() == QMediaPlayer::EndOfMedia; }),
              "actual playback end");
        check(add->isEnabled() && w.findChild<QSlider *>(QStringLiteral("positionSlider"))->isEnabled(),
              "end permits replay and seek");

        w.player->setSource(
            QUrl::fromLocalFile(QCoreApplication::applicationDirPath() + QStringLiteral("/missing.mp4")));
        check(!add->isEnabled(), "switch immediately disables");
        check(waitFor([&]() { return w.player->mediaStatus() == QMediaPlayer::InvalidMedia; }),
              "invalid media reported");
        check(!add->isEnabled() && !w.findChild<QSlider *>(QStringLiteral("positionSlider"))->isEnabled(),
              "error disables operations");
        check(!paste->isEnabled(), "invalid media disables paste again");

        w.player->setSource(fixture);
        check(waitFor([&]() { return add->isEnabled() && w.player->isSeekable(); }), "recovery loads");

        // 6. 回歸驗證快捷樣式列字型下拉選單在 QSignalBlocker 同步後，點擊指定索引仍正確寫入該字型名稱
        auto *quickFont = w.findChild<QFontComboBox *>(QStringLiteral("quickFontBox"));
        check(quickFont != nullptr, "quick font combo exists");
        if (quickFont->count() < 2) {
            quickFont->addItem(QStringLiteral("FallbackAlpha"));
            quickFont->addItem(QStringLiteral("FallbackBeta"));
        }
        const int targetFontIdx = quickFont->count() - 1;
        const QString expectedFamily = quickFont->itemText(targetFontIdx);
        check(!expectedFamily.isEmpty(), "quick font target family non-empty");
        w.subtitles = {{1, 0, 5000, QStringLiteral("Visual Cue"), 1, 901}};
        w.projectStyle.family = expectedFamily;
        w.refreshTable();
        table->selectRow(0);
        check(waitFor([&]() { return cueStyleAction->isVisible() && !quickPanel->isHidden(); }),
              "cue style menu and quick panel appear on selection");
        table->clearSelection();
        check(waitFor([&]() { return !cueStyleAction->isVisible() && quickPanel->isHidden(); }),
              "clearing selection hides the cue style menu and quick panel");
        table->selectRow(0);
        QApplication::processEvents();
        w.projectStyle.family = (expectedFamily == QLatin1String("Sans Serif"))
            ? QStringLiteral("Serif")
            : QStringLiteral("Sans Serif");
        emit quickFont->activated(targetFontIdx);
        check(w.subtitles[0].styleOverride.value(QStringLiteral("family")).toString() == expectedFamily,
              "quick font activation applies exact clicked item family");

        // 7. 驗證預覽畫面視覺拖曳定位、方向鍵微調及快捷粗體按鈕
        w.seek(1000);
        w.player->play();
        check(waitFor([&]() { return !w.preview->videoRect().isEmpty(); }), "preview frame ready");
        w.player->pause();
        w.seek(1000);
        w.syncPosition(1000);
        QApplication::processEvents();
        check(!w.preview->captionLayout().boxes.isEmpty(), "visual cue box laid out");

        const QRectF initialBox = w.preview->captionRect(w.preview->captionLayout().boxes.first());
        const QPointF boxCenter = initialBox.center();
        QMouseEvent vPress(QEvent::MouseButtonPress, boxCenter, boxCenter,
                           Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QMouseEvent vMove(QEvent::MouseMove, boxCenter + QPointF(30, -25), boxCenter + QPointF(30, -25),
                          Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QMouseEvent vRelease(QEvent::MouseButtonRelease, boxCenter + QPointF(30, -25), boxCenter + QPointF(30, -25),
                             Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(w.preview, &vPress);
        QApplication::sendEvent(w.preview, &vMove);
        QApplication::sendEvent(w.preview, &vRelease);
        check(w.subtitles[0].placement.manual, "visual drag switches cue to manual placement");

        const qreal draggedX = w.subtitles[0].placement.x;
        QKeyEvent nudgeRight(QEvent::KeyPress, Qt::Key_Right, Qt::ShiftModifier);
        QApplication::sendEvent(w.preview, &nudgeRight);
        check(w.subtitles[0].placement.x > draggedX, "Shift+Right nudges manual placement rightward");

        if (auto *boldBtn = w.findChild<QToolButton *>(QStringLiteral("quickBoldButton"))) {
            check(boldBtn->isChecked(), "new default weight is shown as bold");
            boldBtn->click();
            check(w.subtitles[0].styleOverride.value(QStringLiteral("weight")).toInt() == int(QFont::Normal),
                  "quick bold button turns off default bold styling");
            boldBtn->click();
            check(w.subtitles[0].styleOverride.value(QStringLiteral("weight")).toInt() == int(QFont::Bold),
                  "quick bold button writes weight override");
        }
        w.modified = false;
    }
};

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    PlayerChecks::run();
    return 0;
}

#include <QFileInfo>
#include <QDir>
#include <QScreen>
#include <QMessageBox>
#include <QPalette>
#include "srtfilehandler.h"
#include <QLineEdit>
#include <QSlider>
#include <QAudioOutput>
#include "mainwindow.h"
#include <QApplication>
#include <QMediaPlayer>
#include "videopreviewwidget.h"
#include <QVideoSink>
#include <QPointer>
#include <QVideoFrame>
#include <QTableWidget>
#include <QLabel>
#include <QPushButton>
#include <QTimer>
#include <QElapsedTimer>
#include <QThread>
#include <QUrl>
#include <QDebug>
#include <cstdlib>
static void check(bool ok, const char *message) { if (!ok) { qCritical() << message; std::exit(1); } }
static bool waitFor(const std::function<bool()> &predicate) {
    QElapsedTimer timer; timer.start();
    while (!predicate() && timer.elapsed() < 8000) { QApplication::processEvents(); QThread::msleep(10); }
    return predicate();
}
struct Week2Checks {
    static void run(const QString &videoPath) {
        SubtitleLookup index;
        QVector<SubtitleItem> cues{{1, 1000, 5000, "long"}, {2, 2000, 3000, "short"}, {3, 6000, 7000, "last"}};
        index.rebuild(cues);
        check(index.find(999) == -1 && index.find(1000) == 0 && index.find(2000) == 1, "start boundaries");
        check(index.find(3000) == 0 && index.find(5000) == -1 && index.find(7000) == -1, "overlap fallback and end-exclusive");
        check(index.find(6500) == 2 && index.find(2500) == 1 && index.find(0) == -1, "bidirectional jumps");
        MainWindow w; w.show();
        w.subtitles = cues; w.refreshTable();
        auto *table = w.findChild<QTableWidget*>("subtitleTable");
        w.syncPosition(2500);
        auto *video = w.preview;
        check(video->captions().value(0).text == "short" && w.activeRow == 1, "preview highlight");
        w.syncPosition(5500); check(video->captions().isEmpty() && w.activeRow == -1, "gap clears");
        auto *unchangedCell = table->item(0, 3);
        table->item(1, 3)->setText("edited");
        check(table->item(0, 3) == unchangedCell, "edit preserves table items"); w.syncPosition(2500);
        check(video->captions().value(0).text == "edited", "edit rebuild");
        check(!video->isWindow() && video->window() == &w, "preview is an ordinary child");
        check(video->sizePolicy().horizontalPolicy() == QSizePolicy::Ignored, "preview follows layout sizing");
        check(video->captionLayout().boxes.isEmpty(), "empty video paints no captions");
        table->setCurrentCell(1, 3); table->editItem(table->item(1, 3));
        QApplication::processEvents();
        auto *editor = table->findChild<QLineEdit*>();
        check(editor, "inline editor exists");
        w.activateWindow(); editor->setFocus(); QApplication::processEvents();
        check(editor->palette().color(QPalette::Base).lightness() < 100
            && editor->palette().color(QPalette::Text).lightness() > 180, "dark system input contrast");
        editor->setText("cursor test"); editor->setCursorPosition(3);
        w.syncPosition(6500);
        check(editor->cursorPosition() == 3 && table->currentRow() == 1 && editor->hasFocus(), "playback preserves edit cursor and focus");
        QMetaObject::invokeMethod(table->itemDelegate(), "commitData", Qt::DirectConnection, Q_ARG(QWidget*, editor));
        check(table->item(1, 3)->text() == "cursor test" && table->findChild<QLineEdit*>() == editor, "commit keeps editor alive");
        table->closePersistentEditor(table->item(1, 3));
        int frames = 0;
        w.applyVideoSource(videoPath);
        QObject::connect(video->videoSink(), &QVideoSink::videoFrameChanged,
            &w, [&](const QVideoFrame &f) { if (f.isValid()) ++frames; });
        check(waitFor([&] { return w.player->duration() > 0 && w.player->isSeekable(); }), "load local video");
        w.player->play();
        check(waitFor([&] { return w.player->position() >= 1100 && frames > 0; }), "actual decoding and playback position");
        w.player->pause(); w.seek(2500);
        check(waitFor([&] { return w.activeRow == 1 && !video->videoRect().isEmpty(); }), "paused seek sync");
        table->item(1, 3)->setText("paused edit");
        check(video->captionLayout().boxes.value(0).caption.text == "paused edit",
              "caption layout updates while playback is paused");

        w.findChild<QSlider*>("positionSlider")->setValue(1500);
        check(w.player->position() == 1500 && w.activeRow == 0, "slider seek backward");
        w.findChild<QSlider*>("volumeSlider")->setValue(25);
        check(qAbs(w.player->audioOutput()->volume() - 0.25f) < 0.001f, "volume output");
        table->cellClicked(2, 3);
        check(waitFor([&] { return w.player->position() >= 6000; }), "single click seeks");
        const qint64 before = w.player->position();
        table->cellClicked(0, 3); table->cellDoubleClicked(0, 3);
        check(!w.clickTimer->isActive() && w.player->position() == before, "double click cancels seek");
        w.findChild<QPushButton*>("stopButton")->click();
        check(waitFor([&] { return w.player->position() == 0 && w.activeRow == -1 && video->videoRect().isEmpty(); }), "stop clears at zero");
        const int previousFrames = frames;
        table->cellClicked(0, 3);
        check(waitFor([&] { return w.player->playbackState() == QMediaPlayer::PausedState && w.player->position() == 1000 && frames > previousFrames; }), "stopped click decodes target frame while paused");
        QString loadError;
        check(SrtFileHandler::load(QFileInfo(videoPath).dir().filePath("sample-baseline.srt"), w.subtitles, loadError), "load reported sample");
        w.refreshTable(); w.seek(1500);
        check(waitFor([&] { return video->captionLayout().boxes.value(0).caption.text == w.subtitles[0].text; }),
              "sample first subtitle visible");
        const QRectF fit(QPointF(), video->captionLayout().reference);
        const auto box = video->captionLayout().boxes.first().rect;
        check(fit.contains(box) && box.width() < fit.width(), "caption border follows text inside the video");
        const QString capture = qEnvironmentVariable("WEEK2_CAPTURE");
        if (!capture.isEmpty()) {
            w.activateWindow();
            QElapsedTimer delay; delay.start();
            waitFor([&] { return delay.elapsed() >= 600; });
            w.screen()->grabWindow(0, w.x(), w.y(), w.width(), w.height()).save(capture);
        }
        w.showMinimized(); QApplication::processEvents(); check(w.isMinimized() && video->window() == &w, "preview remains owned when minimized");
        w.showNormal(); QApplication::processEvents(); check(video->isVisible() && !video->captionLayout().boxes.isEmpty(), "preview restores");
        // 實際開啟格式警告及未儲存提示；自動關閉以免測試等待使用者，不寫入檔案。
        auto dismissDialog = [&](bool cancel) {
            QTimer::singleShot(100, &w, [&, cancel] {
                auto *box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                check(box, "expected modal message");
                check(video->window() == &w && !video->isWindow() && !video->windowHandle()
                      && !video->captionLayout().boxes.isEmpty(), "live captions remain clipped to the parent behind the modal");

                check(box->palette().color(QPalette::Window).lightness() < 100, "dark system dialog background");
                for (auto *text : box->findChildren<QLabel*>())
                    check(text->palette().color(QPalette::WindowText).lightness() > 180, "dark system dialog text");
                if (!capture.isEmpty()) box->grab().save(capture + (cancel ? ".unsaved.png" : ".warning.png"));
                box->done(cancel ? QMessageBox::Cancel : QMessageBox::Ok);
            });
        };
        dismissDialog(false);
        table->item(0, 2)->setText("00:00:00,500");
        check(table->item(0, 2)->text() == "00:00:03,250", "invalid edit restored");
        w.modified = true; dismissDialog(true);
        check(!w.confirmChanges(), "unsaved cancel preserves document");
        QPointer<QVideoSink> oldSink = video->videoSink();
        w.applyVideoSource(QString());
        QApplication::processEvents();
        check(video->videoRect().isEmpty() && oldSink.isNull(),
              "source change retires the previous sink and its queued frames");
        w.hide(); QApplication::processEvents(); check(!video->isVisible(), "preview hides with its parent");
        w.subtitles.clear(); w.refreshTable(); check(video->captions().isEmpty(), "deleting cues clears preview state");

        qInfo() << "PASS Week2: index, overlaps, gaps, editing, decoded frames, play/pause/seek/stop, click isolation";
    }
};
int main(int argc, char **argv) { QApplication app(argc, argv); QPalette dark; dark.setColor(QPalette::Window, QColor("#111111")); dark.setColor(QPalette::Base, QColor("#111111")); dark.setColor(QPalette::Text, Qt::white); dark.setColor(QPalette::WindowText, Qt::white); app.setPalette(dark); check(argc == 2, "video fixture argument"); Week2Checks::run(QString::fromLocal8Bit(argv[1])); }





#include <QMediaPlayer>
#include <QElapsedTimer>
#include <QThread>
#include "mainwindow.h"
#include <QApplication>
#include <QSplitter>
#include <QVideoWidget>
#include <QTableWidget>
#include <QAction>
#include <QDebug>
#include <QThread>
#include <QScrollBar>
#include <QMediaPlayer>
#include <QUrl>
#include <cstdlib>
static void check(bool ok, const char *message) {
    if (!ok) { qCritical() << message; std::exit(1); }
}
int main(int argc, char **argv) {
    QApplication app(argc, argv);
    MainWindow window;
    window.show();
    auto *split = window.findChild<QSplitter*>("editorSplitter");
    auto *video = window.findChild<QVideoWidget*>("videoWidget");
    auto *table = window.findChild<QTableWidget*>("subtitleTable");
    auto *preview = window.findChild<QWidget*>("previewPanel");
    auto *panel = window.findChild<QWidget*>("subtitlePanel");
    auto *timeline = window.findChild<QWidget*>("timelinePanel");
    check(split && video && table && preview && panel && timeline, "widgets exist");
    check(split->count() == 2 && !split->childrenCollapsible(), "splitter preserves both panels");
    for (QSize size : {QSize(1120,820), QSize(760,640), QSize(1600,900), QSize(900,1100)}) {
        window.resize(size);
        app.processEvents();
        for (double fraction : {0.6, 0.4, 0.75}) {
            split->setSizes({int(split->width()*fraction), int(split->width()*(1-fraction))});
            app.processEvents();
            check(qAbs(video->width()*9 - video->height()*16) <= 16, "16:9 preview rounding");
            check(video->aspectRatioMode() == Qt::KeepAspectRatio, "source aspect preserved");
            check(preview->mapToGlobal(QPoint(preview->width(),0)).x() <= panel->mapToGlobal(QPoint()).x(), "panels side by side");
            check(timeline->geometry().top() > split->geometry().bottom(), "timeline below both panels");
            check(timeline->width() == split->width(), "full width timeline");
            check(table->height() > panel->height()/2, "table fills right panel");
            check(video->parentWidget()->rect().contains(video->geometry()), "video fits surface");
        }
    }
    window.resize(1120,820); split->setSizes({600,400}); app.processEvents();
    const auto sizes = split->sizes();
    check(qAbs(double(sizes[0])/(sizes[0]+sizes[1])-0.6) < 0.05, "60:40 available");
    auto *fixturePlayer = window.findChild<QMediaPlayer*>("mediaPlayer");
    fixturePlayer->setSource(QUrl::fromLocalFile(QCoreApplication::applicationDirPath()+"/../tests/week2_fixture.mp4"));
    QElapsedTimer loading; loading.start();
    while ((!fixturePlayer->isSeekable() || fixturePlayer->duration()==0) && loading.elapsed()<8000) { app.processEvents(); QThread::msleep(10); }
    app.processEvents();
    check(fixturePlayer->isSeekable(), "video prerequisite loaded");
    window.findChild<QAction*>("actionAddCue")->trigger();
    check(table->columnCount()==4 && table->rowCount()==1, "existing add and columns");
    table->item(0,3)->setText(QString::fromUtf8("GUI remake 測試字幕"));
    check(table->item(0,3)->text().contains("GUI remake"), "editing retained");
    if (argc > 1 && QString::fromLocal8Bit(argv[1]) == "--screenshot") {
        table->horizontalScrollBar()->setValue(0);
        auto *player = window.findChild<QMediaPlayer*>("mediaPlayer");
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        player->setSource(QUrl::fromLocalFile(QCoreApplication::applicationDirPath() + "/../tests/week2_fixture.mp4"));
        player->play();
        for (int i=0; i<30; ++i) { app.processEvents(); QThread::msleep(30); }
        player->pause();
#endif
        app.processEvents(); QThread::msleep(300); app.processEvents();
        check(window.grab().save("gui-remake.png"), "screenshot saved");
    }
    qInfo() << "GUI layout checks passed";
    return 0;
}

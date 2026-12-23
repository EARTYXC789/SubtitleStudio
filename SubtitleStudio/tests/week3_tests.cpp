#include <QUrl>
#include "mainwindow.h"
#include "timelinewidget.h"
#include <QApplication>
#include "videopreviewwidget.h"
#include <QMediaPlayer>
#include <QTableWidget>
#include <QLabel>
#include <QTimer>
#include <QMessageBox>
#include <QLineEdit>
#include <QDialogButtonBox>
#include <QPushButton>
#include <QAction>
#include <QScrollBar>
#include <QMouseEvent>
#include <QElapsedTimer>
#include <QThread>
#include <QDebug>
#include <limits>
#include <cstdlib>
static void check(bool ok, const char *message) { if (!ok) { qCritical() << message; std::exit(1); } }
struct Week3Checks {
static void run(const QString &path) {
    MainWindow w; w.show(); QApplication::processEvents();
    auto *table = w.findChild<QTableWidget*>("subtitleTable");
    w.subtitles = {{1, 1000, 2000, "first"}, {2, 3000, 4000, "second"}}; w.refreshTable();
    QString error;
    check(!w.shiftTimes(-1500, false, error) && w.subtitles[1].startMs == 3000 && w.subtitles[0].startMs == 1000, "atomic rejection");
    table->selectRow(1);
    check(w.shiftTimes(-1000, true, error) && w.subtitles[0].startMs == 1000 && w.subtitles[1].startMs == 2000, "selected shift");
    check(w.shiftTimes(90000000, false, error) && w.subtitles[0].startMs == 90001000, "beyond 24 hours");
    check(!w.shiftTimes(std::numeric_limits<qint64>::max(), false, error), "overflow rejected");
    check(!w.shiftTimes(std::numeric_limits<qint64>::min(), false, error), "underflow rejected");
    check(w.shiftTimes(-90000000, false, error), "negative shift");
    auto warning = [&] { QTimer::singleShot(20, &w, [] { auto *box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()); check(box, "warning displayed"); box->accept(); }); };
    w.markEnd(); check(w.subtitles.size() == 2, "F2 without video is ignored");
    w.player->setSource(QUrl::fromLocalFile(path));
    QElapsedTimer timer; timer.start();
    while ((!w.player->isSeekable() || w.player->duration() == 0) && timer.elapsed() < 8000) { QApplication::processEvents(); QThread::msleep(10); }
    check(w.player->isSeekable(), "fixture loaded");
    warning(); w.markEnd(); check(w.subtitles.size() == 2, "F2 without F1");
    w.seek(1000); w.findChild<QAction*>("actionMarkStart")->trigger();
    check(w.pendingStart == 1000 && w.timingStatus->text().contains("00:00:01,000"), "F1 status");
    warning(); w.markEnd(); check(w.subtitles.size() == 2 && w.pendingStart == 1000, "equal end rejected and start retained");
    w.seek(900); warning(); w.markEnd(); check(w.subtitles.size() == 2, "earlier end rejected");
    w.seek(1500); w.findChild<QAction*>("actionMarkEnd")->trigger(); QApplication::processEvents();
    check(w.subtitles.size() == 3 && w.subtitles.last().startMs == 1000 && w.subtitles.last().endMs == 1500 && table->currentRow() == 0 && table->item(0, 0)->data(Qt::UserRole).toULongLong() == w.subtitles.last().id && table->findChild<QLineEdit*>(), "F2 adds in chronological order and opens editor");
    table->setFocus();
    w.timeline->setZoom(10); w.timeline->setDuration(100000); QApplication::processEvents();
    check(w.timeline->horizontalScrollBar()->maximum() > 0, "horizontal scrolling");
    table->selectRow(2); check(w.timeline->selected.contains(w.subtitles[1].id), "table selection updates timeline by cue ID");
    QMouseEvent click(QEvent::MouseButtonPress, QPointF(266, 45), QPointF(266, 45), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(w.timeline->viewport(), &click);
    QMouseEvent release(QEvent::MouseButtonRelease,QPointF(266,45),QPointF(266,45),Qt::LeftButton,Qt::NoButton,Qt::NoModifier);
    QApplication::sendEvent(w.timeline->viewport(), &release);
    check(table->currentRow() == 1 && w.timeline->selected.contains(w.subtitles[0].id) && w.player->position() == 1700, "actual timeline click selects and seeks");
    w.timeline->seekRequested(2500); check(w.player->position() == 2500, "timeline seeks player");
    w.syncPosition(1250); check(w.preview->captions().value(0).text == w.subtitles[2].text, "preview after creation");
    check(w.shiftTimes(5000, false, error), "shift after creation"); w.syncPosition(1250);
    check(w.preview->captions().isEmpty(), "shift refreshes preview lookup");
    w.timeline->grab().save(QCoreApplication::applicationDirPath() + "/week3-timeline.png");
    w.modified = false; w.hide();
    qInfo() << "PASS Week3: atomic shifts, scope, 24h, overflow, F1/F2 validation and editing, timeline selection/seek/scroll, preview";
}
};
int main(int argc, char **argv) { QApplication app(argc, argv); check(argc == 2, "fixture argument"); Week3Checks::run(QString::fromLocal8Bit(argv[1])); }

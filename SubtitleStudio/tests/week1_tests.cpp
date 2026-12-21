#include <QMediaPlayer>
#include <QElapsedTimer>
#include <QThread>
#include "mainwindow.h"
#include "srtfilehandler.hpp"
#include <QApplication>
#include <QAction>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QFile>
#include <QDebug>
#include <cstdlib>
static void check(bool condition, const char *message) {
    if (!condition) { qCritical() << message; std::exit(1); }
}
int main(int argc, char **argv) {
    QApplication app(argc, argv);
    QTemporaryDir dir;
    QString error;
    QVector<SubtitleItem> original{{8, 1001, 3250, QString::fromUtf8("中文 English\n第二行")}, {99, 90000000, 90002000, "Long duration"}};
    QString path = dir.filePath("roundtrip.srt");
    check(SrtFileHandler::save(path, original, error), "save");
    QVector<SubtitleItem> loaded;
    check(SrtFileHandler::load(path, loaded, error), "load");
    check(loaded.size() == 2 && loaded[0].text == original[0].text && loaded[0].startMs == 1001 && loaded[1].number == 2 && loaded[1].startMs == 90000000, "roundtrip data");
    QFile file(path); check(file.open(QIODevice::ReadOnly), "read fixture");
    QByteArray bytes = file.readAll(); file.close();
    check(file.open(QIODevice::WriteOnly | QIODevice::Truncate), "write CRLF");
    file.write(bytes.replace("\n", "\r\n")); file.close();
    check(SrtFileHandler::load(path, loaded, error) && loaded[0].text == original[0].text, "CRLF");
    check(file.open(QIODevice::WriteOnly | QIODevice::Truncate), "write invalid");
    file.write("1\n00:00:05,000 --> 00:00:01,000\nInvalid\n"); file.close();
    check(!SrtFileHandler::load(path, loaded, error) && !error.isEmpty() && loaded.size() == 2, "invalid load preserves data");
    original[0].text = "bad\n\ntext";
    check(!SrtFileHandler::save(path, original, error), "reject blank separator");
    qint64 time = 0;
    check(!SubtitleItem::parseTime("00:60:00,000", time), "invalid minute");
    check(SubtitleItem::parseTime("00:00:01.125", time) && time == 1125, "millisecond conversion");
    MainWindow window; window.show(); app.processEvents();
    auto *table = window.findChild<QTableWidget*>("subtitleTable");
    auto *add = window.findChild<QAction*>("actionAddCue");
    auto *remove = window.findChild<QAction*>("actionRemoveCue");
    check(table && add && remove, "window controls");
    auto *fixturePlayer = window.findChild<QMediaPlayer*>("mediaPlayer");
    fixturePlayer->setSource(QUrl::fromLocalFile(QCoreApplication::applicationDirPath()+"/../tests/week2_fixture.mp4"));
    QElapsedTimer loading; loading.start();
    while ((!fixturePlayer->isSeekable() || fixturePlayer->duration()==0) && loading.elapsed()<8000) { app.processEvents(); QThread::msleep(10); }
    app.processEvents();
    check(fixturePlayer->isSeekable(), "video prerequisite loaded");
    add->trigger(); add->trigger();
    check(table->rowCount() == 2, "add rows");
    table->item(0, 3)->setText(QString::fromUtf8("修改 English\n第二行"));
    check(table->item(0, 3)->text().contains("English"), "edit cell");
    table->selectRow(0); remove->trigger();
    check(table->rowCount() == 1 && table->item(0, 0)->text() == "1", "delete and renumber");
    table->selectRow(0); remove->trigger();
    check(table->rowCount() == 0, "delete final row");
    qInfo() << "PASS: UTF-8 multiline, LF/CRLF, milliseconds, invalid input, GUI add/edit/delete";
    return 0;
}

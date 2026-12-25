#include "mainwindow.h"
#include "projectfile.h"

#include <QAction>
#include <QApplication>
#include <QDebug>
#include <QElapsedTimer>
#include <QFile>
#include <QMediaPlayer>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QThread>
#include <QUrl>
#include <cstdlib>

static void check(bool condition, const char *message)
{
    if (!condition) {
        qCritical() << message;
        std::exit(1);
    }
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QTemporaryDir dir;
    QString error;

    // 1. 驗證 UTF-8 多行文字與超過 24 小時毫秒時間的 SRT 讀寫往返
    QVector<SubtitleItem> original{
        {8, 1001, 3250, QString::fromUtf8("中文 English\n第二行")},
        {99, 90000000, 90002000, QStringLiteral("Long duration")}
    };
    const QString path = dir.filePath(QStringLiteral("roundtrip.srt"));
    check(SrtFileHandler::save(path, original, error), "save");

    QVector<SubtitleItem> loaded;
    check(SrtFileHandler::load(path, loaded, error), "load");
    check(loaded.size() == 2
              && loaded[0].text == original[0].text
              && loaded[0].startMs == 1001
              && loaded[1].number == 2
              && loaded[1].startMs == 90000000,
          "roundtrip data");

    // 2. 驗證 CRLF 換行相容性與非法時間／空白分隔行的交易式拒絕
    QFile file(path);
    check(file.open(QIODevice::ReadOnly), "read fixture");
    QByteArray bytes = file.readAll();
    file.close();

    check(file.open(QIODevice::WriteOnly | QIODevice::Truncate), "write CRLF");
    file.write(bytes.replace("\n", "\r\n"));
    file.close();
    check(SrtFileHandler::load(path, loaded, error) && loaded[0].text == original[0].text, "CRLF");

    check(file.open(QIODevice::WriteOnly | QIODevice::Truncate), "write invalid");
    file.write("1\n00:00:05,000 --> 00:00:01,000\nInvalid\n");
    file.close();
    check(!SrtFileHandler::load(path, loaded, error) && !error.isEmpty() && loaded.size() == 2,
          "invalid load preserves data");

    original[0].text = QStringLiteral("bad\n\ntext");
    check(!SrtFileHandler::save(path, original, error), "reject blank separator");

    qint64 parsedTime = 0;
    check(!SubtitleItem::parseTime(QStringLiteral("00:60:00,000"), parsedTime), "invalid minute");
    check(SubtitleItem::parseTime(QStringLiteral("00:00:01.125"), parsedTime) && parsedTime == 1125,
          "millisecond conversion");

    // 3. 驗證主視窗載入影片後的新增、儲存格修改與刪除重新編號流程
    MainWindow window;
    window.show();
    app.processEvents();

    auto *table = window.findChild<QTableWidget *>(QStringLiteral("subtitleTable"));
    auto *add = window.findChild<QAction *>(QStringLiteral("actionAddCue"));
    auto *remove = window.findChild<QAction *>(QStringLiteral("actionRemoveCue"));
    check(table && add && remove, "window controls");

    auto *fixturePlayer = window.findChild<QMediaPlayer *>(QStringLiteral("mediaPlayer"));
    fixturePlayer->setSource(QUrl::fromLocalFile(QStringLiteral(TEST_DATA_DIR "/week2_fixture.mp4")));

    QElapsedTimer loading;
    loading.start();
    while ((!fixturePlayer->isSeekable() || fixturePlayer->duration() == 0) && loading.elapsed() < 8000) {
        app.processEvents();
        QThread::msleep(10);
    }
    app.processEvents();
    check(fixturePlayer->isSeekable(), "video prerequisite loaded");

    add->trigger();
    add->trigger();
    check(table->rowCount() == 2, "add rows");

    table->item(0, 3)->setText(QString::fromUtf8("修改 English\n第二行"));
    check(table->item(0, 3)->text().contains(QStringLiteral("English")), "edit cell");

    table->selectRow(0);
    remove->trigger();
    check(table->rowCount() == 1 && table->item(0, 0)->text() == QLatin1String("1"), "delete and renumber");

    table->selectRow(0);
    remove->trigger();
    check(table->rowCount() == 0, "delete final row");

    qInfo() << "PASS: UTF-8 multiline, LF/CRLF, milliseconds, invalid input, GUI add/edit/delete";
    return 0;
}

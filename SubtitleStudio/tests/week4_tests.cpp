#include "mainwindow.h"
#include "projectfile.h"
#include "videopreviewwidget.h"

#include <QAbstractButton>
#include <QApplication>
#include <QDebug>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QLabel>
#include <QMessageBox>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <cstdio>
#include <cstdlib>

static void check(bool ok, const char *what)
{
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        std::exit(1);
    }
}

static void answerDialog(int standardButton)
{
    QTimer::singleShot(20, qApp, [standardButton]() {
        auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        check(box != nullptr, "expected dialog");
        box->button(QMessageBox::StandardButton(standardButton))->click();
    });
}

struct Week4Checks {
    static void run()
    {
        QTemporaryDir dir;
        check(dir.isValid(), "temporary directory");

        const QString path = dir.filePath(QStringLiteral("test.srt"));
        QString error;
        const QVector<SubtitleItem> sentinel{{1, 0, 1000, QStringLiteral("keep")}};
        QVector<SubtitleItem> loaded = sentinel;

        const auto writeFixture = [&](const QByteArray &bytes) {
            QFile f(path);
            check(f.open(QIODevice::WriteOnly), "fixture open");
            check(f.write(bytes) == bytes.size(), "fixture write");
        };

        // 1. 驗證損毀編碼、格式錯誤與缺檔時保留既有字幕資料不遭破壞
        const QByteArray invalidInputs[]{
            QByteArray("bad"),
            QByteArray("1\n00:60:00,000 --> 00:00:02,000\nx"),
            QByteArray("1\n00:00:02,000 --> 00:00:02,000\nx"),
            QByteArray("1\n00:00:03,000 --> 00:00:02,000\nx"),
            QByteArray("1\n00:00:00,000 --> 00:00:02,000\n"),
            QByteArray("\xff\xfe")
        };
        for (const QByteArray &bytes : invalidInputs) {
            writeFixture(bytes);
            check(!SrtFileHandler::load(path, loaded, error)
                      && !error.isEmpty()
                      && loaded[0].text == QLatin1String("keep"),
                  "invalid preserves data");
        }
        check(!SrtFileHandler::load(dir.filePath(QStringLiteral("missing.srt")), loaded, error), "missing read");

        // 2. 驗證 UTF-8 BOM、多國語言符號、空檔與寫入失敗時原檔保護
        const QString unicodeText = QString::fromUtf8("中文 English 日本語 ★ <>& 😀\n第二行");
        const QByteArray validSrt = "9\n00:00:00,000 --> 00:00:02,000\n"
            + unicodeText.toUtf8()
            + "\n\n42\n00:00:03,000 --> 00:00:04,000\nlast\n";

        for (const bool crlf : {false, true}) {
            QByteArray payload = validSrt;
            if (crlf) {
                payload.replace("\n", "\r\n");
            }
            writeFixture(QByteArray::fromHex("efbbbf") + payload);
            check(SrtFileHandler::load(path, loaded, error)
                      && loaded.size() == 2
                      && loaded[0].text == unicodeText
                      && loaded[1].number == 2,
                  "BOM unicode newline numbering");
        }

        writeFixture({});
        check(SrtFileHandler::load(path, loaded, error) && loaded.isEmpty(), "empty document");

        writeFixture("original");
        QVector<SubtitleItem> invalidItems = sentinel;
        invalidItems[0].endMs = 0;
        check(!SrtFileHandler::save(path, invalidItems, error), "invalid save");

        QFile originalFile(path);
        check(originalFile.open(QIODevice::ReadOnly) && originalFile.readAll() == "original",
              "original file intact");
        originalFile.close();
        check(!SrtFileHandler::save(dir.filePath(QStringLiteral("missing/file.srt")), sentinel, error),
              "unwritable path");

        // 3. 驗證未儲存變更對話框（取消／儲存／不儲存）與多比例 Fit 排版容器
        MainWindow w;
        w.show();
        QApplication::processEvents();
        auto *table = w.findChild<QTableWidget *>(QStringLiteral("subtitleTable"));

        w.subtitles = sentinel;
        w.refreshTable();
        table->item(0, 3)->setText(QStringLiteral("changed"));
        check(w.modified, "edit dirty");

        answerDialog(QMessageBox::Cancel);
        w.newFile();
        check(w.modified && w.subtitles.size() == 1, "new cancel");

        answerDialog(QMessageBox::Cancel);
        check(!w.close(), "close cancel");

        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        QTimer::singleShot(20, qApp, []() {
            auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
            check(dialog != nullptr, "SRT file dialog");
            dialog->reject();
        });
        w.importFile();
        check(w.subtitles[0].text == QLatin1String("changed"), "import cancel");

        w.subtitles[0].text = QString::fromUtf8("長字幕 English 日本語\n第二行 English 日本語");
        w.refreshTable();
        w.syncPosition(500);
        QApplication::processEvents();

        for (const QRect &bounds : {QRect(0, 0, 320, 180), QRect(0, 0, 900, 506)}) {
            for (const QSize &source : {QSize(720, 1280), QSize(640, 480), QSize(1280, 720)}) {
                const QRect fit = AspectRatioWidget::fitRect(bounds, source);
                const SubtitleLayout layout = SubtitleRenderer::layout(
                    double(source.width()) / source.height(),
                    w.preview->subtitleStyle(),
                    w.preview->captions());
                check(bounds.contains(fit) && !layout.overflow && layout.boxes.size() == 1,
                      "portrait, 4:3 and 16:9 previews fit in logical coordinates");
                check(QRectF(QPointF(), layout.reference).contains(layout.boxes.first().rect),
                      "Unicode multiline caption is contained");
            }
        }
        check(w.preview->videoRect().isEmpty() && w.preview->captionLayout().boxes.isEmpty(),
              "no video means no painted captions");

        table->item(0, 3)->setText(QStringLiteral("changed"));
        w.currentPath = dir.filePath(QStringLiteral("saved.ssp"));
        answerDialog(QMessageBox::Save);
        check(w.confirmChanges() && !w.modified, "confirm save success");

        StudioProject saved;
        check(ProjectFile::load(w.currentPath, saved, error)
                  && saved.cues[0].text == QLatin1String("changed"),
              "saved project data");
        loaded = saved.cues;

        table->item(0, 3)->setBackground(QColor(QStringLiteral("#cfe2ff")));
        check(!w.modified, "presentation-only cell change stays clean");

        w.editCell(0, 3);
        check(!w.modified, "unchanged editor commit stays clean");

        w.newFile();
        check(w.subtitles.isEmpty() && !w.modified, "saved document new without prompt");

        w.subtitles = loaded;
        w.refreshTable();
        w.modified = true;
        w.currentPath = dir.filePath(QStringLiteral("missing/save.ssp"));
        answerDialog(QMessageBox::Ok);
        check(!w.saveFile() && w.modified && w.subtitles[0].text == QLatin1String("changed"),
              "save failure preserves dirty");

        answerDialog(QMessageBox::Discard);
        w.newFile();
        check(!w.modified && w.subtitles.isEmpty(), "discard new");

        // 4. 大規模資料（100 / 1000 / 10000 筆）查找、表格更新與播放同步壓力驗證
        for (const int n : {100, 1000, 10000}) {
            QVector<SubtitleItem> cues;
            cues.reserve(n);
            for (int i = 0; i < n; ++i) {
                cues.append({i + 1, i * 100LL, i * 100LL + 250, QStringLiteral("cue")});
            }

            SubtitleLookup lookup;
            QElapsedTimer timer;
            timer.start();
            lookup.rebuild(cues);
            const qint64 buildNs = timer.nsecsElapsed();

            timer.restart();
            for (int j = 0; j < 20000; ++j) {
                const qint64 t = (j * 7919LL) % (n * 100 + 500);
                int expected = -1;
                for (int i = qMin(n - 1, int(t / 100)); i >= 0 && i * 100LL + 250 > t; --i) {
                    expected = i;
                    break;
                }
                check(lookup.find(t) == expected, "large overlap lookup");
            }
            const qint64 queryNs = timer.nsecsElapsed();

            w.subtitles = cues;
            timer.restart();
            w.refreshTable();
            const qint64 refreshMs = timer.elapsed();
            QTableWidgetItem *cell = table->item(0, 3);

            timer.restart();
            for (int j = 0; j < 1000; ++j) {
                w.syncPosition((j * 991LL) % (n * 100));
            }
            check(table->item(0, 3) == cell, "playback table stability");

            qInfo() << "PERF" << n << "build ns" << buildNs << "20000 queries ns" << queryNs
                    << "table ms" << refreshMs << "1000 sync ms" << timer.elapsed();
            check(SrtFileHandler::save(path, cues, error)
                      && SrtFileHandler::load(path, loaded, error)
                      && loaded.size() == n,
                  "large roundtrip");
        }

        w.modified = false;
        qInfo() << "PASS Week4: malformed/UTF8/BOM/empty/atomic save/dirty dialogs/large data";
    }
};

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    qInstallMessageHandler([](QtMsgType, const QMessageLogContext &, const QString &msg) {
        std::fprintf(stderr, "%s\n", msg.toUtf8().constData());
    });
    Week4Checks::run();
    return 0;
}

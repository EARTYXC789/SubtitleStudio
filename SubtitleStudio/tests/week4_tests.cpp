#include "mainwindow.h"
#include "srtfilehandler.h"
#include <QApplication>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QFile>
#include <QFileDialog>
#include <QMessageBox>
#include <QAbstractButton>
#include <QLabel>
#include "videopreviewwidget.h"
#include "aspectratiowidget.h"
#include <QTimer>
#include <QElapsedTimer>
#include <QDebug>
#include <cstdlib>
#include <cstdio>
static void check(bool ok, const char *what) { if (!ok) { fprintf(stderr, "FAIL: %s\n", what); std::exit(1); } }
static void answer(int value) {
    QTimer::singleShot(20, qApp, [value] {
        auto *box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        check(box, "expected dialog"); box->button(QMessageBox::StandardButton(value))->click();
    });
}
struct Week4Checks {
static void run() {
    QTemporaryDir dir; check(dir.isValid(), "temporary directory");
    const QString path = dir.filePath("test.srt"); QString error;
    QVector<SubtitleItem> sentinel{{1,0,1000,"keep"}}, loaded = sentinel;
    auto write = [&](QByteArray bytes) { QFile f(path); check(f.open(QIODevice::WriteOnly), "fixture open"); check(f.write(bytes)==bytes.size(), "fixture write"); };
    for (const QByteArray bytes : {QByteArray("bad"), QByteArray("1\n00:60:00,000 --> 00:00:02,000\nx"), QByteArray("1\n00:00:02,000 --> 00:00:02,000\nx"), QByteArray("1\n00:00:03,000 --> 00:00:02,000\nx"), QByteArray("1\n00:00:00,000 --> 00:00:02,000\n"), QByteArray("\xff\xfe")}) {
        write(bytes); check(!SrtFileHandler::load(path,loaded,error) && !error.isEmpty() && loaded[0].text=="keep", "invalid preserves data");
    }
    check(!SrtFileHandler::load(dir.filePath("missing.srt"),loaded,error), "missing read");
    const QString text = QString::fromUtf8("中文 English 日本語 ★ <>& 😀\n第二行");
    QByteArray valid = "9\n00:00:00,000 --> 00:00:02,000\n" + text.toUtf8() + "\n\n42\n00:00:03,000 --> 00:00:04,000\nlast\n";
    for (bool crlf : {false,true}) { QByteArray b=valid; if(crlf)b.replace("\n","\r\n"); write(QByteArray::fromHex("efbbbf")+b); check(SrtFileHandler::load(path,loaded,error)&&loaded.size()==2&&loaded[0].text==text&&loaded[1].number==2,"BOM unicode newline numbering"); }
    write({}); check(SrtFileHandler::load(path,loaded,error)&&loaded.isEmpty(),"empty document");
    write("original"); auto invalid=sentinel; invalid[0].endMs=0;
    check(!SrtFileHandler::save(path,invalid,error),"invalid save");
    QFile f(path); check(f.open(QIODevice::ReadOnly)&&f.readAll()=="original","original file intact"); f.close();
    check(!SrtFileHandler::save(dir.filePath("missing/file.srt"),sentinel,error),"unwritable path");
    MainWindow w; w.show(); QApplication::processEvents(); auto *table=w.findChild<QTableWidget*>("subtitleTable");
    w.subtitles=sentinel; w.refreshTable(); table->item(0,3)->setText("changed"); check(w.modified,"edit dirty");
    answer(QMessageBox::Cancel); w.newFile(); check(w.modified&&w.subtitles.size()==1,"new cancel");
    answer(QMessageBox::Cancel); check(!w.close(),"close cancel");
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs); QTimer::singleShot(20, qApp, [] {auto *dialog=qobject_cast<QFileDialog*>(QApplication::activeModalWidget());check(dialog,"SRT file dialog");dialog->reject();}); w.importFile(); check(w.subtitles[0].text=="changed","import cancel");
    w.subtitles[0].text = QString::fromUtf8("長字幕 English 日本語\n第二行 English 日本語");
    w.refreshTable(); w.syncPosition(500); QApplication::processEvents();
    for (const auto &bounds : {QRect(0, 0, 320, 180), QRect(0, 0, 900, 506)}) {
        for (const auto &source : {QSize(720, 1280), QSize(640, 480), QSize(1280, 720)}) {
            const auto fit = AspectRatioWidget::fitRect(bounds, source);
            const auto layout = SubtitleRenderer::layout(double(source.width()) / source.height(),
                                                         w.preview->subtitleStyle(), w.preview->captions());
            check(bounds.contains(fit) && !layout.overflow && layout.boxes.size() == 1,
                  "portrait, 4:3 and 16:9 previews fit in logical coordinates");
            check(QRectF(QPointF(),layout.reference).contains(layout.boxes.first().rect), "Unicode multiline caption is contained");
        }
    }
    check(w.preview->videoRect().isEmpty() && w.preview->captionLayout().boxes.isEmpty(),
          "no video means no painted captions");
    table->item(0,3)->setText("changed");
    w.currentPath=dir.filePath("saved.ssp"); answer(QMessageBox::Save); check(w.confirmChanges()&&!w.modified,"confirm save success");
    StudioProject saved;check(ProjectFile::load(w.currentPath,saved,error)&&saved.cues[0].text=="changed","saved project data");loaded=saved.cues;
    table->item(0,3)->setBackground(QColor("#cfe2ff"));
    check(!w.modified, "presentation-only cell change stays clean");
    w.editCell(0,3);
    check(!w.modified, "unchanged editor commit stays clean");
    w.newFile();
    check(w.subtitles.isEmpty() && !w.modified, "saved document new without prompt");
    w.subtitles=loaded; w.refreshTable();
    w.modified=true; w.currentPath=dir.filePath("missing/save.ssp"); answer(QMessageBox::Ok); check(!w.saveFile()&&w.modified&&w.subtitles[0].text=="changed","save failure preserves dirty");
    answer(QMessageBox::Discard); w.newFile(); check(!w.modified&&w.subtitles.isEmpty(),"discard new");
    for(int n : {100,1000,10000}) {
        QVector<SubtitleItem> cues; for(int i=0;i<n;++i)cues.append({i+1,i*100LL,i*100LL+250,"cue"});
        SubtitleLookup lookup; QElapsedTimer timer; timer.start(); lookup.rebuild(cues); qint64 build=timer.nsecsElapsed();
        timer.restart();
        for(int j=0;j<20000;++j) { qint64 t=(j*7919LL)%(n*100+500); int expected=-1; for(int i=qMin(n-1,int(t/100));i>=0&&i*100LL+250>t;--i) {expected=i;break;} check(lookup.find(t)==expected,"large overlap lookup"); }
        qint64 query=timer.nsecsElapsed();
        w.subtitles=cues; timer.restart();w.refreshTable();qint64 refresh=timer.elapsed();auto *cell=table->item(0,3);
        timer.restart();for(int j=0;j<1000;++j)w.syncPosition(j*991LL%(n*100));
        check(table->item(0,3)==cell,"playback table stability");
        qInstallMessageHandler([](QtMsgType, const QMessageLogContext &, const QString &msg) { fprintf(stderr, "%s\n", msg.toUtf8().constData()); });
        qInfo()<<"PERF"<<n<<"build ns"<<build<<"20000 queries ns"<<query<<"table ms"<<refresh<<"1000 sync ms"<<timer.elapsed();
        check(SrtFileHandler::save(path,cues,error)&&SrtFileHandler::load(path,loaded,error)&&loaded.size()==n,"large roundtrip");
    }
    w.modified=false;
    qInfo()<<"PASS Week4: malformed/UTF8/BOM/empty/atomic save/dirty dialogs/large data";
}
};
int main(int argc,char **argv) { QApplication app(argc,argv); qInstallMessageHandler([](QtMsgType, const QMessageLogContext &, const QString &msg) { fprintf(stderr, "%s\n", msg.toUtf8().constData()); }); Week4Checks::run(); }

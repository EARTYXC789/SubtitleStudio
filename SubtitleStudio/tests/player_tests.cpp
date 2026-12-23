#include <QUrl>
#include "videoexporter.h"
#include "mainwindow.h"
#include "videopreviewwidget.h"
#include "timelinewidget.h"
#include <QApplication>
#include <QMediaPlayer>
#include <QAction>
#include <QPushButton>
#include <QSlider>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QScrollBar>
#include <QElapsedTimer>
#include <QThread>
#include <QDebug>
#include <QClipboard>
#include <QMimeData>
#include <QToolButton>
#include <QTableWidget>
#include <QLineEdit>
#include <cstdlib>
static void check(bool ok,const char *why) { if(!ok) { qCritical()<<why; std::exit(1); } }
static bool waitFor(const std::function<bool()> &f) { QElapsedTimer t;t.start();while(!f()&&t.elapsed()<8000){QApplication::processEvents();QThread::msleep(10);}return f(); }
struct PlayerChecks {
static void run() {
 for (QSize source : {QSize(1920,1080),QSize(1080,1920),QSize(640,480),QSize(2520,1080)}) {
    QRect container(10,20,640,360); auto r=AspectRatioWidget::fitRect(container,source);
    check(container.contains(r),"Fit contains full source");
    check(qAbs(r.width()*double(source.height())/source.width()-r.height())<1.1,"Fit aspect preserved");
    check(qAbs(r.center().x()-container.center().x())<=1&&qAbs(r.center().y()-container.center().y())<=1,"Fit centered");
 }
 MainWindow w;w.show();QApplication::processEvents();
 auto *exportAction=w.findChild<QAction*>("actionExportVideo");
 check(exportAction && !exportAction->isEnabled(),"no video export disabled");
 w.exportVideo();check(!w.exporter->busy(),"direct export guarded without video");
 auto *add=w.findChild<QAction*>("actionAddCue");
 check(!add->isEnabled(),"empty add disabled");
 for(int key : {Qt::Key_F1,Qt::Key_F2}) {
    QKeyEvent press(QEvent::KeyPress,key,Qt::NoModifier), release(QEvent::KeyRelease,key,Qt::NoModifier);
    QApplication::sendEvent(&w,&press); QApplication::sendEvent(&w,&release);
 }
 check(!w.findChild<QAction*>("actionMarkStart")->isEnabled()&&!w.findChild<QAction*>("actionMarkEnd")->isEnabled(),"no video shortcuts disabled");
 add->trigger();w.addSubtitle();w.markStart();w.markEnd();w.seek(1000);
 check(w.subtitles.isEmpty()&&w.pendingStart<0,"no media guards including direct calls");
 auto *mime = new QMimeData;
 mime->setData("application/x-subtitlestudio-cues+json",
    R"({"version":1,"cues":[{"start":0,"end":500,"lane":0,"text":"one"},{"start":100,"end":700,"lane":1,"text":"two"}]})");
 QApplication::clipboard()->setMimeData(mime);
 w.refreshClipboard();
 w.addTrack();
 w.history->setClean();
 auto *paste=w.findChild<QAction*>("actionPasteCues");
 const auto nextId=w.nextCueId;
 const auto editIndex=w.history->index();
 const auto editCount=w.history->count();
 check(!paste->isEnabled()&&w.clipboardItems.size()==2,"no media disables a valid multi-track clipboard");
 paste->trigger();
 w.pasteSubtitles(0,1);
 w.addSubtitleAt(0,1);
 check(!w.insertCue({1,0,100,"blocked",1}),"internal insertion rejects missing video");
 w.toggleFullscreen();
 check(!w.fullscreenWindow&&!w.findChild<QToolButton*>("fullscreenButton")->isEnabled(),
       "no media disables fullscreen");
 check(w.subtitles.isEmpty()&&w.nextCueId==nextId&&w.history->index()==editIndex
       &&w.history->count()==editCount&&!w.modified,"no-media operations preserve allocator and history");
 for(auto name:{"actionOpen","actionImport","actionSave"})check(w.findChild<QAction*>(name)->isEnabled(),"independent operations retained");
 auto *table=w.findChild<QTableWidget*>("subtitleTable");
 w.subtitles={{1,0,500,"offline copy",1}};
 w.refreshTable();table->selectRow(0);w.updateState();
 auto *cut=w.findChild<QAction*>("actionCutCues");
 check(!cut->isEnabled()&&w.findChild<QAction*>("actionCopyCues")->isEnabled(),"offline copy allowed, cut disabled");
 w.copySubtitles(false);
 check(QApplication::clipboard()->text()=="offline copy","offline pure copy");
 const auto offlineId=w.subtitles[0].id;const auto offlineNext=w.nextCueId;
 const auto offlineIndex=w.history->index();const auto offlineCount=w.history->count();
 const bool offlineDirty=w.modified;
 cut->trigger();w.copySubtitles(true);
 check(w.subtitles.size()==1&&w.subtitles[0].id==offlineId&&w.nextCueId==offlineNext
       &&w.history->index()==offlineIndex&&w.history->count()==offlineCount&&w.modified==offlineDirty,
       "offline cut preserves IDs history and dirty state");
 QLineEdit native(&w);native.setText("native cut");native.selectAll();
 QKeyEvent overrideCut(QEvent::ShortcutOverride,Qt::Key_X,Qt::ControlModifier);
 QApplication::sendEvent(&native,&overrideCut);
 QKeyEvent nativeCut(QEvent::KeyPress,Qt::Key_X,Qt::ControlModifier);
 QApplication::sendEvent(&native,&nativeCut);
 check(overrideCut.isAccepted()&&native.text().isEmpty()&&w.subtitles.size()==1
       &&w.history->index()==offlineIndex,"native Ctrl X leaves document intact");
 w.subtitles.clear();w.nextCueId=nextId;w.refreshTable();
 QApplication::clipboard()->setMimeData(new QMimeData);
 auto *restoreMime=new QMimeData;
 restoreMime->setData("application/x-subtitlestudio-cues+json",
    R"({"version":1,"cues":[{"start":0,"end":500,"lane":0,"text":"one"},{"start":100,"end":700,"lane":1,"text":"two"}]})");
 QApplication::clipboard()->setMimeData(restoreMime);
 auto fixture=QUrl::fromLocalFile(QStringLiteral(TEST_DATA_DIR "/week2_fixture.mp4"));
 w.player->setSource(fixture);
 check(!add->isEnabled(),"loading disabled");
 check(waitFor([&]{return add->isEnabled()&&w.player->isSeekable();}),"loaded enables");
 check(paste->isEnabled(),"loading a valid video immediately enables paste");
 w.pasteSubtitles(0,w.tracks.last().id);
 w.pasteSubtitles(w.player->duration()-600,1);
 check(w.subtitles.isEmpty()&&w.nextCueId==nextId&&w.history->index()==editIndex
       &&w.history->count()==editCount&&!w.modified,"batch rejection is atomic for track and time bounds");
 w.pasteSubtitles(0,1);
 check(w.subtitles.size()==2&&w.subtitles[0].id==nextId&&w.subtitles[1].id==nextId+1
       &&w.history->index()==editIndex+1,"successful batch allocates both IDs in one command");
 w.history->setClean();table->selectRow(0);w.updateState();
 check(cut->isEnabled(),"valid media restores cut");
 const auto cutId=w.subtitles[0].id;const auto allocator=w.nextCueId;
 w.copySubtitles(true);check(w.subtitles.size()==1&&w.modified,"cut deletes after verified clipboard write");
 w.history->undo();check(w.subtitles.size()==2&&w.subtitles[0].id==cutId&&!w.modified,"cut undo restores ID and clean state");
 w.history->redo();check(w.subtitles.size()==1&&w.modified&&w.nextCueId==allocator,"cut redo preserves allocator");
 w.history->undo();w.history->undo();
 w.player->play();check(waitFor([&]{return w.player->position()>100;}),"playing");
 w.player->pause();check(add->isEnabled(),"paused enabled");
 auto *tl=w.timeline;tl->setZoom(10);tl->setDuration(100000);tl->setPosition(0);
 int count=0;qint64 final=-1;
 QObject::connect(tl,&TimelineWidget::seekRequested,&w,[&](qint64 t){++count;final=t;});
 auto event=[&](QEvent::Type type,int x,Qt::MouseButton button,Qt::MouseButtons buttons){QMouseEvent e(type,QPointF(x+TimelineWidget::labelWidth,5),QPointF(x+TimelineWidget::labelWidth,5),button,buttons,Qt::NoModifier);QApplication::sendEvent(tl->viewport(),&e);};
 event(QEvent::MouseButtonPress,0,Qt::LeftButton,Qt::LeftButton);
 for(int x=10;x<=200;x+=10)event(QEvent::MouseMove,x,Qt::NoButton,Qt::LeftButton);
 check(count<=2,"scrub seek throttled");
 check(waitFor([&]{return final==2000;}),"stationary held playhead delivers last seek before release");
 event(QEvent::MouseButtonRelease,201,Qt::LeftButton,Qt::NoButton);
 check(final==2010&&w.player->position()==2010,"release exact seek");
 tl->setAutoFollow(true);tl->setPosition(50000);
 check(tl->horizontalScrollBar()->value()==5000,"follow aligns absolute position");
 tl->horizontalScrollBar()->setValue(100);tl->setPosition(51000);
 check(tl->horizontalScrollBar()->value()==100,"manual scrolling suppresses follow");
 tl->setAutoFollow(true);tl->setPosition(100000);
 check(tl->horizontalScrollBar()->value()==tl->horizontalScrollBar()->maximum(),"end clamps scroll");
 w.seek(-500);check(w.player->position()==0,"negative seek clamps");
 w.seek(999999);check(w.player->position()==w.player->duration(),"end seek clamps");
 w.seek(7900);w.player->play();
 check(waitFor([&]{return w.player->mediaStatus()==QMediaPlayer::EndOfMedia;}),"actual playback end");
 check(add->isEnabled()&&w.findChild<QSlider*>("positionSlider")->isEnabled(),"end permits replay and seek");
 w.player->setSource(QUrl::fromLocalFile(QCoreApplication::applicationDirPath()+"/missing.mp4"));
 check(!add->isEnabled(),"switch immediately disables");
 check(waitFor([&]{return w.player->mediaStatus()==QMediaPlayer::InvalidMedia;}),"invalid media reported");
 check(!add->isEnabled()&&!w.findChild<QSlider*>("positionSlider")->isEnabled(),"error disables operations");
 check(!paste->isEnabled(),"invalid media disables paste again");
 w.player->setSource(fixture);check(waitFor([&]{return add->isEnabled();}),"recovery loads");
 w.modified=false;
}
};
int main(int argc,char **argv){QApplication app(argc,argv);PlayerChecks::run();}

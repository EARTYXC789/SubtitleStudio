#include "mainwindow.h"
#include "aspectratiowidget.h"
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
 auto *add=w.findChild<QAction*>("actionAddCue");
 check(!add->isEnabled(),"empty add disabled");
 for(int key : {Qt::Key_F1,Qt::Key_F2}) {
    QKeyEvent press(QEvent::KeyPress,key,Qt::NoModifier), release(QEvent::KeyRelease,key,Qt::NoModifier);
    QApplication::sendEvent(&w,&press); QApplication::sendEvent(&w,&release);
 }
 check(!w.findChild<QAction*>("actionMarkStart")->isEnabled()&&!w.findChild<QAction*>("actionMarkEnd")->isEnabled(),"no video shortcuts disabled");
 add->trigger();w.addSubtitle();w.markStart();w.markEnd();w.seek(1000);
 check(w.subtitles.isEmpty()&&w.pendingStart<0,"no media guards including direct calls");
 for(auto name:{"actionOpen","actionImport","actionSave"})check(w.findChild<QAction*>(name)->isEnabled(),"independent operations retained");
 auto fixture=QUrl::fromLocalFile(QStringLiteral(TEST_DATA_DIR "/week2_fixture.mp4"));
 w.player->setSource(fixture);
 check(!add->isEnabled(),"loading disabled");
 check(waitFor([&]{return add->isEnabled()&&w.player->isSeekable();}),"loaded enables");
 w.player->play();check(waitFor([&]{return w.player->position()>100;}),"playing");
 w.player->pause();check(add->isEnabled(),"paused enabled");
 auto *tl=w.timeline;tl->setZoom(10);tl->setDuration(100000);tl->setPosition(0);
 int count=0;qint64 final=-1;
 QObject::connect(tl,&TimelineWidget::seekRequested,&w,[&](qint64 t){++count;final=t;});
 auto event=[&](QEvent::Type type,int x,Qt::MouseButton button,Qt::MouseButtons buttons){QMouseEvent e(type,QPointF(x+TimelineWidget::labelWidth,5),QPointF(x+TimelineWidget::labelWidth,5),button,buttons,Qt::NoModifier);QApplication::sendEvent(tl->viewport(),&e);};
 event(QEvent::MouseButtonPress,0,Qt::LeftButton,Qt::LeftButton);
 for(int x=10;x<=200;x+=10)event(QEvent::MouseMove,x,Qt::NoButton,Qt::LeftButton);
 check(count<=2,"scrub seek throttled");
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
 w.player->setSource(fixture);check(waitFor([&]{return add->isEnabled();}),"recovery loads");
 w.modified=false;
}
};
int main(int argc,char **argv){QApplication app(argc,argv);PlayerChecks::run();}

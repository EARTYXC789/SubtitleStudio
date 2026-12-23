#include <QJsonObject>
#include <QJsonDocument>
#include "mainwindow.h"
#include "timelinewidget.h"
#include "videopreviewwidget.h"
#include "srtfilehandler.h"
#include "subtitlemodel.h"
#include <QApplication>
#include <QTableWidget>
#include <QComboBox>
#include <QMediaPlayer>
#include <QLineEdit>
#include <QAction>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QTemporaryDir>
#include <QFile>
#include <QElapsedTimer>
#include <QThread>
#include <QCheckBox>
#include <QMessageBox>
#include <QTimer>
#include <cstdio>
#include <cstdlib>
static void check(bool value,const char *message){if(!value){QFile diagnostic(QCoreApplication::applicationDirPath()+"/undo-failure.txt");if(diagnostic.open(QIODevice::WriteOnly))diagnostic.write(message);std::fprintf(stderr,"FAIL %s\n",message);std::exit(1);}}
struct UndoChecks {
static void run(){
 MainWindow w;w.show();QApplication::processEvents();auto *table=w.findChild<QTableWidget*>("subtitleTable");
 QTemporaryDir dir;QString error;
 check(w.history->undoLimit()==200&&!w.findChild<QAction*>("actionUndo")->isEnabled(),"history starts empty with limit");
 check(w.findChild<QAction*>("actionOpenProject")->shortcut()==QKeySequence::Open
    && w.findChild<QAction*>("actionSave")->shortcut()==QKeySequence::Save
    && w.findChild<QAction*>("actionSaveAs")->shortcut()==QKeySequence::SaveAs,"project shortcuts");
 check(w.findChild<QAction*>("actionRedo")->shortcuts().contains(QKeySequence(Qt::CTRL|Qt::SHIFT|Qt::Key_Z))
    &&w.findChild<QAction*>("actionRedo")->shortcuts().contains(QKeySequence(Qt::CTRL|Qt::Key_Y)),"both redo shortcuts");
 auto reset=[&]{w.modified=false;w.newFile();};
 auto importCue=[&](const SubtitleItem &value) {
    const QString path=dir.filePath("single-cue.srt");
    check(SrtFileHandler::save(path,{value},error)&&w.importSrtFrom(path,false,error),
          "offline insertion through SRT import");
 };
 auto cue=[&](quint64 id)->SubtitleItem {for(const auto &c:w.subtitles)if(c.id==id)return c;check(false,"stable ID exists");return {};};
 importCue({1,100,1100,"one",1});const auto first=w.subtitles[0].id;
 check(w.modified&&w.history->count()==1,"insert command dirty");w.history->undo();check(w.subtitles.isEmpty()&&!w.modified,"undo insertion returns clean");
 w.history->redo();check(cue(first).text=="one"&&w.modified,"redo stable identity");
 check(w.saveProjectTo(dir.filePath("project.ssp"),error)&&!w.modified,"project save marks clean");
 w.projectName="Custom project name";check(w.saveProjectTo(dir.filePath("renamed-file.ssp"),error),"Save As with independent project name");
 StudioProject named;check(ProjectFile::load(w.currentPath,named,error)&&named.name=="Custom project name","save preserves project name independently of filename");
 table->setCurrentCell(0,3);
 table->selectRow(0);
 auto *textCell=table->item(0,3);
 auto selectionPreserved=[&] {
    const auto selected=table->selectionModel()->selectedRows();
    return table->item(0,3)==textCell && table->currentRow()==0
        && selected.size()==1 && selected.first().row()==0;
 };
 table->item(0,3)->setText("edited");check(w.history->count()==2&&cue(first).text=="edited"&&selectionPreserved(),"local text edit");
 w.history->undo();check(cue(first).text=="one"&&!w.modified&&!w.isWindowModified(),"undo back to saved state");
 check(selectionPreserved()&&table->item(0,3)->text()=="one","text undo keeps selection and updates cell");
 w.history->redo();check(w.modified&&w.isWindowModified()&&selectionPreserved()&&table->item(0,3)->text()=="edited","text redo keeps selection and updates cell");
 w.history->undo();table->item(0,3)->setText("branch");check(!w.history->canRedo(),"new edit clears redo branch");
 const int count=w.history->count();table->item(0,3)->setText("branch");check(w.history->count()==count,"no-op no command");
 check(w.commitCueEdit(0,200,1200,1)&&selectionPreserved(),"local time edit");w.history->undo();check(cue(first).startMs==100&&cue(first).endMs==1100&&selectionPreserved(),"time undo");w.history->redo();check(cue(first).startMs==200&&selectionPreserved(),"time redo");
 const auto chosen=w.trackSelector->currentData().toULongLong();w.addTrack();const auto second=w.tracks.last().id;
 check(w.trackSelector->currentData().toULongLong()==chosen,"add retains editing track");w.history->undo();check(w.tracks.size()==1,"add track undo");w.history->redo();check(w.tracks.last().id==second,"add track redo identity");
 check(w.renameTrack(second,"Translated"),"rename track");w.history->undo();check(w.tracks.last().name!="Translated","rename undo");w.history->redo();check(w.tracks.last().name=="Translated","rename redo");
 w.trackSelector->setCurrentIndex(1);check(w.moveTrack(second,-1),"reorder track");check(w.trackSelector->currentData().toULongLong()==second,"reorder selection stable");w.history->undo();check(w.tracks[1].id==second,"reorder undo");w.history->redo();check(w.tracks[0].id==second,"reorder redo");
 check(w.commitCueEdit(0,200,1200,second),"cross track edit");w.history->undo();check(cue(first).trackId==1,"cross track undo");w.history->redo();
 int beforeDelete=w.history->count();check(w.deleteTrack(second)&&w.history->count()==beforeDelete+1&&cue(first).trackId==1,"atomic delete track reassign");
 w.history->undo();check(w.tracks[0].id==second&&cue(first).trackId==second&&w.trackSelector->currentData().toULongLong()==second,"delete track undo restores order assignments and selection");w.history->redo();check(w.tracks.size()==1,"delete track redo");
 importCue({2,2000,3000,"two",1});const auto secondCue=w.subtitles.last().id;
 const int beforeShift=w.history->count();check(w.shiftTimes(100,false,error)&&w.history->count()==beforeShift+1,"batch shift one command");
 w.history->undo();check(cue(first).startMs==200&&cue(secondCue).startMs==2000,"batch shift undo");w.history->redo();check(cue(first).startMs==300&&cue(secondCue).startMs==2100,"batch shift redo");
 check(!w.shiftTimes(-400,false,error)&&w.history->count()==beforeShift+1,"invalid shift no history");
 table->selectAll();const int beforeRemoval=w.history->count();w.removeSubtitle();check(w.subtitles.isEmpty()&&w.history->count()==beforeRemoval+1,"batch removal one command");
 w.history->undo();check(w.subtitles.size()==2&&w.subtitles[0].id==first&&w.subtitles[1].id==secondCue,"batch removal undo order and identity");w.history->redo();check(w.subtitles.isEmpty(),"batch removal redo");w.history->undo();
 QVector<SubtitleItem> imported{{1,9000,10000,QString::fromUtf8("中文\nEnglish"),1}};
 const QString srt=dir.filePath("import.srt");check(SrtFileHandler::save(srt,imported,error),"SRT fixture");
 check(w.importSrtFrom(srt,false,error)&&w.subtitles.size()==3,"merge SRT");const auto importedId=w.subtitles.last().id;
 w.history->undo();check(w.subtitles.size()==2,"merge undo");w.history->redo();check(w.subtitles.last().id==importedId,"merge redo identity");
 check(w.importSrtFrom(srt,true,error)&&w.subtitles.size()==1,"replace SRT");w.history->undo();check(w.subtitles.size()==3,"replace undo all cues");w.history->redo();check(w.subtitles.size()==1,"replace redo");
 auto originalPath=w.currentPath;int index=w.history->index();check(w.exportSrtTo(dir.filePath("export.srt"),error)&&w.currentPath==originalPath&&w.history->index()==index&&w.modified,"export independent dirty");
 const auto snapshot=w.projectData();const int oldCount=w.history->count();
 check(!w.loadProjectFrom(dir.filePath("missing.ssp"),error)&&w.subtitles[0].text==snapshot.cues[0].text&&w.currentPath==originalPath&&w.modified&&w.history->count()==oldCount,"failed load preserves model path dirty history");
 auto invalid=QJsonDocument::fromJson(ProjectFile::encode(snapshot,dir.filePath("future.ssp"))).object();invalid["schemaVersion"]=99;
 QFile future(dir.filePath("future.ssp"));check(future.open(QIODevice::WriteOnly),"future fixture");future.write(QJsonDocument(invalid).toJson());future.close();
 check(!w.loadProjectFrom(future.fileName(),error)&&w.subtitles[0].id==snapshot.cues[0].id&&w.history->count()==oldCount&&w.modified,"unsupported project preserves live document and history");
 check(!w.saveProjectTo(dir.filePath("absent/save.ssp"),error)&&w.currentPath==originalPath&&w.modified&&w.history->count()==oldCount,"failed save preserves clean state and path");
 w.relinkVideo(dir.filePath("missing.mp4"));check(w.modified&&w.videoPath.endsWith("missing.mp4")&&w.subtitles.size()==1,"missing media relink keeps cues");w.history->undo();check(w.videoPath.isEmpty(),"relink undo");w.history->redo();
 check(w.saveProjectTo(dir.filePath("missing-media.ssp"),error),"save missing-media project");
 importCue({2,100,200,"temporary",1});check(w.loadProjectFrom(dir.filePath("missing-media.ssp"),error)&&w.subtitles.size()==1&&w.history->count()==0&&!w.modified&&!w.videoReady(),"open replaces document and clears history retains missing media cues");
 check(w.exportSrtTo(dir.filePath("clean-export.srt"),error)&&!w.modified&&w.history->isClean(),"SRT export preserves clean state");
 const auto restoredId=w.subtitles[0].id;importCue({2,1,2,"new after load",1});check(w.subtitles.last().id!=restoredId,"allocator resumes beyond loaded IDs");w.history->undo();
 w.findChild<QComboBox*>("timelineZoom")->setCurrentIndex(2);
 w.findChild<QCheckBox*>("snapping")->setChecked(false);w.findChild<QCheckBox*>("autoFollow")->setChecked(false);
 check(!w.modified,"view options stay clean");check(w.saveProjectTo(dir.filePath("view.ssp"),error),"save view state");
 w.findChild<QComboBox*>("timelineZoom")->setCurrentIndex(0);w.findChild<QCheckBox*>("snapping")->setChecked(true);
 check(w.loadProjectFrom(dir.filePath("view.ssp"),error)&&w.timeline->zoomValue()==200&&!w.timeline->snappingEnabled()&&!w.timeline->autoFollowEnabled(),"view options restored");
 reset();check(w.history->count()==0&&w.subtitles.isEmpty()&&w.videoPath.isEmpty(),"new clears media and history");
 const auto initialStyle=w.projectStyle;
 auto editedStyle=initialStyle;editedStyle.size=initialStyle.size==63?64:63;
 w.changeSubtitleStyle(editedStyle);
 check(w.modified&&w.history->count()==1&&w.preview->subtitleStyle()==editedStyle,"style changes are undoable and repaint");
 w.changeSubtitleStyle(editedStyle);
 check(w.history->count()==1,"unchanged style adds no command");
 w.history->undo();check(!w.modified&&w.projectStyle==initialStyle,"style undo reaches clean state");
 w.history->redo();check(w.modified&&w.projectStyle==editedStyle,"style redo restores value");
 const auto styledPath=dir.filePath("styled.ssp");
 check(w.saveProjectTo(styledPath,error),"save styled project");
 reset();
 check(w.projectStyle==initialStyle&&w.loadProjectFrom(styledPath,error)
       && w.preview->subtitleStyle()==editedStyle&&w.history->count()==0&&!w.modified,"saved style overrides new project defaults");
 reset();
 for(int i=0;i<205;++i)importCue({i+1,i*100LL,i*100LL+50,"capacity",1});
 check(w.history->count()==200,"history capacity enforced");for(int i=0;i<200;++i)w.history->undo();check(w.subtitles.size()==5,"evicted history leaves correct base state");
 for(int i=0;i<200;++i)w.history->redo();check(w.subtitles.size()==205,"capacity redo");
 reset();w.relinkVideo(QStringLiteral(TEST_DATA_DIR "/week2_fixture.mp4"));
 QElapsedTimer wait;wait.start();while((!w.videoReady()||!w.player->isSeekable())&&wait.elapsed()<8000){QApplication::processEvents();QThread::msleep(10);}check(w.videoReady(),"fixture ready");
 w.seek(1000);w.markStart();w.seek(2000);w.markEnd();
 check(w.subtitles.size()==1,"F1/F2 creates");auto *editor=table->findChild<QLineEdit*>();if(editor){QKeyEvent close(QEvent::KeyPress,Qt::Key_Escape,Qt::NoModifier);QApplication::sendEvent(editor,&close);QApplication::processEvents();}w.history->undo();check(w.subtitles.isEmpty(),"F1/F2 undo");w.history->redo();check(w.subtitles.size()==1,"F1/F2 redo");
 auto *t=w.timeline;t->setZoom(10);t->setSnapping(false);w.seek(0);t->setPosition(0);
 auto mouse=[&](QEvent::Type type,QPoint p){QMouseEvent e(type,QPointF(p),QPointF(p),type==QEvent::MouseMove?Qt::NoButton:Qt::LeftButton,type==QEvent::MouseButtonRelease?Qt::NoButton:Qt::LeftButton,Qt::NoModifier);QApplication::sendEvent(t->viewport(),&e);};
 QPoint from(246,48); // inside [1000,2000] at 10 ms/px, away from both edges
 int beforeDrag=w.history->count();mouse(QEvent::MouseButtonPress,from);for(int dx=12;dx<40;++dx)mouse(QEvent::MouseMove,from+QPoint(dx,0));mouse(QEvent::MouseButtonRelease,from+QPoint(40,0));
 check(w.history->count()==beforeDrag+1&&w.subtitles[0].startMs==1400,"many drag events create one command");w.history->undo();check(w.subtitles[0].startMs==1000,"drag undo exact");w.history->redo();check(w.subtitles[0].startMs==1400,"drag redo exact");
 int gestureIndex=w.history->index();
 mouse(QEvent::MouseButtonPress,QPoint(237,48));mouse(QEvent::MouseMove,QPoint(257,48));mouse(QEvent::MouseButtonRelease,QPoint(257,48));
 check(w.history->index()==gestureIndex+1&&w.subtitles[0].startMs==1600&&w.subtitles[0].endMs==2400,"left trim gesture is one command");
 w.history->undo();check(w.subtitles[0].startMs==1400,"left trim undo");w.history->redo();check(w.subtitles[0].startMs==1600,"left trim redo");w.history->undo();
 mouse(QEvent::MouseButtonPress,QPoint(334,48));mouse(QEvent::MouseMove,QPoint(354,48));mouse(QEvent::MouseButtonRelease,QPoint(354,48));
 check(w.history->index()==gestureIndex+1&&w.subtitles[0].endMs==2600,"right trim gesture is one command");
 w.history->undo();check(w.subtitles[0].endMs==2400,"right trim undo");w.history->redo();check(w.subtitles[0].endMs==2600,"right trim redo");w.history->undo();
 w.addTrack();const auto gestureTrack=w.tracks.last().id;gestureIndex=w.history->index();
 mouse(QEvent::MouseButtonPress,QPoint(286,48));mouse(QEvent::MouseMove,QPoint(286,82));mouse(QEvent::MouseButtonRelease,QPoint(286,82));
 check(w.history->index()==gestureIndex+1&&w.subtitles[0].trackId==gestureTrack&&w.subtitles[0].startMs==1400&&w.subtitles[0].endMs==2400,"vertical drag gesture is one command and preserves times");
 w.history->undo();check(w.subtitles[0].trackId==1,"vertical gesture undo");w.history->redo();check(w.subtitles[0].trackId==gestureTrack,"vertical gesture redo");w.history->undo();
 from+=QPoint(40,0);beforeDrag=w.history->count();mouse(QEvent::MouseButtonPress,from);mouse(QEvent::MouseMove,from+QPoint(20,0));QKeyEvent escape(QEvent::KeyPress,Qt::Key_Escape,Qt::NoModifier);QApplication::sendEvent(t,&escape);mouse(QEvent::MouseButtonRelease,from+QPoint(20,0));check(w.history->count()==beforeDrag&&w.subtitles[0].startMs==1400,"cancel drag no command");
 check(!w.commitCueEdit(0,1400,2400,1)&&w.history->count()==beforeDrag,"unchanged cue no command");
 w.seek(3000);table->selectRow(0);t->setZoom(20);check(w.history->count()==beforeDrag,"play selection zoom no history");
 check(!w.shiftTimes(10000,false,error)&&w.subtitles[0].startMs==1400,"media boundary batch rejection");
 const int validHistory=w.history->count();
 QTimer::singleShot(20,&w,[]{auto *box=qobject_cast<QMessageBox*>(QApplication::activeModalWidget());check(box,"table boundary warning");box->accept();});
 table->item(0,2)->setText("00:00:09,000");
 check(w.subtitles[0].endMs==2400&&w.history->count()==validHistory,"table boundary rejection leaves time and history");
 check(!w.commitCueEdit(0,1400,9000,1)&&w.history->count()==validHistory,"drag boundary policy matches table");
 w.subtitles[0].endMs=10000;w.refreshTable();table->item(0,3)->setText("outside text");check(w.subtitles[0].endMs==10000,"outside text preserved");
 check(w.commitCueEdit(0,1400,9000,1),"allow outlier repair");w.history->undo();check(w.subtitles[0].endMs==10000,"undo bypasses changed media policy");
 check(!SubtitleTimePolicy::editAllowed(8500,9500,9000,10000,8000),"outlier repair cannot introduce an earlier outside interval");
 check(w.saveProjectTo(dir.filePath("seek.ssp"),error),"save seek project");w.seek(1000);
 check(w.loadProjectFrom(dir.filePath("seek.ssp"),error),"load seek project");
 wait.restart();while(w.restorePosition>=0&&wait.elapsed()<8000){QApplication::processEvents();QThread::msleep(10);}check(w.player->position()==3000&&w.subtitles[0].endMs==10000,"restore playback after load preserves outlier");
 w.player->stop();check(w.loadProjectFrom(dir.filePath("seek.ssp"),error),"reopen stopped same-source project");
 wait.restart();while(w.restorePosition>=0&&wait.elapsed()<8000){QApplication::processEvents();QThread::msleep(10);}
 check(w.restorePosition<0&&w.player->position()==3000,"same-source reopen restores without relying on new metadata signals");
 table->item(0,3)->setText("document change");w.history->undo();check(w.history->canRedo(),"document redo branch for editor shortcut isolation");
 table->setCurrentCell(0,3);table->editItem(table->item(0,3));QApplication::processEvents();
 editor=nullptr;for(auto *candidate:table->findChildren<QLineEdit*>())if(candidate->isVisible())editor=candidate;check(editor&&editor->isVisible(),"cell editor open for native undo test");
 const QString nativeBefore=editor->text();editor->setCursorPosition(nativeBefore.size());editor->insert(" local");editor->setFocus();
 const int documentIndex=w.history->index();
 QKeyEvent overrideUndo(QEvent::ShortcutOverride,Qt::Key_Z,Qt::ControlModifier);QApplication::sendEvent(editor,&overrideUndo);
 QKeyEvent nativeUndo(QEvent::KeyPress,Qt::Key_Z,Qt::ControlModifier);QApplication::sendEvent(editor,&nativeUndo);
 check(editor->text()==nativeBefore&&w.history->index()==documentIndex,"text editor native undo does not invoke document history");
 QKeyEvent overrideRedo(QEvent::ShortcutOverride,Qt::Key_Z,Qt::ControlModifier|Qt::ShiftModifier);QApplication::sendEvent(editor,&overrideRedo);
 QKeyEvent nativeRedo(QEvent::KeyPress,Qt::Key_Z,Qt::ControlModifier|Qt::ShiftModifier);QApplication::sendEvent(editor,&nativeRedo);
 check(overrideRedo.isAccepted()&&w.history->index()==documentIndex,"alternate redo shortcut cannot consume document redo inside editor");
 QKeyEvent cancelEditor(QEvent::KeyPress,Qt::Key_Escape,Qt::NoModifier);QApplication::sendEvent(editor,&cancelEditor);QApplication::processEvents();
 QFile metrics(QCoreApplication::applicationDirPath()+"/undo-performance.csv");check(metrics.open(QIODevice::WriteOnly),"performance log");
 for(int n:{100,1000,10000}) {
   w.history->clear();w.subtitles.clear();for(int i=0;i<n;++i)w.subtitles.append({i+1,i*100LL,i*100LL+50,"performance",1,quint64(i+1)});
   w.refreshTable();auto original=w.subtitles[0],changed=original;changed.text="changed";
   QElapsedTimer timer;timer.start();w.changeCues("benchmark",{original},{changed});auto edit=timer.nsecsElapsed();
   timer.restart();w.history->undo();auto undo=timer.nsecsElapsed();check(w.subtitles[0].text=="performance"&&w.subtitles.size()==n,"large undo correctness");
   timer.restart();w.history->redo();auto redo=timer.nsecsElapsed();check(w.subtitles[0].text=="changed"&&w.subtitles.size()==n,"large redo correctness");
   metrics.write(QString("%1,%2,%3,%4\n").arg(n).arg(edit).arg(undo).arg(redo).toUtf8());
   std::printf("UNDO_PERF %d edit_ns %lld undo_ns %lld redo_ns %lld\n",n,static_cast<long long>(edit),static_cast<long long>(undo),static_cast<long long>(redo));
 }
 w.history->clear();w.tracks={{1,"Top"},{2,"Bottom"}};w.refreshTracks();
 w.subtitles={{1,100,200,"bottom",2,5},{2,100,200,"top",1,3},{3,0,50,"earliest",1,7}};w.refreshTable();
 QVector<SubtitleItem> ordered;check(w.exportSrtTo(dir.filePath("ordered.srt"),error)&&SrtFileHandler::load(dir.filePath("ordered.srt"),ordered,error)
    &&ordered.size()==3&&ordered[0].text=="earliest"&&ordered[1].text=="top"&&ordered[2].text=="bottom","SRT ordering is chronological then track order for all cues");
 w.modified=false;
 std::puts("PASS undo and project GUI integration");
}
};
int main(int argc,char **argv){QApplication app(argc,argv);UndoChecks::run();}

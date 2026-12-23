#include <QJsonValue>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonDocument>
#include <QFile>
#include <QDir>
#include "projectfile.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QElapsedTimer>
#include <QDebug>
#include <cstdlib>
#include <cstdio>
static void check(bool ok,const char *message){if(!ok){qCritical()<<message;std::exit(1);}}
int main(int argc,char **argv){
 QCoreApplication app(argc,argv);QTemporaryDir dir;QString error;StudioProject p,out;
 const QString path=dir.filePath(QString::fromUtf8("中文 project.ssp"));
 check(ProjectFile::save(path,p,error)&&ProjectFile::load(path,out,error),"empty project");
 p.tracks={{7,QString::fromUtf8("字幕")},{2,"S2"}};p.selectedTrack=7;p.nextTrackId=8;
 p.videoPath=dir.filePath("missing video.mp4");p.position=1234;p.zoom=200;p.snapping=false;
 p.cues={{1,123,9876,QString::fromUtf8("你好\nworld"),2,42}};p.nextCueId=43;
 p.subtitleStyle.family="Example Sans";p.subtitleStyle.size=72;p.subtitleStyle.weight=QFont::Bold;
 p.subtitleStyle.textColor=QColor(15,25,35,220);p.subtitleStyle.outlineColor=QColor(6,16,26,190);
 p.subtitleStyle.horizontalAlignment=Qt::AlignRight;p.subtitleStyle.outlineWidth=5.5;p.subtitleStyle.position=0.7;
 p.subtitleStyle.lineSpacing=8;p.subtitleStyle.trackSpacing=21;p.subtitleStyle.horizontalPadding=19;
 p.subtitleStyle.verticalPadding=9;p.subtitleStyle.safeHorizontal=0.07;p.subtitleStyle.safeVertical=0.09;
 p.subtitleStyle.underline=true;p.subtitleStyle.backgroundRadius=10;p.subtitleStyle.shadowBlur=5;
 p.tracks[1].visible=false;p.tracks[1].locked=true;p.tracks[1].exportEnabled=false;
 p.tracks[1].styleOverride={{"size", 48},{"italic", true},{"outlineWidth", 7.0}};
 p.cues[0].styleOverride={{"italic", false},{"outlineWidth", 0.0},{"textColor", QColor(1,2,3,0)}};
 p.cues[0].placement={true,0.2,0.8,SubtitlePlacement::BottomLeft,0.45,0.3,false};
 check(ProjectFile::save(path,p,error)&&ProjectFile::load(path,out,error),"multitrack round trip");
 check(out.subtitleStyle==p.subtitleStyle,"complete project style round trip");
 check(out.sourceSchema==2 && out.tracks[1].styleOverride==p.tracks[1].styleOverride
    && !out.tracks[1].visible && out.tracks[1].locked && !out.tracks[1].exportEnabled,"schema 2 track state");
 check(out.cues[0].styleOverride==p.cues[0].styleOverride && out.cues[0].placement==p.cues[0].placement,"schema 2 cue appearance");
 const auto resolved = SubtitleStyles::resolve(SubtitleStyles::resolve(out.subtitleStyle,out.tracks[1].styleOverride),out.cues[0].styleOverride);
 check(resolved.size==48 && !resolved.italic && resolved.outlineWidth==0 && resolved.textColor.alpha()==0 && resolved.underline,
       "layered inheritance preserves explicit false, zero and alpha");
 check(out.cues[0].id==42&&out.cues[0].trackId==2&&out.cues[0].text==p.cues[0].text&&out.cues[0].startMs==123&&out.cues[0].endMs==9876,"cue round trip");
 check(out.tracks[0].id==7&&out.tracks[1].id==2&&out.videoPath==p.videoPath&&out.position==1234&&!out.snapping,"metadata and missing video preserved");
 QDir().mkpath(dir.filePath("nested"));QString moved=dir.filePath("nested/moved.ssp");
 check(ProjectFile::save(moved,p,error)&&ProjectFile::load(moved,out,error)&&QDir::cleanPath(out.videoPath)==p.videoPath,"save as rebases path");
 auto original=QJsonDocument::fromJson(ProjectFile::encode(p,path)).object();
 auto legacy=original;legacy["schemaVersion"]=1;
 check(ProjectFile::decode(QJsonDocument(legacy).toJson(),path,out,error)
       && out.sourceSchema==1 && out.subtitleStyle.size==72 && !out.subtitleStyle.underline
       && out.tracks[1].visible && !out.tracks[1].locked && out.tracks[1].exportEnabled
       && !out.cues[0].placement.manual && out.cues[0].styleOverride.isEmpty(),"schema 1 migrates legacy fields only");
 legacy.remove("subtitleStyle");
 check(ProjectFile::decode(QJsonDocument(legacy).toJson(),path,out,error)
       && out.subtitleStyle==SubtitleStyle{} && out.cues[0].id==42,"legacy uses stable defaults");
 check(ProjectFile::decode(QJsonDocument(original).toJson(),path,out,error),"restore styled fixture");
 for(const QString &key:original.keys()) {
   auto o=original;o.remove(key);check(!ProjectFile::decode(QJsonDocument(o).toJson(),path,out,error)&&out.cues[0].id==42,"missing field transactional rejection");
 }
 const QJsonObject invalidStyle{{"family",""},{"size",97},{"weight",1.5},{"textColor","#ZZ443322"},
     {"outlineColor",false},{"outlineWidth",-1},{"horizontalAlignment",3},{"position",2},
     {"lineSpacing","NaN"},{"trackSpacing",200},{"horizontalPadding",-1},{"verticalPadding",200},
     {"safeHorizontal",0.5},{"safeVertical","Infinity"}};
 for(auto it=invalidStyle.begin();it!=invalidStyle.end();++it) {
   auto o=original;auto style=o["subtitleStyle"].toObject();style[it.key()]=it.value();o["subtitleStyle"]=style;
   check(!ProjectFile::decode(QJsonDocument(o).toJson(),path,out,error)
         && out.subtitleStyle==p.subtitleStyle && out.cues[0].id==42,"invalid style rejected transactionally");
 }
 for(const QString &key:original.keys()) {
   auto o=original;o[key]=QJsonValue::Null;
   check(!ProjectFile::decode(QJsonDocument(o).toJson(),path,out,error),"wrong required field type");
 }
 for(QJsonValue value:{QJsonValue(3),QJsonValue("1"),QJsonValue(1.5)}){auto o=original;o["schemaVersion"]=value;check(!ProjectFile::decode(QJsonDocument(o).toJson(),path,out,error),"schema rejection");}
 for (const auto &invalid : {QJsonObject{{"mode","bad"}}, QJsonObject{{"mode","manual"},{"anchor","bad"}},
          QJsonObject{{"mode","manual"},{"width",0.01}}, QJsonObject{{"mode","manual"},{"wrap",QJsonValue::Null}}}) {
   auto o=original;auto list=o["cues"].toArray();auto cue=list[0].toObject();cue["placement"]=invalid;list[0]=cue;o["cues"]=list;
   check(!ProjectFile::decode(QJsonDocument(o).toJson(),path,out,error) && out.cues[0].placement==p.cues[0].placement,
         "malformed placement preserves current document");
 }
 for(const QString key:{"id","trackId","startMs","endMs"}){
   auto o=original;auto a=o["cues"].toArray();auto c=a[0].toObject();c[key]=-1;a[0]=c;o["cues"]=a;
   check(!ProjectFile::decode(QJsonDocument(o).toJson(),path,out,error),"invalid cue rejection");
 }
 auto o=original;auto a=o["cues"].toArray();a.append(a[0]);o["cues"]=a;check(!ProjectFile::decode(QJsonDocument(o).toJson(),path,out,error),"duplicate id");
 o=original;a=o["tracks"].toArray();a.append(a[0]);o["tracks"]=a;check(!ProjectFile::decode(QJsonDocument(o).toJson(),path,out,error),"duplicate track id");
 for(const QString key:{"id","name"}){o=original;a=o["tracks"].toArray();auto t=a[0].toObject();t.remove(key);a[0]=t;o["tracks"]=a;check(!ProjectFile::decode(QJsonDocument(o).toJson(),path,out,error),"missing track field");}
 for(const QString key:{"id","trackId","startMs","endMs","text"}){o=original;a=o["cues"].toArray();auto c=a[0].toObject();c.remove(key);a[0]=c;o["cues"]=a;check(!ProjectFile::decode(QJsonDocument(o).toJson(),path,out,error),"missing cue field");}
 o=original;a=o["cues"].toArray();auto c=a[0].toObject();c["trackId"]=6;a[0]=c;o["cues"]=a;check(!ProjectFile::decode(QJsonDocument(o).toJson(),path,out,error),"dangling track reference");
 for(double time:{123.5,3599999999999.0,3600000000000.0}){o=original;a=o["cues"].toArray();c=a[0].toObject();c["startMs"]=time;a[0]=c;o["cues"]=a;check(!ProjectFile::decode(QJsonDocument(o).toJson(),path,out,error),"fractional or invalid time");}
 check(!ProjectFile::decode(QByteArray("{\"name\":\"")+QByteArray(1,char(0xff))+"\"}",path,out,error),"invalid UTF8");
 check(!ProjectFile::decode("{broken",path,out,error)&&out.cues[0].id==42,"broken JSON preserves output");
 QFile old(path);check(old.open(QIODevice::ReadOnly),"read original");auto before=old.readAll();old.close();
 p.nextCueId=1;check(!ProjectFile::save(path,p,error),"invalid save rejected");check(old.open(QIODevice::ReadOnly)&&old.readAll()==before,"failed save preserves existing bytes");old.close();p.nextCueId=43;
 check(!ProjectFile::save(dir.filePath("absent/file.ssp"),p,error),"I/O failure");
 auto extremes=p;extremes.cues[0].id=9007199254740990ULL;extremes.nextCueId=9007199254740991ULL;
 extremes.cues[0].startMs=3599999999998LL;extremes.cues[0].endMs=3599999999999LL;
 check(ProjectFile::save(path,extremes,error)&&ProjectFile::load(path,out,error)&&out.cues[0].id==extremes.cues[0].id
    &&out.cues[0].startMs==extremes.cues[0].startMs&&out.cues[0].endMs==extremes.cues[0].endMs,"maximum exact IDs and SRT times round trip");
#ifdef Q_OS_WIN
 auto crossDrive=p;crossDrive.videoPath="Z:/portable/video.mp4";
 check(QJsonDocument::fromJson(ProjectFile::encode(crossDrive,path)).object()["videoPath"].toString()==crossDrive.videoPath,"cross-drive source keeps absolute path");
#endif
 for(int count:{100,1000,10000}){
   p.cues.clear();for(int i=0;i<count;++i)p.cues.append({i+1,i*1000LL,i*1000LL+500,"cue",7,quint64(i+1)});p.nextCueId=count+1;
   QElapsedTimer timer;timer.start();check(ProjectFile::save(path,p,error),"performance save");auto save=timer.nsecsElapsed();timer.restart();check(ProjectFile::load(path,out,error)&&out.cues.size()==count,"performance load");std::printf("PROJECT_PERF %d save_ns %lld load_ns %lld\n",count,static_cast<long long>(save),static_cast<long long>(timer.nsecsElapsed()));
 }
}

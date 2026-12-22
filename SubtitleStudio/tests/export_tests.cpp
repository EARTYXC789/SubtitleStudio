#include <QFileInfo>
#include <QApplication>
#include <QTemporaryDir>
#include <QFile>
#include "videoexporter.h"
#include <cstdlib>
static void check(bool ok) { if(!ok)std::abort(); }
struct ExportChecks {
 static void cleanup() {
  VideoExporter exporter;QTemporaryDir parent;
  for(bool cancelled : {false,true}) {
   exporter.active=true;exporter.cancelled=false;
   exporter.temp=std::make_unique<QTemporaryDir>(parent.path()+"/job-XXXXXX");
   QString path=exporter.temp->path();QFile partial(path+"/video.mp4");
   check(partial.open(QIODevice::WriteOnly));partial.write("partial");partial.close();
   if(cancelled){exporter.cancel();check(exporter.cancelled);}
   exporter.complete(false,cancelled?"cancelled":"failed");
   check(!exporter.busy() && !QFileInfo::exists(path));
  }
 }
};
int main(int argc,char **argv) {
    QApplication app(argc,argv);ExportChecks::cleanup();
    ExportSettings s;s.source="C:/中文 空格/a'[,].mp4";s.target="other.mp4";s.resolution={1920,1080};s.duration=4000;
    auto args=VideoExporter::arguments(s,"temporary.mp4");check(args.contains(s.source));check(args.contains("0:a:0?"));check(args.contains("23"));
    s.audio=false;check(VideoExporter::arguments(s,"o").contains("-an"));
    check(VideoExporter::progressValue("out_time_us=2000000",4000)==50);check(VideoExporter::progressValue("out_time_us=N/A",4000)==-1);
    check(VideoExporter::progressValue("out_time_us=9000000",4000)==99);
    check(VideoExporter::resolveExecutable("/definitely/missing/ffmpeg").isEmpty());
    QTemporaryDir dir;QFile f(dir.filePath("source.mp4"));check(f.open(QIODevice::WriteOnly));f.write("original");f.close();
    check(VideoExporter::sameFile(f.fileName(),dir.path()+"/./source.mp4"));
    QVector<SubtitleTrack> tracks{{1,"top"},{2,"bottom"}};
    QVector<SubtitleItem> cues{{1,-100,2000,"中文 {\\pos(1,1)}\n日本語",1,10},{2,1000,6000,"English",2,11}};
    QString error;auto ass=VideoExporter::ass(cues,tracks,s,error);check(error.isEmpty());check(ass.contains("0:00:04.00"));check(ass.contains("\\N"));check(!ass.contains("{\\pos(1,1)}"));
    check(cues[0].startMs==-100 && cues[1].endMs==6000 && cues[0].id==10);
    check(ass.indexOf("中文")<ass.indexOf("English"));
    s.resolution={1920,20};VideoExporter::ass(cues,tracks,s,error);check(!error.isEmpty());
    VideoExporter exporter;int failures=0;QObject::connect(&exporter,&VideoExporter::finished,[&](bool success,const QString &){check(!success);++failures;});
    s.source=f.fileName();s.target=f.fileName();s.executable="/missing/ffmpeg";exporter.start(s,cues,tracks);check(!exporter.busy() && failures==1);exporter.cancel();
    check(f.open(QIODevice::ReadOnly));check(f.readAll()=="original");
    return 0;
}

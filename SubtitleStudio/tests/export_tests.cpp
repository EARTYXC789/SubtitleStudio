#include <QDir>
#include <QFileInfo>
#include <QApplication>
#include <QTemporaryDir>
#include <QFile>
#include <QEventLoop>
#include <QTimer>
#include "videoexporter.h"
#include <cstdlib>
static void check(bool ok) { if(!ok)std::abort(); }
struct ExportChecks {
 static void commitSafety() {
  QTemporaryDir dir;
  const auto target=dir.filePath("target.mp4");
  auto contents=[](const QString &path){QFile file(path);check(file.open(QIODevice::ReadOnly));return file.readAll();};
  auto setup=[&](VideoExporter &job,bool existing){
   job.active=true;job.settings.target=target;job.settings.source=dir.filePath("source.mp4");job.settings.overwrite=existing;
   job.targetExisted=existing;QFileInfo info(target);job.targetSize=info.size();job.targetModified=info.lastModified();job.targetParent=info.dir().canonicalPath();job.parentIdentity=VideoExporter::fileIdentity(job.targetParent);job.targetIdentity=existing?VideoExporter::fileIdentity(target):QString();
   job.temp=std::make_unique<QTemporaryDir>(dir.path()+"/job-XXXXXX");job.tempOutput=job.temp->filePath("video.mp4");
   QFile file(job.tempOutput);check(file.open(QIODevice::WriteOnly));check(file.write("new output")==10);file.close();
  };
  VideoExporter fresh;setup(fresh,false);int completed=0;
  QObject::connect(&fresh,&VideoExporter::finished,[&](bool ok,const QString &){check(ok);++completed;});
  fresh.commitOutput();fresh.complete(true,"duplicate");check(completed==1 && contents(target)=="new output");
  VideoExporter cancelled;setup(cancelled,true);cancelled.cancel();cancelled.commitOutput();check(contents(target)=="new output");
  VideoExporter conflict;setup(conflict,true);
  QFile changed(target);check(changed.open(QIODevice::Append));changed.write(" changed");changed.close();
  conflict.commitOutput();check(!conflict.busy() && contents(target)=="new output changed");
  VideoExporter copying;setup(copying,true);QEventLoop loop;
  QObject::connect(&copying,&VideoExporter::finished,&loop,[&](bool ok,const QString &){loop.quit();});
  copying.commitOutput();copying.cancel();if(copying.busy()){QTimer::singleShot(1000,&loop,&QEventLoop::quit);loop.exec();}
  check(!copying.busy() && (copying.published?contents(target)=="new output":contents(target)=="new output changed"));
  VideoExporter reentrant;setup(reentrant,false);reentrant.settings.target=dir.filePath("cancel-at-progress.mp4");
  QObject::connect(&reentrant,&VideoExporter::progress,[&](int value){
   if(value==98){reentrant.commitOutput();reentrant.cancel();}
  });
  reentrant.commitOutput();check(!reentrant.busy() && !QFileInfo::exists(reentrant.settings.target));
  VideoExporter committed;setup(committed,false);committed.settings.target=dir.filePath("committed.mp4");
  QObject::connect(&committed,&VideoExporter::progress,[&](int value){if(value==100)committed.cancel();});
  committed.commitOutput();check(committed.published && !committed.cancelled && contents(committed.settings.target)=="new output");
  VideoExporter replacedIdentity;setup(replacedIdentity,true);
  const auto previous=contents(target);const auto modified=replacedIdentity.targetModified;
  check(QFile::rename(target,dir.filePath("old-target.mp4")));
  QFile impostor(target);check(impostor.open(QIODevice::WriteOnly));check(impostor.write(previous)==previous.size());
  check(impostor.setFileTime(modified,QFileDevice::FileModificationTime));impostor.close();
  check(!replacedIdentity.targetUnchanged());replacedIdentity.commitOutput();check(!replacedIdentity.published && contents(target)==previous);
 }
 static void progress(VideoExporter &exporter) {exporter.reportProgress(40);exporter.reportProgress(20);exporter.reportProgress(200);}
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
    QApplication app(argc,argv);ExportChecks::cleanup();ExportChecks::commitSafety();
    ExportSettings s;s.source="C:/中文 空格/a'[,].mp4";s.target="other.mp4";s.resolution={1920,1080};s.duration=4000;s.audioStream=1;
    auto args=VideoExporter::arguments(s,"temporary.mp4");check(args.contains(s.source));check(args.contains("0:1"));check(args.contains("23"));
    check(args.contains("yuv420p"));
    s.audio=false;check(VideoExporter::arguments(s,"o").contains("-an"));
    check(VideoExporter::progressValue("out_time_us=2000000",4000)==50);check(VideoExporter::progressValue("out_time_us=N/A",4000)==-1);
    check(VideoExporter::progressValue("out_time_us=9000000",4000)==99);
    check(VideoExporter::resolveExecutable("/definitely/missing/ffmpeg").isEmpty());
    ExportMediaInfo media;QString probeError;
    const QByteArray probe=R"({"streams":[{"index":0,"codec_type":"video","width":600,"height":600,"disposition":{"attached_pic":1}},{"index":2,"codec_type":"video","width":1919,"height":1079,"sample_aspect_ratio":"1:1","duration":"4.0","side_data_list":[{"rotation":90}]},{"index":3,"codec_type":"audio","sample_rate":"48000","channels":2}],"format":{"duration":"4.0"}})";
    check(VideoExporter::parseProbe(probe,media,probeError));
    check(media.videoStream==2 && media.resolution==QSize(1080,1920) && media.duration==4000 && media.audioStreams==QVector<int>{3});
    check(!VideoExporter::parseProbe("{}",media,probeError));
    check(!VideoExporter::parseProbe("bad json",media,probeError));
    ExportMediaInfo original,result;
    original.origin=5000;original.videoStart=5500;original.hasVideoStart=true;
    ExportAudioInfo soundtrack;soundtrack.index=7;soundtrack.start=6000;soundtrack.duration=9000;soundtrack.hasStart=true;soundtrack.hasDuration=true;
    original.audioDetails<<soundtrack;
    result.videoStart=500;result.hasVideoStart=true;
    auto encoded=soundtrack;encoded.index=1;encoded.start=1000;result.audioDetails<<encoded;
    check(VideoExporter::timingError(original,result,7).isEmpty());
    result.audioDetails[0].start=0;check(!VideoExporter::timingError(original,result,7).isEmpty());
    result.audioDetails[0].start=1000;result.audioDetails[0].duration=4000;
    check(!VideoExporter::timingError(original,result,7).isEmpty());
    check(VideoExporter::inactivityTimeout(0,0)>=120000);
    check(VideoExporter::inactivityTimeout(1000000000000LL,3600000000LL)<=900000);
    check(args.contains("-copyts") && args.contains("-start_at_zero") && args.contains("passthrough"));
    QTemporaryDir dir;QFile f(dir.filePath("source.mp4"));check(f.open(QIODevice::WriteOnly));f.write("original");f.close();
    check(VideoExporter::sameFile(f.fileName(),dir.path()+"/./source.mp4"));
    QVector<SubtitleTrack> tracks{{1,"top"},{2,"bottom"}};
    QVector<SubtitleItem> cues{{1,-100,2000,"中文 \\path\n日本語",1,10},{2,1000,6000,"English",2,11}};
    QString error;auto ass=VideoExporter::ass(cues,tracks,s,error);check(error.isEmpty());check(ass.contains("0:00:04.00"));check(ass.contains("\\N"));check(!ass.contains("{\\pos(1,1)}"));
    check(cues[0].startMs==-100 && cues[1].endMs==6000 && cues[0].id==10);
    check(ass.contains("中文") && ass.contains("English"));
    auto unsafe=cues;unsafe[0].text="{\\pos(1,1)}";VideoExporter::ass(unsafe,tracks,s,error);check(!error.isEmpty());
    unsafe[0].text="literal \\N";VideoExporter::ass(unsafe,tracks,s,error);check(!error.isEmpty());
    std::atomic_bool stop(true);VideoExporter::ass(cues,tracks,s,error,&stop);check(!error.isEmpty());
    auto longCues=cues;longCues[0].text=QString(4000,QChar(0x4e2d));
    VideoExporter::ass(longCues,tracks,s,error);check(!error.isEmpty()); // Wrapped but too tall: never dropped.
    check(subtitlePriorityBefore(0,100,1,0,50,2));
    check(subtitlePriorityBefore(0,100,2,0,100,1));
    check(subtitlePriorityBefore(0,0,0,1,200,4));
    s.resolution={1920,20};VideoExporter::ass(cues,tracks,s,error);check(!error.isEmpty());
    VideoExporter exporter;int failures=0;QObject::connect(&exporter,&VideoExporter::finished,[&](bool success,const QString &){check(!success);++failures;});
    s.source=f.fileName();s.target=f.fileName();s.executable="/missing/ffmpeg";exporter.start(s,cues,tracks);check(!exporter.busy() && failures==1);exporter.cancel();
    ExportSettings paths;paths.source=f.fileName();paths.target=dir.filePath("target.mp4");paths.protectedPaths<<paths.target;
    check(!VideoExporter::targetError(paths).isEmpty());
    check(VideoExporter::normalizedTarget(dir.filePath("中文 空白")).endsWith("中文 空白.mp4"));
    check(VideoExporter::normalizedTarget(dir.filePath("other.MP4")).endsWith("other.MP4"));
    int last=-1;VideoExporter monotonic;QObject::connect(&monotonic,&VideoExporter::progress,[&](int p){check(p>=last);last=p;});
    ExportChecks::progress(monotonic);check(last==100);
    check(f.open(QIODevice::ReadOnly));check(f.readAll()=="original");
    return 0;
}

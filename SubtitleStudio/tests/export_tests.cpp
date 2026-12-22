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
 using Mode = VideoExporter::CommitMode;

 static QByteArray contents(const QString &path) {
  QFile file(path);
  check(file.open(QIODevice::ReadOnly));
  return file.readAll();
 }

 static void write(const QString &path, const QByteArray &bytes) {
  QFile file(path);
  check(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
  check(file.write(bytes)==bytes.size());
 }

 static void setupCommit(VideoExporter &job, const QTemporaryDir &dir, bool existing,
                         const QByteArray &encoded) {
  check(dir.isValid());
  job.active=true;
  job.settings.target=dir.filePath("target.mp4");
  job.settings.source=dir.filePath("source.mp4");
  job.settings.overwrite=existing;
  write(job.settings.source,"original source");
  job.probedSource=VideoExporter::sourceSnapshot(job.settings.source);
  check(job.probedSource.isValid());
  if (existing) write(job.settings.target,"existing output");
  job.targetExisted=existing;
  QFileInfo info(job.settings.target);
  job.targetSize=info.size();
  job.targetModified=info.lastModified();
  job.targetParent=info.dir().canonicalPath();
  job.parentIdentity=VideoExporter::fileIdentity(job.targetParent);
  job.targetIdentity=existing?VideoExporter::fileIdentity(job.settings.target):QString();
  job.temp=std::make_unique<QTemporaryDir>(dir.path()+"/job-XXXXXX");
  job.tempOutput=job.temp->filePath("video.mp4");
  write(job.tempOutput,encoded);
 }

 static void replacementSafety(Mode mode) {
  // Run this group separately for native replacement and fallback. Both replace an existing file.
  const QByteArray encoded(3*1024*1024,'v');
  for (bool cancelBefore : {true,false}) {
   QTemporaryDir dir;
   VideoExporter job;
   setupCommit(job,dir,true,encoded);
   int completionCount=0;
   QEventLoop loop;
   QObject::connect(&job,&VideoExporter::finished,&loop,[&](bool ok,const QString &){
    check(ok==!cancelBefore);
    ++completionCount;
    loop.quit();
   });
   QObject::connect(&job,&VideoExporter::progress,&loop,[&](int value){
    if (value==98) {
     job.commitOutput(mode);
     if (cancelBefore) job.cancel();
    }
    if (value==100) {
     job.cancel();
     job.commitOutput(mode);
    }
   });
   job.commitOutput(mode);
   if (job.busy()) { QTimer::singleShot(3000,&loop,&QEventLoop::quit); loop.exec(); }
   check(!job.busy() && completionCount==1 && job.published==!cancelBefore);
   check(job.cancelled==cancelBefore);
   check(contents(job.settings.target)==(cancelBefore?QByteArray("existing output"):encoded));
  }
 }

 static void atomicReplacement() { replacementSafety(Mode::AtomicReplace); }

 static void saveFileFallback() {
  replacementSafety(Mode::SaveFile);
  QTemporaryDir dir;
  VideoExporter job;
  setupCommit(job,dir,true,QByteArray(3*1024*1024,'v'));
  QEventLoop loop;
  int completions=0, chunks=0;
  QObject::connect(&job,&VideoExporter::finished,&loop,[&](bool ok,const QString &){
   check(!ok);
   ++completions;
   loop.quit();
  });
  job.commitOutput(Mode::SaveFile);
  check(job.busy() && job.copyTimer);
  QObject::connect(job.copyTimer,&QTimer::timeout,&loop,[&]{
   // The exporter connected first. One chunk has been written into QSaveFile's temporary file.
   if (++chunks==1) {
    check(job.busy() && !job.published && contents(job.settings.target)=="existing output");
    job.commitOutput(Mode::SaveFile);
    job.cancel();
   }
  });
  QTimer::singleShot(3000,&loop,&QEventLoop::quit);
  loop.exec();
  check(chunks>=1 && completions==1 && !job.busy() && !job.published);
  check(contents(job.settings.target)=="existing output");
 }

 static void commitConflicts() {
  {
   QTemporaryDir dir;
   VideoExporter job;
   setupCommit(job,dir,false,"fresh output");
   job.commitOutput();
   check(job.published && contents(job.settings.target)=="fresh output");
  }
  for (int conflict : {0,1,2}) {
   QTemporaryDir dir;
   VideoExporter job;
   setupCommit(job,dir,true,"fresh output");
   if (conflict==0) write(job.settings.target,"changed output");
   if (conflict==1) {
    const auto path=job.settings.target;
    check(QFile::rename(path,dir.filePath("old-target.mp4")));
    write(path,"existing output");
    QFile impostor(path);
    check(impostor.open(QIODevice::ReadWrite));
    check(impostor.setFileTime(job.targetModified,QFileDevice::FileModificationTime));
   }
   if (conflict==2) write(job.settings.source,"source modified during export");
   int failures=0;
   QObject::connect(&job,&VideoExporter::finished,[&](bool ok,const QString &){check(!ok);++failures;});
   job.commitOutput();
   check(failures==1 && !job.busy() && !job.published);
   check(contents(job.settings.target)==(conflict==0?"changed output":"existing output"));
  }
 }

 static void sourceIdentity() {
  QTemporaryDir dir;
  const auto path=dir.filePath("source.mp4");
  write(path,"before");
  const auto captured=VideoExporter::sourceSnapshot(path);
  check(captured.isValid() && captured==VideoExporter::sourceSnapshot(path));
  const auto alias=VideoExporter::sourceSnapshot(dir.filePath("./source.mp4"));
  check(captured==alias);
  check(QFile::rename(path,dir.filePath("original.mp4")));
  write(path,"after!");
  QFile replacement(path);
  check(replacement.open(QIODevice::ReadWrite));
  check(replacement.setFileTime(captured.modified,QFileDevice::FileModificationTime));
  replacement.close();
  const auto updated=VideoExporter::sourceSnapshot(path);
  check(updated.isValid() && captured.path==updated.path && captured.size==updated.size
        && captured.modified==updated.modified && captured.identity!=updated.identity);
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
    QApplication app(argc,argv);ExportChecks::cleanup();ExportChecks::atomicReplacement();
    ExportChecks::saveFileFallback();ExportChecks::commitConflicts();ExportChecks::sourceIdentity();
    ExportSettings s;s.source="C:/中文 空格/a'[,].mp4";s.target="other.mp4";s.resolution={1920,1080};s.duration=4000;s.videoEnd=4000;s.audioStream=1;
    auto args=VideoExporter::arguments(s,"temporary.mp4");check(args.contains(s.source));check(args.contains("0:1"));check(args.contains("23"));
    check(args.contains("yuv420p"));
    s.audioStream=-1;check(VideoExporter::arguments(s,"o").contains("-an"));
    check(VideoExporter::progressValue("out_time_us=2000000",4000)==50);check(VideoExporter::progressValue("out_time_us=N/A",4000)==-1);
    check(VideoExporter::progressValue("out_time_us=9000000",4000)==99);
    check(VideoExporter::resolveExecutable("/definitely/missing/ffmpeg").isEmpty());
    ExportMediaInfo media;QString probeError;
    const QByteArray probe=R"({"streams":[{"index":0,"codec_type":"video","width":600,"height":600,"disposition":{"attached_pic":1}},{"index":2,"codec_type":"video","width":1919,"height":1079,"sample_aspect_ratio":"1:1","duration":"4.0","side_data_list":[{"rotation":90}]},{"index":3,"codec_type":"audio","sample_rate":"48000","channels":2}],"format":{"duration":"4.0"}})";
    check(VideoExporter::parseProbe(probe,media,probeError));
    check(media.videoStream==2 && media.resolution==QSize(1080,1920) && media.duration==4000 && media.audioStreams==QVector<int>{3});
    check(!VideoExporter::parseProbe("{}",media,probeError));
    check(!VideoExporter::parseProbe("bad json",media,probeError));
    const QByteArray unknown=R"({"streams":[{"index":1,"codec_type":"video","width":720,"height":480,"time_base":"1/90000","start_pts":495000},{"index":2,"codec_type":"audio","sample_rate":"48000","channels":2,"start_time":"5.0","duration":"20.0"}],"format":{"start_time":"5.0","duration":"20.0"}})";
    check(VideoExporter::parseProbe(unknown,media,probeError));
    check(!media.hasVideoDuration && media.duration==0 && media.containerDuration==20000);
    check(media.hasOrigin && media.origin==5000 && media.hasVideoStart && media.videoStart==5500);
    auto ticks=unknown;
    ticks.replace("\"start_pts\":495000","\"start_pts\":495000,\"duration_ts\":360000");
    check(VideoExporter::parseProbe(ticks,media,probeError));
    check(media.hasVideoDuration && media.duration==4000 && media.audioDetails.first().duration==20000);
    ExportMediaInfo original,result;
    original.hasOrigin=true;original.origin=5000;original.videoStart=5500;original.hasVideoStart=true;
    ExportAudioInfo soundtrack;soundtrack.index=7;soundtrack.start=5000;soundtrack.duration=9000;soundtrack.hasStart=true;soundtrack.hasDuration=true;
    original.audioDetails<<soundtrack;
    result.videoStart=500;result.hasVideoStart=true;
    auto encoded=soundtrack;encoded.index=1;encoded.start=0;result.audioDetails<<encoded;
    check(VideoExporter::timingError(original,result,7).isEmpty());
    result.audioDetails[0].start=1000;check(!VideoExporter::timingError(original,result,7).isEmpty());
    result.audioDetails[0].start=0;result.audioDetails[0].duration=4000;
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
    auto unknownEnd=s;unknownEnd.videoEnd=0;
    check(VideoExporter::ass(cues,tracks,unknownEnd,error).contains("0:00:06.00") && error.isEmpty());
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

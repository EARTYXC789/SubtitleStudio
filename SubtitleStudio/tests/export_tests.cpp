#include <QDir>
#include <QFileInfo>
#include <QApplication>
#include <QTemporaryDir>
#include <QFile>
#include <QEventLoop>
#include <QTimer>
#include "videoexporter.h"
#include "subtitlerenderer.h"
#include "subtitlemodel.h"
#include <QPainter>
#include <QTextLayout>
#include <cmath>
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
 static void backgroundCancellation() {
  QTemporaryDir parent;
  VideoExporter job;
  job.active=true;
  job.temp=std::make_unique<QTemporaryDir>(parent.filePath("job-XXXXXX"));
  const auto path=job.temp->path();
  job.settings.resolution={1920,1080};
  job.settings.displayAspect=16.0/9;
  job.cueSnapshot={{1,0,2000,"worker cue",1,1}};
  job.trackSnapshot={{1,"top"}};
  int completions=0;
  QEventLoop loop;
  QObject::connect(&job,&VideoExporter::finished,&loop,[&](bool ok,const QString &){
   check(!ok);
   ++completions;
   loop.quit();
  });
  job.prepareSubtitles();
  check(job.subtitleThread && job.busy());
  job.cancel();
  QTimer::singleShot(3000,&loop,&QEventLoop::quit);
  loop.exec();
  check(completions==1 && !job.busy() && !job.subtitleThread && !QFileInfo::exists(path));
 }

 static void progress(VideoExporter &exporter) {exporter.reportProgress(40);exporter.reportProgress(20);exporter.reportProgress(200);}

 static void outputProbeStages()
 {
  QTemporaryDir dir;
  check(dir.isValid());
  const QString source = dir.filePath("source.mp4");
  write(source, "source identity fixture");
  const QByteArray valid = R"({"streams":[{"index":0,"codec_type":"video","width":720,"height":480,"codec_name":"h264","pix_fmt":"yuv420p"}],"format":{"format_name":"mov,mp4"}})";
  auto invalid = valid;
  invalid.replace("h264", "mpeg4");

  for (bool validProbe : {false, true}) {
   VideoExporter job;
   job.active = true;
   job.stage = VideoExporter::Stage::OutputProbe;
   job.settings.source = source;
   job.settings.resolution = {720, 480};
   job.settings.displayAspect = 1.5;
   job.settings.audioStream = -1;
   job.probedSource = VideoExporter::sourceSnapshot(source);
   check(job.probedSource.isValid());
   job.capabilities = validProbe ? valid : invalid;
   int transitions = 0;
   int completions = 0;
   QObject::connect(&job, &VideoExporter::statusChanged, &job, [&](const QString &) {
    check(job.stage == VideoExporter::Stage::Decode);
    ++transitions;
    // 進入解碼階段後取消，讓測試只驗證狀態轉移，不啟動外部工具。
    job.cancel();
   });
   QObject::connect(&job, &VideoExporter::finished, &job, [&](bool ok, const QString &message) {
    check(!ok && message.contains(validProbe ? QStringLiteral("已取消輸出")
                                            : QStringLiteral("輸出影片編碼或像素格式無效")));
    ++completions;
   });
   job.processFinished(0, QProcess::NormalExit);
   check(!job.busy() && !job.published && completions == 1 && transitions == int(validProbe));
  }
 }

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
static void rendererGeometry() {
    SubtitleStyle style;
    const QVector<RenderCaption> captions{{QStringLiteral("上軌\nUnicode 日本語"),Qt::red,4},
                                          {QStringLiteral("overlap"),Qt::green,7},
                                          {QStringLiteral("lower"),Qt::blue,9}};
    const auto layout=SubtitleRenderer::layout(16.0/9,style,captions);
    check(layout.reference==QSizeF(1920,1080) && !layout.overflow && layout.boxes.size()==3);
    const auto &top=layout.boxes[0];
    check(top.caption.id==4 && top.paragraphs.size()==2);
    check(top.paragraphs[0]->font().pixelSize()==36 && top.paragraphs[0]->font().weight()==style.weight);
    check(top.paragraphs[0]->formats().first().format.textOutline().widthF()==style.outlineWidth);
    check(top.paragraphs[0]->formats().first().format.foreground().color()==style.textColor);
    check(qAbs(layout.boxes[1].rect.top()-top.rect.bottom()-style.trackSpacing)<0.001);
    check(qAbs(layout.boxes.last().rect.bottom()-(1-style.safeVertical)*1080)<0.001);
    check(qAbs(top.rect.center().x()-960)<0.001 && top.rect.width()<1920*(1-2*style.safeHorizontal));

    for (int height : {720,1080,1440,2160}) {
        const auto image=SubtitleRenderer::rasterize(layout,{height*16/9,height});
        check(!image.isNull() && image.format()==QImage::Format_ARGB32_Premultiplied);
        int topInk=image.height(), bottomInk=-1;
        for (int y=0;y<image.height();++y) {
            const auto *row=reinterpret_cast<const QRgb *>(image.constScanLine(y));
            for (int x=0;x<image.width();++x) if (qAlpha(row[x])!=0) {
                topInk=qMin(topInk,y);
                bottomInk=y;
            }
        }
        check(bottomInk>=topInk && topInk>=int(top.rect.top()*height/1080)-1
              && bottomInk<=int(layout.boxes.last().rect.bottom()*height/1080)+1);
        check(qAlpha(image.pixel(0,height-1))==0);
    }
    for (double dar : {9.0/16,4.0/3,21.0/9,16.0/9}) {
        const auto aspectLayout=SubtitleRenderer::layout(dar,style,captions);
        const auto fit=SubtitleRenderer::fit(QRectF(0,0,640,360),dar);
        check(fit.isValid() && std::abs(fit.width()/fit.height()-dar)<0.0001);
        check(aspectLayout.boxes.size()==3 && !aspectLayout.overflow);
        const QSize storage(720,480);
        check(SubtitleRenderer::rasterize(aspectLayout,storage).size()==storage);
    }
    style.size=60;
    const auto larger=SubtitleRenderer::layout(16.0/9,style,captions);
    check(larger.boxes.first().rect.height()>top.rect.height());
    check(SubtitleRenderer::rasterize(layout,{32768,32768}).isNull());
}

static void sparseOverlay() {
    QTemporaryDir dir;
    check(dir.isValid());
    const QVector<SubtitleTrack> tracks{{1,"top"},{2,"bottom"}};
    const QVector<SubtitleItem> cues{{1,-100,2000,QStringLiteral("中文 {\\pos(1,1)} \n日本語"),1,10},
                                     {2,1000,1001,QStringLiteral("literal \\N"),1,11},
                                     {3,1000,1001,QStringLiteral("lower"),2,12},
                                     {4,3000,6000,QStringLiteral("tail"),2,13}};
    const QSize storage(640,360);
    const SubtitleStyle style;
    const auto result=SubtitleOverlay::prepare(dir.path(),cues,tracks,style,storage,16.0/9,4000);
    check(result.hasStream && result.error.isEmpty());
    const auto manifest=ExportChecks::contents(dir.filePath(QLatin1String(SubtitleOverlay::manifestName)));
    check(manifest=="ffconcat version 1.0\n"
                    "file caption-0.png\noption framerate 1000\nduration 1.000\n"
                    "file caption-1.png\noption framerate 1000\nduration 0.001\n"
                    "file caption-0.png\noption framerate 1000\nduration 0.999\n"
                    "file caption-2.png\noption framerate 1000\nduration 1.000\n"
                    "file caption-3.png\noption framerate 1000\nduration 1.000\n"
                    "file caption-2.png\noption framerate 1000\n");
    const auto overlap=SubtitleRenderer::layout(16.0/9,style,
        {{cues[1].text,{},11},{cues[0].text,{},10},{cues[2].text,{},12}});
    check(overlap.boxes.size()==3 && overlap.boxes[0].caption.text==cues[1].text);
    const auto expected=SubtitleRenderer::rasterize(overlap,storage).convertToFormat(QImage::Format_RGBA8888);
    const auto actual=QImage(dir.filePath("caption-1.png")).convertToFormat(QImage::Format_RGBA8888);
    check(!expected.isNull() && expected==actual && qAlpha(actual.pixel(0,0))==0);
    bool hasPartialAlpha=false;
    for (int y=0;y<actual.height() && !hasPartialAlpha;++y)
        for (int x=0;x<actual.width() && !hasPartialAlpha;++x) {
            const auto alpha=actual.pixelColor(x,y).alpha();
            hasPartialAlpha=alpha>0 && alpha<255;
        }
    check(hasPartialAlpha);
    QImage clear(storage,QImage::Format_RGBA8888);
    clear.fill(Qt::transparent);
    check(clear==QImage(dir.filePath("caption-2.png")).convertToFormat(QImage::Format_RGBA8888));
    check(cues[0].startMs==-100 && cues[3].endMs==6000 && cues[0].id==10);

    QTemporaryDir unknownDir;
    check(SubtitleOverlay::prepare(unknownDir.path(),cues,tracks,style,storage,16.0/9,0).hasStream);
    check(ExportChecks::contents(unknownDir.filePath(QLatin1String(SubtitleOverlay::manifestName)))
          .contains("duration 3.000"));
    QTemporaryDir rejected;
    std::atomic_bool stop(true);
    check(!SubtitleOverlay::prepare(rejected.path(),cues,tracks,style,storage,16.0/9,0,&stop).error.isEmpty());
    check(!QFileInfo::exists(rejected.filePath(QLatin1String(SubtitleOverlay::manifestName))));
    check(!SubtitleOverlay::prepare(rejected.path(),cues,tracks,style,storage,16.0/9,0,nullptr,{20,1,1000000}).error.isEmpty());
    QTemporaryDir byteLimited, memoryLimited, overflow, reused;
    check(!SubtitleOverlay::prepare(byteLimited.path(),cues,tracks,style,storage,16.0/9,0,nullptr,{20,10,1}).error.isEmpty());
    check(!SubtitleOverlay::prepare(memoryLimited.path(),cues,tracks,style,storage,16.0/9,0,nullptr,{20,10,1000000,1}).error.isEmpty());
    check(!QFileInfo::exists(memoryLimited.filePath(QLatin1String(SubtitleOverlay::manifestName))));
    auto longCues=cues;
    longCues[0].text=QString(4000,QChar(0x4e2d));
    check(!SubtitleOverlay::prepare(overflow.path(),longCues,tracks,style,storage,16.0/9,0).error.isEmpty());
    check(!SubtitleOverlay::prepare(rejected.path(),cues,tracks,style,{1920,20},16.0/9,0).error.isEmpty());
    const QVector<SubtitleItem> repeated{{1,0,1000,"same text",1,21},{2,1000,2000,"same text",2,22}};
    check(SubtitleOverlay::prepare(reused.path(),repeated,tracks,style,storage,16.0/9,0,nullptr,{20,2,1000000}).hasStream);
    check(ExportChecks::contents(reused.filePath(QLatin1String(SubtitleOverlay::manifestName)))
        =="ffconcat version 1.0\nfile caption-0.png\noption framerate 1000\nduration 2.000\n"
          "file caption-1.png\noption framerate 1000\n");
    SubtitleLookup lookup;
    SubtitleLookup::ActiveCursor frame;
    lookup.rebuild(cues,tracks);
    check(lookup.findAll(1001)==QSet<int>{0} && lookup.findAll(1000,frame)==(QSet<int>{0,1,2}));
    check(lookup.findAll(2000).isEmpty() && lookup.findAll(1001,frame)==QSet<int>{0});
    lookup.rebuild({},tracks);
    check(lookup.findAll(1001,frame).isEmpty());

    QTemporaryDir variants;
    auto moved = repeated;
    moved[0].placement.manual = true;
    moved[0].placement.y = 0.35;
    moved[1].placement = moved[0].placement;
    moved[1].placement.y = 0.65;
    auto skipped = moved[1];
    skipped.id = 23;
    skipped.trackId = 3;
    skipped.text = QString(65537, QChar('A'));
    moved.append(skipped);
    auto layered = tracks;
    SubtitleTrack excluded{3,"excluded"};
    excluded.exportEnabled = false;
    layered.append(excluded);
    check(SubtitleOverlay::prepare(variants.path(),moved,layered,style,storage,16.0/9,0).hasStream);
    const auto variantsManifest = ExportChecks::contents(variants.filePath(QLatin1String(SubtitleOverlay::manifestName)));
    check(variantsManifest.contains("file caption-0.png\noption framerate 1000\nduration 1.000")
        && variantsManifest.contains("file caption-1.png\noption framerate 1000\nduration 1.000"));
    check(QImage(variants.filePath("caption-0.png")) != QImage(variants.filePath("caption-1.png")));
}

static void manualLayers()
{
    SubtitleStyle style;
    SubtitleTrack top{1, "top"}, bottom{2, "bottom"};
    top.styleOverride.insert("backgroundColor", QColor(Qt::red));
    bottom.styleOverride.insert("backgroundColor", QColor(Qt::blue));
    SubtitleItem a{1,0,1000,"top",1,11}, b{2,0,1000,"bottom",2,12};
    a.placement = {true,0.45,0.5,SubtitlePlacement::Center,0.4,0.2,true};
    b.placement = a.placement;
    const auto resolvedA = SubtitleRenderer::resolve(a,top,style);
    const auto resolvedB = SubtitleRenderer::resolve(b,bottom,style);
    const auto layout = SubtitleRenderer::layout(16.0/9,style,{resolvedA,resolvedB});
    check(!layout.overflow && layout.boxes.size()==2 && layout.boxes[0].rect==layout.boxes[1].rect);
    const auto raster = SubtitleRenderer::rasterize(layout,{1920,1080});
    check(raster.pixelColor(layout.boxes[0].rect.topLeft().toPoint()+QPoint(3,3))==QColor(Qt::red));
}

int main(int argc,char **argv) {
    QApplication app(argc,argv);ExportChecks::cleanup();ExportChecks::atomicReplacement();
    ExportChecks::saveFileFallback();ExportChecks::commitConflicts();ExportChecks::sourceIdentity();
    ExportChecks::outputProbeStages();
    ExportChecks::backgroundCancellation();rendererGeometry();sparseOverlay();manualLayers();
    ExportSettings s;s.source="C:/中文 空格/a'[,].mp4";s.target="other.mp4";s.resolution={1920,1080};s.duration=4000;s.videoEnd=4000;s.audioStream=1;
    auto args=VideoExporter::arguments(s,"temporary.mp4",true);check(args.contains(s.source));check(args.contains("0:1"));check(args.contains("23"));
    check(args.contains("yuv420p") && args.contains(QLatin1String(SubtitleOverlay::manifestName)));
    const auto graph=args.value(args.indexOf("-filter_complex")+1);
    check(graph.contains("[0:0]pad") && graph.contains("[1:v]format=rgba")
          && graph.contains("overlay=eof_action=repeat:repeatlast=1:shortest=0:format=yuv420:alpha=straight")
          && !args.contains("-shortest") && args.contains("-enc_time_base:v:0"));
    s.audioStream=-1;check(VideoExporter::arguments(s,"o",false).contains("-an") && !VideoExporter::arguments(s,"o",false).contains("-filter_complex"));
    check(VideoExporter::progressValue("out_time_us=2000000",4000)==50);check(VideoExporter::progressValue("out_time_us=N/A",4000)==-1);
    check(VideoExporter::progressValue("out_time_us=9000000",4000)==99);
    check(VideoExporter::resolveExecutable("/definitely/missing/ffmpeg").isEmpty());
    ExportMediaInfo media;QString probeError;
    const QByteArray probe=R"({"streams":[{"index":0,"codec_type":"video","width":600,"height":600,"disposition":{"attached_pic":1}},{"index":2,"codec_type":"video","width":1919,"height":1079,"sample_aspect_ratio":"1:1","duration":"4.0","side_data_list":[{"rotation":90}]},{"index":3,"codec_type":"audio","sample_rate":"48000","channels":2}],"format":{"duration":"4.0"}})";
    check(VideoExporter::parseProbe(probe,media,probeError));
    check(media.videoStream==2 && media.resolution==QSize(1080,1920) && media.duration==4000 && media.audioStreams==QVector<int>{3});
    const QByteArray anamorphic=R"({"streams":[{"index":3,"codec_type":"video","width":720,"height":480,"sample_aspect_ratio":"32:27","time_base":"1/90000","side_data_list":[{"rotation":90}]}]})";
    check(VideoExporter::parseProbe(anamorphic,media,probeError,{0,1,{720,480}}));
    check(media.videoStream==3 && media.resolution==QSize(480,720) && media.videoTimeBase=="1:90000");
    check(std::abs(media.displayAspect-9.0/16)<0.0001);
    const QByteArray differentSizes=R"({"streams":[{"index":0,"codec_type":"video","width":1920,"height":1080},{"index":3,"codec_type":"video","width":720,"height":480}]})";
    check(!VideoExporter::parseProbe(differentSizes,media,probeError,{1,2,{720,480}}));
    check(!VideoExporter::parseProbe(differentSizes,media,probeError));
    const QByteArray ambiguous=R"({"streams":[{"index":0,"codec_type":"video","width":720,"height":480},{"index":3,"codec_type":"video","width":720,"height":480}]})";
    check(!VideoExporter::parseProbe(ambiguous,media,probeError,{1,2,{720,480}}));
    check(!VideoExporter::parseProbe("{}",media,probeError));
    check(!VideoExporter::parseProbe("bad json",media,probeError));
    const QByteArray unknown=R"({"streams":[{"index":1,"codec_type":"video","width":720,"height":480,"time_base":"1/90000","start_pts":495000},{"index":2,"codec_type":"audio","sample_rate":"48000","channels":2,"start_time":"5.0","duration":"20.0"}],"format":{"start_time":"5.0","duration":"20.0"}})";
    check(VideoExporter::parseProbe(unknown,media,probeError));
    check(!media.hasVideoDuration && media.duration==0 && media.containerDuration==20000);
    check(media.hasOrigin && media.origin==5000 && media.originUs==5000000
          && media.hasVideoStart && media.videoStart==5500);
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
    check(VideoExporter::parseProbe(probe,media,probeError));
    media.source=VideoExporter::sourceSnapshot(f.fileName());
    auto confirmed=media;
    check(media.matchesSourceVideo(confirmed));
    confirmed.videoTimeBase="1:90000";
    check(!media.matchesSourceVideo(confirmed));
    confirmed=media;confirmed.source.identity+="replacement";
    check(!media.matchesSourceVideo(confirmed));
    QVector<SubtitleTrack> tracks{{1,"top"},{2,"bottom"}};
    QVector<SubtitleItem> cues{{1,-100,2000,"中文 \\path\n日本語",1,10},{2,1000,6000,"English",2,11}};
    check(subtitlePriorityBefore(0,100,1,0,50,2));
    check(subtitlePriorityBefore(0,100,2,0,100,1));
    check(subtitlePriorityBefore(0,0,0,1,200,4));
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

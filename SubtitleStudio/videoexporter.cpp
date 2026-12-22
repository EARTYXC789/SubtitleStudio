#include <QStorageInfo>
#include <cstdio>
#include <QJsonParseError>
#include <QtGlobal>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <unistd.h>
#include <sys/stat.h>
#endif
#include <QJsonDocument>
#include <QJsonObject>
#include <QVariant>
#include <QJsonArray>
#include <QThread>
#include <QTextLayout>
#include <QTextOption>
#include <QRegularExpression>
#include <iterator>
#include <set>
#include <map>
#include <QtMath>
#include "videoexporter.h"
#include <QTimer>
#include <QFileInfo>
#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QFont>
#include <QFontMetricsF>
#include <algorithm>
#include <cmath>

QString VideoExporter::resolveExecutable(const QString &path) {
    if (path.trimmed().isEmpty()) return QStandardPaths::findExecutable("ffmpeg");
    QFileInfo f(path); return f.isFile() && f.isExecutable() ? f.absoluteFilePath() : QString();
}
bool VideoExporter::sameFile(const QString &a, const QString &b) {
    if(a.isEmpty() || b.isEmpty())return false;
#ifdef Q_OS_WIN
    auto identity=[](const QString &path,BY_HANDLE_FILE_INFORMATION &info){
        const auto native=QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath());
        HANDLE file=CreateFileW(reinterpret_cast<LPCWSTR>(native.utf16()),FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,nullptr);
        if(file==INVALID_HANDLE_VALUE)return false;
        const bool ok=GetFileInformationByHandle(file,&info)!=0;CloseHandle(file);return ok;
    };
    BY_HANDLE_FILE_INFORMATION left{},right{};
    if(identity(a,left) && identity(b,right) && left.dwVolumeSerialNumber==right.dwVolumeSerialNumber
       && left.nFileIndexHigh==right.nFileIndexHigh && left.nFileIndexLow==right.nFileIndexLow)return true;
#else
    struct stat left{},right{};
    const auto from=QFile::encodeName(a),to=QFile::encodeName(b);
    if(::stat(from.constData(),&left)==0 && ::stat(to.constData(),&right)==0
       && left.st_dev==right.st_dev && left.st_ino==right.st_ino)return true;
#endif
    auto key=[](const QString &p) { QFileInfo f(p); return f.exists()?f.canonicalFilePath():QDir::cleanPath(f.absoluteFilePath()); };
#ifdef Q_OS_WIN
    return key(a).compare(key(b), Qt::CaseInsensitive)==0;
#else
    return key(a)==key(b);
#endif
}
QString VideoExporter::normalizedTarget(const QString &path) {
    if(path.trimmed().isEmpty())return {};
    QFileInfo info(path);
    QString name=info.fileName();
    if(name.isEmpty() || name=="." || name=="..")return {};
    if(!name.endsWith(".mp4",Qt::CaseInsensitive))name+=".mp4";
    // Resolve the parent before creating files, including directory symlink aliases.
    const QString parent=info.dir().canonicalPath();
    return parent.isEmpty()?QString():QDir(parent).absoluteFilePath(name);
}
QString VideoExporter::targetError(const ExportSettings &s) {
    if(s.target.isEmpty() || !s.target.endsWith(".mp4",Qt::CaseInsensitive))return "輸出路徑必須使用 .mp4";
    const QFileInfo target(s.target);
#ifdef Q_OS_WIN
    if(target.fileName().contains(':') || target.fileName().endsWith(' ') || target.fileName().endsWith('.'))return "輸出檔名不支援 Windows 資料流或尾端空白／句點";
#endif
    if(target.isSymLink() || target.isDir())return "輸出目標不可為符號連結或資料夾";
    if(sameFile(s.source,s.target))return "不得覆寫來源影片";
    for(const auto &path:s.protectedPaths)
        if(!path.isEmpty() && sameFile(path,s.target))return "不得覆寫目前專案或字幕檔";
    if(target.exists() && !s.overwrite)return "目標已存在，必須先確認覆寫";
    return {};
}
void VideoExporter::reportProgress(int value) {
    value=qBound(lastProgress,value,100);
    if(value!=lastProgress){lastProgress=value;emit progress(value);}
}
static QString assTime(qint64 ms) {
    const qint64 cs=(ms+5)/10;
    return QString("%1:%2:%3.%4").arg(cs/360000).arg(cs/6000%60,2,10,QChar('0')).arg(cs/100%60,2,10,QChar('0')).arg(cs%100,2,10,QChar('0'));
}
static QString escapeAss(QString text) {
    text.replace("\r\n","\n"); text.replace('\r','\n');
    text.replace('\n',QStringLiteral("\\N"));
    return text;
}
QString VideoExporter::ass(const QVector<SubtitleItem> &cues, const QVector<SubtitleTrack> &tracks, const ExportSettings &s, QString &error, const std::atomic_bool *cancel) {
    error.clear();
    if(s.resolution.width()<=0 || s.resolution.height()<=0) { error="影片尺寸無效"; return {}; }
    const int w=s.resolution.width(), h=s.resolution.height();
    const int font=qMax(8,qRound(s.fontSize*h/1080.0)), gap=qMax(4,font/4), margin=qMax(8,h/25);
    if(w<=2*margin || h<=2*margin){error="影片尺寸不足以容納字幕安全邊界";return {};}
    QFont f("sans-serif"); f.setPixelSize(font); QFontMetricsF metrics(f);
    struct Cue { SubtitleItem cue; int track; int height; int row; qint64 originalStart; };
    QVector<Cue> items;
    int documentRow=0;
    for(auto cue:cues) {
        if(cancel && cancel->load()) {error="已取消字幕準備";return {};}
        const int row=documentRow++;const auto originalStart=cue.startMs;
        cue.startMs=qMax(qint64(0),cue.startMs);
        if (s.videoEnd > 0) cue.endMs=qMin(s.videoEnd,cue.endMs);
        if(cue.startMs>=cue.endMs || cue.text.isEmpty())continue;
        int track=subtitleTrackIndex(tracks,cue.trackId);
        if(track<0) {error="字幕軌道不存在";return {};}
        QString text=cue.text; text.replace("\r\n","\n");text.replace('\r','\n');
        // Reject only literals libass can interpret as instructions; never silently replace Unicode.
        if(text.contains('{') || text.contains('}') || text.contains(QRegularExpression(R"(\\[Nnh])"))) {
            error="字幕包含 目前輸出器無法安全逐字保留的大括號或反斜線 N/n/h 序列；請調整文字後重試（原專案未修改）";
            return {};
        }
        for(QChar ch:text) if((ch.unicode()<32 && ch!='\n') || ch==QChar(0x2028) || ch==QChar(0x2029)) {
            error="字幕包含無法安全輸出的控制字元；請調整文字後重試";return {};
        }
        QStringList wrapped; int lines=0;
        for(const auto &paragraph:text.split('\n')) {
            if(cancel && cancel->load()){error="已取消字幕準備";return {};}
            if(paragraph.isEmpty()){wrapped<<QString();++lines;continue;}
            QTextLayout layout(paragraph,f);
            QTextOption option;option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);layout.setTextOption(option);
            layout.beginLayout();
            while(true) {
                auto line=layout.createLine();if(!line.isValid())break;
                line.setLineWidth(w-2*margin);
                if(line.naturalTextWidth()>w-2*margin){layout.endLayout();error="單一字元超出可用字幕寬度";return {};}
                const auto part=paragraph.mid(line.textStart(),line.textLength());
                if(part.endsWith(QChar(92))){layout.endLayout();error="反斜線位於換行邊界，無法安全輸出；請調整文字";return {};}
                wrapped<<part;++lines;
                if(cancel && cancel->load()){layout.endLayout();error="已取消字幕準備";return {};}
            }
            layout.endLayout();
        }
        cue.text=wrapped.join('\n');
        items.push_back({cue,track,qCeil(metrics.height()*1.25)*lines+gap,row,originalStart});
    }
    std::stable_sort(items.begin(),items.end(),[](const Cue &a,const Cue &b){return subtitlePriorityBefore(a.track,a.originalStart,a.row,b.track,b.originalStart,b.row);});
    QString out=QString("[Script Info]\nScriptType: v4.00+\nPlayResX: %1\nPlayResY: %2\nWrapStyle: 2\n[V4+ Styles]\nFormat: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\nStyle: Default,sans-serif,%3,&H00FFFFFF,&H00FFFFFF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,0,8,0,0,0,1\n[Events]\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n").arg(w).arg(h).arg(font);
    // Events update only changed cues; traversal is limited to the active set.
    struct Event { qint64 time; int index; bool start; };
    QVector<Event> changes;
    for(int i=0;i<items.size();++i) {
        changes.push_back({items[i].cue.startMs,i,true});
        changes.push_back({items[i].cue.endMs,i,false});
    }
    std::sort(changes.begin(),changes.end(),[](const Event &a,const Event &b){
        if(a.time!=b.time)return a.time<b.time;
        return a.start<b.start; // Ends before starts at half-open boundaries.
    });
    struct Run { qint64 start,end; int y; };
    std::map<int,Run> runs;
    std::set<int> active;
    auto flush=[&](int index,const Run &run){
        out+=QString("Dialogue: 0,%1,%2,Default,,0,0,0,,{\\an8\\pos(%3,%4)}%5\n")
            .arg(assTime(run.start),assTime(run.end)).arg(w/2).arg(run.y).arg(escapeAss(items[index].cue.text));
    };
    int total=0;
    for(int e=0;e<changes.size();) {
        if(cancel && cancel->load()){error="已取消字幕準備";return {};}
        const auto time=changes[e].time;
        do {
            const auto change=changes[e++];
            if(change.start){active.insert(change.index);total+=items[change.index].height;}
            else {active.erase(change.index);total-=items[change.index].height;}
        }while(e<changes.size() && changes[e].time==time);
        if(total>h-2*margin){error="同時顯示的字幕空間不足，請縮小字型或調整字幕";return {};}
        const auto next=e<changes.size()?changes[e].time:time;
        if(!active.empty() && assTime(time)==assTime(next)){error="字幕事件短於 ASS 時間精度，請調整時間後重試";return {};}
        std::map<int,Run> nextRuns;
        int y=h-margin-total;
        for(int index:active){
            const auto previous=runs.find(index);
            if(previous!=runs.end() && previous->second.y==y && previous->second.end==time){
                auto run=previous->second;run.end=next;nextRuns.emplace(index,run);runs.erase(previous);
            }else nextRuns.emplace(index,Run{time,next,y});
            y+=items[index].height;
        }
        for(const auto &entry:runs)flush(entry.first,entry.second);
        runs=std::move(nextRuns);
    }
    for(const auto &entry:runs)flush(entry.first,entry.second);
    return out;
}
namespace {
bool readTime(const QJsonObject &object, const char *secondsKey, const char *ticksKey,
              bool positive, qint64 &ms)
{
    auto acceptable = [positive](double seconds) {
        return std::isfinite(seconds) && std::abs(seconds) < 3600000000.0
            && (!positive || seconds >= 0.0005);
    };
    bool ok = false;
    double seconds = object[QLatin1String(secondsKey)].toVariant().toDouble(&ok);
    if (!ok || !acceptable(seconds)) {
        if (!ticksKey) return false;
        const auto base = object["time_base"].toString().split('/');
        if (base.size() != 2) return false;
        bool numeratorOk = false, denominatorOk = false, ticksOk = false;
        const auto numerator = base[0].toLongLong(&numeratorOk);
        const auto denominator = base[1].toLongLong(&denominatorOk);
        const auto ticks = object[QLatin1String(ticksKey)].toVariant().toLongLong(&ticksOk);
        if (!numeratorOk || !denominatorOk || !ticksOk || numerator <= 0 || denominator <= 0)
            return false;
        seconds = double(ticks) * (double(numerator) / double(denominator));
        if (!acceptable(seconds)) return false;
    }
    ms = qRound64(seconds * 1000);
    return true;
}
}

bool VideoExporter::parseProbe(const QByteArray &bytes, ExportMediaInfo &output, QString &error) {
    error.clear();QJsonParseError parse;
    const auto doc=QJsonDocument::fromJson(bytes,&parse);
    if(parse.error!=QJsonParseError::NoError || !doc.isObject()){error="ffprobe 回傳無效 JSON";return false;}
    ExportMediaInfo info;
    const auto root=doc.object();
    for(const auto &value:root["streams"].toArray()) {
        const auto stream=value.toObject();const auto type=stream["codec_type"].toString();
        const int index=stream["index"].toInt(-1);if(index<0)continue;
        if(type=="audio" && stream["sample_rate"].toString().toInt()>0 && stream["channels"].toInt()>0) {
            info.audioStreams<<index;
            ExportAudioInfo audio;audio.index=index;
            const auto tags=stream["tags"].toObject();audio.language=tags["language"].toString();audio.title=tags["title"].toString();
            audio.hasStart = readTime(stream, "start_time", "start_pts", false, audio.start);
            audio.hasDuration = readTime(stream, "duration", "duration_ts", true, audio.duration);
            info.audioDetails<<audio;
        }
        if(type!="video" || info.videoStream>=0 || stream["disposition"].toObject()["attached_pic"].toInt()!=0)continue;
        int width=stream["width"].toInt(),height=stream["height"].toInt();
        if(width<=0 || height<=0 || width>32768 || height>32768)continue;
        double sar=1;const auto ratio=stream["sample_aspect_ratio"].toString().split(':');
        if(ratio.size()==2 && ratio[1].toDouble()>0 && ratio[0].toDouble()>0)sar=ratio[0].toDouble()/ratio[1].toDouble();
        double aspect=double(width)*sar/height;
        double rotation=stream["tags"].toObject()["rotate"].toString().toDouble();
        for(const auto &side:stream["side_data_list"].toArray())if(side.toObject().contains("rotation"))rotation=side.toObject()["rotation"].toDouble();
        if(!std::isfinite(rotation) || std::abs(rotation)>360000){error="無效旋轉資訊";return false;}
        const int angle=(qRound(rotation)%360+360)%360;
        if(angle%90!=0){error="暫不支援非直角旋轉影片";return false;}
        if(angle==90 || angle==270){std::swap(width,height);aspect=1/aspect;}
        if(!std::isfinite(aspect) || aspect<=0){error="無效影片長寬比";return false;}
        info.resolution={width+(width%2),height+(height%2)};info.displayAspect=aspect;info.videoStream=index;
        info.hasVideoStart = readTime(stream, "start_time", "start_pts", false, info.videoStart);
        info.hasVideoDuration = readTime(stream, "duration", "duration_ts", true, info.duration);
    }
    if(info.videoStream<0){error="無有效影片流（封面圖片不作為影片）";return false;}
    const auto format = root["format"].toObject();
    readTime(format, "duration", nullptr, true, info.containerDuration);
    info.hasOrigin = readTime(format, "start_time", nullptr, false, info.origin);
    output=info;return true;
}
QStringList VideoExporter::arguments(const ExportSettings &s,const QString &output) {
    // Normalize once at input, to the same media-relative clock used by the editor and ASS.
    QStringList a={"-nostdin","-n","-xerror","-abort_on","empty_output+empty_output_stream","-copyts","-start_at_zero","-i",s.source,"-map",QString("0:%1").arg(s.videoStream)};
    if(s.audioStream>=0)a<<"-map"<<QString("0:%1").arg(s.audioStream);
    QString filters="pad=ceil(iw/2)*2:ceil(ih/2)*2";
    if(s.displayAspect>0)filters+=",setdar="+QString::number(s.displayAspect,'g',12);
    filters+=",ass=subtitles.ass";
    a<<"-vf"<<filters<<"-c:v"<<"libx264"<<"-pix_fmt"<<"yuv420p"<<"-crf"<<QString::number(s.crf)<<"-preset"<<"medium";
    if(s.audioStream>=0)a<<"-c:a"<<"aac";else a<<"-an";
    a<<"-fps_mode:v:0"<<"passthrough"<<"-avoid_negative_ts"<<"disabled";
    a<<"-metadata:s:v:0"<<"rotate=0"<<"-progress"<<"pipe:1"<<"-nostats"<<"-movflags"<<"+faststart"<<"-f"<<"mp4"<<output;
    return a;
}
int VideoExporter::progressValue(const QByteArray &line,qint64 duration) {
    if(!line.startsWith("out_time_us=") || duration<=0)return -1;
    bool ok=false; qint64 us=line.mid(12).trimmed().toLongLong(&ok);
    return ok?int(qBound(0.0,double(us)/double(duration)/10.0,99.0)):-1;
}
VideoExporter::VideoExporter(QObject *parent):QObject(parent) {
    watchdog=new QTimer(this);watchdog->setSingleShot(true);
    connect(watchdog,&QTimer::timeout,this,[this]{diagnostics="外部工具無回應或長時間沒有時間戳進展，已中止";process.kill();});
    connect(&process,&QProcess::readyReadStandardError,this,[this]{diagnostics+=process.readAllStandardError();diagnostics=diagnostics.right(16384);});
    connect(&process,&QProcess::readyReadStandardOutput,this,&VideoExporter::consumeOutput);
    connect(&process,&QProcess::errorOccurred,this,[this](QProcess::ProcessError e){if(e==QProcess::FailedToStart)complete(false,"外部工具無法啟動："+process.errorString());});
    connect(&process,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,&VideoExporter::processFinished);
}
void VideoExporter::consumeOutput() {
    const auto data=process.readAllStandardOutput();
    if(!active)return;
    if(stage!=Stage::Encoding && stage!=Stage::Decode){capabilities+=data;if(capabilities.size()>16*1024*1024){diagnostics="工具輸出過大";process.kill();}return;}
    pending+=data;int i;
    while((i=pending.indexOf('\n'))>=0){
        const auto line=pending.left(i);pending.remove(0,i+1);
        if (line.startsWith("frame=")) {
            bool ok = false;
            const auto frames = line.mid(6).trimmed().toLongLong(&ok);
            if (ok) processFrames = frames;
        }
        if(line.startsWith("out_time_us=")){
            bool ok=false;const auto timestamp=line.mid(12).trimmed().toLongLong(&ok);
            if(ok && timestamp>lastProcessTime){lastProcessTime=timestamp;watchdog->start(inactivityTimeout(QFileInfo(stage==Stage::Decode?tempOutput:settings.source).size(),settings.duration));}
        }
        const int p=progressValue(line,settings.duration);
        if(p>=0)reportProgress(stage==Stage::Encoding?10+p*65/99:80+p*17/99);
    }
    if(pending.size()>65536)pending.clear();
}
void VideoExporter::processFinished(int code,QProcess::ExitStatus exitStatus) {
    watchdog->stop();if(!active)return;
    consumeOutput();diagnostics+=process.readAllStandardError();
    if(cancelled){complete(false,"已取消輸出");return;}
    if(code!=0 || exitStatus!=QProcess::NormalExit){complete(false,"外部工具失敗（檢查影片、空間及權限）：\n"+QString::fromUtf8(diagnostics));return;}
    if (!sourceUnchanged()) { complete(false,"來源影片已變更，請重新探測及確認音軌"); return; }
    if(stage==Stage::SourceProbe){
        ExportMediaInfo media;QString error;
        if(!parseProbe(capabilities,media,error)){complete(false,error);return;}
        media.source = probedSource;
        if(inspectionOnly){const auto serial=jobSerial;complete(true,"來源資訊已讀取");if(jobSerial==serial && !active)emit mediaReady(media);return;}
        sourceMedia = media;
        settings.resolution = media.resolution;
        settings.displayAspect = media.displayAspect;
        settings.videoStream = media.videoStream;
        // Only the video stream can bound ASS cues. The container is a progress estimate.
        settings.videoEnd = media.hasVideoDuration && media.hasVideoStart && media.hasOrigin
                          ? qMax(qint64(0), media.videoStart - media.origin + media.duration) : 0;
        if (media.containerDuration > 0) settings.duration = media.containerDuration;
        else if (settings.duration <= 0) settings.duration = settings.videoEnd;
        settings.audioStream = -1;
        if (settings.selectedAudioStream >= 0) {
            if (!media.audioStreams.contains(settings.selectedAudioStream)) {
                complete(false,"選取的音訊 stream index 不存在或無效，請重新讀取音軌");
                return;
            }
            settings.audioStream = settings.selectedAudioStream;
        } else if (settings.selectedAudioStream == -1 && !media.audioStreams.isEmpty()) {
            settings.audioStream = media.audioStreams.first();
        }
        reportProgress(3);
        stage=Stage::Encoders;emit statusChanged("檢查 FFmpeg…");launch({"-hide_banner","-encoders"});return;
    }
    if(stage==Stage::Encoders){if(!capabilities.contains("libx264") || (settings.audioStream>=0 && !capabilities.contains(" aac "))){complete(false,"FFmpeg 缺少 libx264 或 AAC 編碼器");return;}stage=Stage::Filters;launch({"-hide_banner","-filters"});return;}
    if(stage==Stage::Filters){if(!capabilities.contains(" ass ") || !capabilities.contains(" pad ") || !capabilities.contains(" setdar ")){complete(false,"FFmpeg 缺少 ass、pad 或 setdar 濾鏡");return;}reportProgress(5);prepareSubtitles();return;}
    if(stage==Stage::Encoding){encodedFrames=processFrames;stage=Stage::OutputProbe;emit statusChanged("驗證容器與串流資訊（完整讀取在解碼階段進行）…");reportProgress(76);launch({"-v","error","-show_streams","-show_format","-of","json",tempOutput});return;}
    if(stage==Stage::OutputProbe){
        ExportMediaInfo media;QString error;
        const auto root=QJsonDocument::fromJson(capabilities).object();const auto format=root["format"].toObject()["format_name"].toString();
        if(!diagnostics.trimmed().isEmpty() || !parseProbe(capabilities,media,error) || !format.split(',').contains("mp4") || media.resolution!=settings.resolution || (sourceMedia.hasVideoDuration && (!media.hasVideoDuration || qAbs(media.duration-sourceMedia.duration)>qMax(qint64(500),sourceMedia.duration/10000))) || (settings.audioStream>=0 && media.audioStreams.isEmpty())) {complete(false,"輸出影片容器、串流或時長驗證失敗："+error+QString::fromUtf8(diagnostics));return;}
        bool validVideo=false;for(const auto &v:root["streams"].toArray()){auto stream=v.toObject();if(stream["index"].toInt(-1)==media.videoStream)validVideo= stream["codec_name"]=="h264" && stream["pix_fmt"]=="yuv420p";if(stream["codec_type"]=="audio" && stream["codec_name"]!="aac"){complete(false,"輸出音訊編碼驗證失敗");return;}}
        if(settings.audioStream<0 && !media.audioStreams.isEmpty()){complete(false,"靜音輸出包含非預期音訊");return;}
        if(std::abs(media.displayAspect-settings.displayAspect)>settings.displayAspect*0.005){complete(false,"輸出長寬比驗證失敗");return;}
        if(!validVideo){complete(false,"輸出影片編碼或像素格式無效");return;}
        const auto timing=timingError(sourceMedia,media,settings.audioStream);
        if(!timing.isEmpty()){complete(false,timing);return;}
        stage=Stage::Decode;emit statusChanged("完整解碼驗證中，可取消；進度依已解碼時間計算…");reportProgress(80);launch({"-abort_on","empty_output+empty_output_stream","-progress","pipe:1","-nostats","-v","error","-xerror","-nostdin","-i",tempOutput,"-map","0:V:0","-map","0:a?","-fps_mode:v:0","passthrough","-f","null","-"});return;
    }
    if (stage == Stage::Decode) {
        if (!diagnostics.trimmed().isEmpty() || encodedFrames <= 0 || processFrames != encodedFrames) {
            complete(false,"輸出影片完整解碼或影格數驗證失敗："+QString::fromUtf8(diagnostics));
            return;
        }
        commitOutput();
    }
}
QString VideoExporter::fileIdentity(const QString &path) {
#ifdef Q_OS_WIN
    const auto native=QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath());
    HANDLE file=CreateFileW(reinterpret_cast<LPCWSTR>(native.utf16()),FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,nullptr);
    if(file==INVALID_HANDLE_VALUE)return {};
    BY_HANDLE_FILE_INFORMATION info{};const bool ok=GetFileInformationByHandle(file,&info)!=0;CloseHandle(file);
    if(!ok)return {};
    return QString("%1:%2:%3").arg(info.dwVolumeSerialNumber).arg(info.nFileIndexHigh).arg(info.nFileIndexLow);
#else
    const auto name=QFile::encodeName(path);struct stat info{};
    if(::stat(name.constData(),&info)!=0)return {};
    return QString("%1:%2").arg(qulonglong(info.st_dev)).arg(qulonglong(info.st_ino));
#endif
}
SourceFileSnapshot VideoExporter::sourceSnapshot(const QString &path) {
    QFileInfo info(path);
    info.stat();
    if (!info.isFile()) return {};
    const auto canonical = info.canonicalFilePath();
    const auto identity = fileIdentity(canonical);
    if (canonical.isEmpty() || identity.isEmpty() || fileIdentity(path) != identity) return {};
    return {canonical, identity, info.size(), info.lastModified()};
}

bool VideoExporter::sourceUnchanged() const {
    return probedSource.isValid() && sourceSnapshot(settings.source) == probedSource;
}

QString VideoExporter::successMessage() const {
    return sourceMedia.hasVideoDuration ? QStringLiteral("影片輸出完成")
         : QStringLiteral("影片輸出完成（來源影片流時長未知，已執行完整解碼與影格數驗證）");
}

bool VideoExporter::targetUnchanged() const {
    QFileInfo info(settings.target);
    return !parentIdentity.isEmpty() && fileIdentity(targetParent)==parentIdentity
        && info.dir().canonicalPath()==targetParent && info.exists()==targetExisted
        && (!targetExisted || (!targetIdentity.isEmpty() && fileIdentity(settings.target)==targetIdentity && info.size()==targetSize && info.lastModified()==targetModified))
        && targetError(settings).isEmpty();
}
void VideoExporter::commitOutput(CommitMode mode) {
    if(!active || commitStarted || published)return;
    commitStarted=true;
    const auto serial=jobSerial;
    if(cancelled){complete(false,"已取消輸出");return;}
    if(!targetUnchanged()){complete(false,"目標檔案在輸出期間改變，請重新確認");return;}
    stage=Stage::Commit;emit statusChanged("提交影片…");reportProgress(98);
    // QProgressDialog::setValue may run nested GUI events. Revalidate after notifying it.
    if(!active || jobSerial!=serial || published)return;
    if(cancelled){complete(false,"已取消輸出");return;}
    if (!sourceUnchanged()) { complete(false,"來源影片已變更，請重新探測及確認音軌"); return; }
    if(!targetUnchanged()){complete(false,"提交前目標已變更");return;}
    // Publish on the same filesystem without overwriting a newly appeared target.
    if(!targetExisted){
#ifdef Q_OS_WIN
        const bool publicationSucceeded=MoveFileExW(reinterpret_cast<LPCWSTR>(tempOutput.utf16()),reinterpret_cast<LPCWSTR>(settings.target.utf16()),0)!=0;
#else
        const auto from=QFile::encodeName(tempOutput),to=QFile::encodeName(settings.target);
        const bool publicationSucceeded=::link(from.constData(),to.constData())==0;
        if(publicationSucceeded)::unlink(from.constData());
#endif
        if(!publicationSucceeded){complete(false,"無法安全提交新目標，檔案可能已出現或檔案系統不支援原子提交");return;}
        published=true;reportProgress(100);complete(true,successMessage());return;
    }
        if(!targetUnchanged()){complete(false,"輸出路徑衝突，未覆寫檔案");return;}
    // Same-volume local atomic replacement reuses the encoded temporary file.
#ifdef Q_OS_WIN
    const auto storage=QStorageInfo(targetParent);
    const auto type=storage.fileSystemType().toLower();
    const auto root=QDir::toNativeSeparators(storage.rootPath());
    const bool nativeReplace=storage.isValid() && storage.isReady() && GetDriveTypeW(reinterpret_cast<LPCWSTR>(root.utf16()))==DRIVE_FIXED && (type=="ntfs" || type=="refs")
        && !QDir::toNativeSeparators(targetParent).startsWith("\\\\");
    if (mode == CommitMode::AtomicReplace || (mode == CommitMode::Automatic && nativeReplace)) {
        if(!active || jobSerial!=serial || cancelled || published || !targetUnchanged()){complete(false,"提交前工作或目標狀態已變更");return;}
        const bool moved=MoveFileExW(reinterpret_cast<LPCWSTR>(tempOutput.utf16()),reinterpret_cast<LPCWSTR>(settings.target.utf16()),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=0;
        if(!moved){complete(false,"原子替換失敗；既有目標保留，請檢查權限或其他程式的檔案鎖定");return;}
        published=true;reportProgress(100);complete(true,successMessage());return;
    }
#else
    if (mode != CommitMode::SaveFile) {
        if(!active || jobSerial!=serial || cancelled || published || !targetUnchanged()){complete(false,"提交前工作或目標狀態已變更");return;}
        const auto from=QFile::encodeName(tempOutput),to=QFile::encodeName(settings.target);
        if(std::rename(from.constData(),to.constData())!=0){complete(false,"原子替換失敗，既有目標保留");return;}
        published=true;reportProgress(100);complete(true,successMessage());return;
    }
#endif
        // Commit in bounded asynchronous chunks so cancellation and GUI events remain responsive.
        auto output=std::make_shared<QSaveFile>(settings.target); output->setDirectWriteFallback(false);
        if(!output->open(QIODevice::WriteOnly)){complete(false,"無法建立目標檔案："+output->errorString());return;}
        auto source=std::make_shared<QFile>(tempOutput);
        if(!source->open(QIODevice::ReadOnly)){complete(false,"無法讀取暫存影片");return;}
        auto timer=new QTimer(this);copyTimer=timer;
        connect(timer,&QTimer::timeout,this,[this,output,source,timer,serial]{
            if(!active || jobSerial!=serial || published){source->close();output->cancelWriting();timer->stop();timer->deleteLater();return;}
            if(cancelled){source->close();output->cancelWriting();timer->stop();timer->deleteLater();complete(false,"已取消輸出");return;}
            auto bytes=source->read(1024*1024);
            if(source->error()!=QFile::NoError || output->write(bytes)!=bytes.size()){source->close();output->cancelWriting();timer->stop();timer->deleteLater();complete(false,"提交失敗：磁碟空間或寫入權限不足");return;}
            if(source->atEnd()){source->close();timer->stop();timer->deleteLater();if(!sourceUnchanged() || !targetUnchanged()){output->cancelWriting();complete(false,"提交前來源或目標已變更，請重新確認");return;}if(cancelled){output->cancelWriting();complete(false,"已取消輸出");return;}if(!output->commit()){complete(false,"目標檔案提交失敗："+output->errorString());return;}published=true;reportProgress(100);complete(true,successMessage());}
        });timer->start(0);

}
void VideoExporter::launch(const QStringList &args) {
    if(!active || published)return;
    if(cancelled){complete(false,"已取消輸出");return;}
    if ((stage == Stage::SourceProbe || stage == Stage::Encoding) && !sourceUnchanged()) {
        complete(false,"來源影片已變更，請重新探測及確認音軌");
        return;
    }
    processFrames=-1;capabilities.clear();diagnostics.clear();pending.clear();lastProcessTime=-1;process.setWorkingDirectory(temp->path());
    const auto serial=jobSerial;const auto launchingStage=stage;
    process.start((stage==Stage::SourceProbe || stage==Stage::OutputProbe)?probeExecutable:settings.executable,args);
    if(!active || jobSerial!=serial || stage!=launchingStage)return;
    watchdog->start((stage==Stage::Encoding || stage==Stage::Decode)?inactivityTimeout(QFileInfo(stage==Stage::Decode?tempOutput:settings.source).size(),settings.duration):30000);
}
void VideoExporter::start(const ExportSettings &s,const QVector<SubtitleItem> &cues,const QVector<SubtitleTrack> &tracks){
    if(active || subtitleThread || copyTimer || process.state()!=QProcess::NotRunning)return;
    ++jobSerial;inspectionOnly=false;commitStarted=false;published=false;
    active=true;cancelled=false;stage=Stage::Encoders;settings=s;pending.clear();
    lastProgress=0;
    settings.source=QFileInfo(s.source).absoluteFilePath();settings.target=normalizedTarget(s.target);
    const auto pathError=targetError(settings);
    if(!pathError.isEmpty()){complete(false,pathError);return;}
    const QFileInfo destination(settings.target);
    targetExisted=destination.exists();targetSize=destination.size();targetModified=destination.lastModified();targetParent=destination.dir().canonicalPath();
    parentIdentity=fileIdentity(targetParent);targetIdentity=targetExisted?fileIdentity(settings.target):QString();
    if(parentIdentity.isEmpty() || (targetExisted && targetIdentity.isEmpty())){complete(false,"無法確認輸出目錄或目標檔案身分");return;}
    settings.executable=resolveExecutable(s.executable);
    if(settings.executable.isEmpty()){complete(false,"找不到 FFmpeg。請安裝含 libx264、AAC、libass 的 FFmpeg，加入 PATH 或在輸出設定指定執行檔。參閱 doc/guide/README.md。");return;}
    if(!QFileInfo(s.source).isFile() || sameFile(s.source,s.target) || s.target.isEmpty() || (QFileInfo::exists(s.target)&&!s.overwrite) || (std::find(std::begin(exportQualityCrfs),std::end(exportQualityCrfs),s.crf)==std::end(exportQualityCrfs)) || s.fontSize<12 || s.fontSize>96){complete(false,"來源、輸出路徑或設定無效，禁止覆寫來源影片");return;}
    temp=std::make_unique<QTemporaryDir>(QFileInfo(settings.target).absolutePath()+"/.subtitle-export-XXXXXX");
    if(!temp->isValid()){complete(false,"輸出資料夾不存在或無寫入權限");return;}
    cueSnapshot=cues;trackSnapshot=tracks;
    probeExecutable=resolveProbe(settings.executable);
    if(probeExecutable.isEmpty()){complete(false,"找不到 ffprobe，請安裝與 FFmpeg 相同套件並加入 PATH 或放在同一資料夾");return;}
    probedSource = sourceSnapshot(settings.source);
    if (!probedSource.isValid() || probedSource != s.confirmedSource) {
        complete(false,"來源影片已變更，請重新探測及確認音軌");
        return;
    }
    stage=Stage::SourceProbe;emit progress(0);emit statusChanged("讀取影片資訊…");
    launch({"-v","error","-show_streams","-show_format","-of","json",settings.source});
}
void VideoExporter::prepareSubtitles() {
    stage=Stage::Subtitles;reportProgress(7);emit statusChanged("準備字幕…");
    if(!active || published)return;
    if(cancelled){complete(false,"已取消輸出");return;}
    struct Result { QString error; };
    auto result=std::make_shared<Result>();
    stopGeneration=std::make_shared<std::atomic_bool>(false);
    const auto stop=stopGeneration;
    const auto snapshot=settings;
    const auto serial=jobSerial;
    const auto subtitlePath=temp->filePath("subtitles.ass");
    subtitleThread=QThread::create([snapshot,cues=cueSnapshot,tracks=trackSnapshot,stop,result,subtitlePath]{
        try {
            auto text=ass(cues,tracks,snapshot,result->error,stop.get());
            if(!result->error.isEmpty() || stop->load())return;
            QFile file(subtitlePath);const auto bytes=text.toUtf8();
            if(!file.open(QIODevice::WriteOnly) || file.write(bytes)!=bytes.size() || !file.flush())
                result->error="字幕暫存檔寫入失敗："+file.errorString();
        }catch(...){result->error="字幕準備失敗：記憶體不足或文字處理錯誤";}
    });
    connect(subtitleThread,&QThread::finished,this,[this,result,serial]{
        if(jobSerial!=serial || !active)return;
        subtitleThread->deleteLater();subtitleThread=nullptr;stopGeneration.reset();
        if(cancelled){complete(false,"已取消輸出");return;}
        if(!result->error.isEmpty()){complete(false,result->error);return;}
        if (!sourceUnchanged()) { complete(false,"來源影片已變更，請重新探測及確認音軌"); return; }
        tempOutput=temp->filePath("video.mp4");stage=Stage::Encoding;emit statusChanged("編碼影片…");reportProgress(10);launch(arguments(settings,tempOutput));
    });
    subtitleThread->start();
}
void VideoExporter::cancel(){if(!active || published)return;cancelled=true;if(stopGeneration)stopGeneration->store(true);if(process.state()!=QProcess::NotRunning)process.kill();}
void VideoExporter::complete(bool ok,const QString &message){
    if(!active)return;watchdog->stop();
    if(copyTimer){copyTimer->stop();copyTimer->disconnect(this);copyTimer->deleteLater();copyTimer=nullptr;}
    cueSnapshot.clear();trackSnapshot.clear();active=false;
    QString finalMessage=message;
    if(temp && !temp->remove())finalMessage+="\n暫存檔清理失敗，請檢查："+temp->path();
    temp.reset();emit finished(ok,finalMessage);
}

VideoExporter::~VideoExporter(){
    if(copyTimer){copyTimer->stop();delete copyTimer;copyTimer=nullptr;}
    if(stopGeneration)stopGeneration->store(true);
    if(subtitleThread){subtitleThread->disconnect(this);subtitleThread->wait();delete subtitleThread;subtitleThread=nullptr;}
    process.disconnect(this);
    if(process.state()!=QProcess::NotRunning){process.kill();process.waitForFinished(3000);}
}

QString VideoExporter::resolveProbe(const QString &executable) {
    const auto program=resolveExecutable(executable);if(program.isEmpty())return {};
    const auto sibling=QDir(QFileInfo(program).absolutePath()).filePath(
#ifdef Q_OS_WIN
        "ffprobe.exe"
#else
        "ffprobe"
#endif
    );
    const auto resolved=resolveExecutable(sibling);
    return resolved.isEmpty()?QStandardPaths::findExecutable("ffprobe"):resolved;
}
void VideoExporter::inspect(const QString &source,const QString &executable) {
    if(active || subtitleThread || copyTimer || process.state()!=QProcess::NotRunning)return;
    ++jobSerial;active=true;cancelled=false;published=false;commitStarted=false;inspectionOnly=true;
    settings={};settings.source=QFileInfo(source).absoluteFilePath();settings.executable=resolveExecutable(executable);
    if(settings.executable.isEmpty()){complete(false,"找不到指定的 FFmpeg，請修正位置後重新讀取音軌");return;}
    probeExecutable=resolveProbe(settings.executable);
    if(probeExecutable.isEmpty()){complete(false,"找不到 FFmpeg／ffprobe，請設定完整套件位置後重新讀取音軌");return;}
    temp=std::make_unique<QTemporaryDir>();
    if(!temp->isValid()){complete(false,"無法建立探測暫存目錄");return;}
    probedSource = sourceSnapshot(settings.source);
    if (!probedSource.isValid()) { complete(false,"無法識別來源影片"); return; }
    stage=Stage::SourceProbe;launch({"-v","error","-show_streams","-show_format","-of","json",settings.source});
}

int VideoExporter::inactivityTimeout(qint64 bytes,qint64 duration) {
    // Larger/longer media may take longer between timestamp advances; keep a finite bound.
    const qint64 seconds=120+qMax(qint64(0),bytes)/(256*1024*1024)+qMax(qint64(0),duration)/3600000*30;
    return int(qBound(qint64(120),seconds,qint64(900))*1000);
}
QString VideoExporter::timingError(const ExportMediaInfo &source,const ExportMediaInfo &output,int audioStream) {
    constexpr qint64 tolerance=250; // Timestamp/encoder priming tolerance, not perceptual sync proof.
    if(source.hasOrigin && source.hasVideoStart && (!output.hasVideoStart || qAbs(output.videoStart-(source.videoStart-source.origin))>tolerance))
        return "輸出影像起始時間與來源時間基準不符";
    if(audioStream<0)return {};
    const ExportAudioInfo *original=nullptr;
    for(const auto &audio:source.audioDetails)if(audio.index==audioStream)original=&audio;
    if(!original || output.audioDetails.size()!=1)return "輸出音訊串流數目或來源選擇不符";
    const auto &audio=output.audioDetails.first();
    if(source.hasOrigin && original->hasStart && (!audio.hasStart || qAbs(audio.start-(original->start-source.origin))>tolerance))
        return "輸出音訊延遲與來源不符";
    if(original->hasDuration && (!audio.hasDuration || qAbs(audio.duration-original->duration)>qMax(tolerance,original->duration/10000)))
        return "輸出音訊持續時間與來源不符";
    if(source.hasVideoStart && original->hasStart && output.hasVideoStart && audio.hasStart
       && qAbs((audio.start-output.videoStart)-(original->start-source.videoStart))>tolerance)
        return "輸出音畫相對時間與來源不符";
    return {};
}

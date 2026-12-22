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
    auto key=[](const QString &p) { QFileInfo f(p); return f.exists()?f.canonicalFilePath():QDir::cleanPath(f.absoluteFilePath()); };
#ifdef Q_OS_WIN
    return key(a).compare(key(b), Qt::CaseInsensitive)==0;
#else
    return key(a)==key(b);
#endif
}
static QString assTime(qint64 ms) {
    const qint64 cs=(ms+5)/10;
    return QString("%1:%2:%3.%4").arg(cs/360000).arg(cs/6000%60,2,10,QChar('0')).arg(cs/100%60,2,10,QChar('0')).arg(cs%100,2,10,QChar('0'));
}
static QString escapeAss(QString text) {
    text.replace("\r\n","\n"); text.replace('\r','\n');
    // Fullwidth literal forms cannot introduce ASS override blocks or backslash escapes.
    text.replace('\\',QChar(0xff3c)); text.replace('{',QChar(0xff5b)); text.replace('}',QChar(0xff5d));
    text.replace('\n',QStringLiteral("\\N"));
    for (qsizetype i=0;i<text.size();++i) if(text[i].unicode()<32) text[i]=' ';
    return text;
}
QString VideoExporter::ass(const QVector<SubtitleItem> &cues, const QVector<SubtitleTrack> &tracks, const ExportSettings &s, QString &error) {
    error.clear();
    if(s.resolution.width()<=0 || s.resolution.height()<=0 || s.duration<=0) { error="影片尺寸或時間無效"; return {}; }
    const int w=s.resolution.width(), h=s.resolution.height();
    const int font=qMax(8,qRound(s.fontSize*h/1080.0)), gap=qMax(4,font/4), margin=qMax(8,h/25);
    QFont f("sans-serif"); f.setPixelSize(font); QFontMetricsF metrics(f);
    struct Cue { SubtitleItem cue; int track; int height; };
    QVector<Cue> items; QVector<qint64> events;
    for(auto cue:cues) {
        cue.startMs=qMax(qint64(0),cue.startMs); cue.endMs=qMin(s.duration,cue.endMs);
        if(cue.startMs>=cue.endMs || cue.text.isEmpty())continue;
        int track=subtitleTrackIndex(tracks,cue.trackId);
        if(track<0) {error="字幕軌道不存在";return {};}
        QString text=cue.text; text.replace("\r\n","\n");text.replace('\r','\n');
        int lines=0;
        for(const auto &line:text.split('\n')) {
            if(metrics.horizontalAdvance(line)>w-2*margin) {error="字幕過寬，請縮小字型或手動換行";return {};}
            ++lines;
        }
        items.push_back({cue,track,qCeil(metrics.height()*1.25)*lines+gap});
        events<<cue.startMs<<cue.endMs;
    }
    std::stable_sort(items.begin(),items.end(),[](const Cue &a,const Cue &b){return a.track!=b.track?a.track<b.track:a.cue.startMs<b.cue.startMs;});
    std::sort(events.begin(),events.end()); events.erase(std::unique(events.begin(),events.end()),events.end());
    QString out=QString("[Script Info]\nScriptType: v4.00+\nPlayResX: %1\nPlayResY: %2\nWrapStyle: 2\n[V4+ Styles]\nFormat: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\nStyle: Default,sans-serif,%3,&H00FFFFFF,&H00FFFFFF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,0,8,0,0,0,1\n[Events]\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n").arg(w).arg(h).arg(font);
    for(int e=0;e+1<events.size();++e) {
        QVector<const Cue*> visible; int total=0;
        for(const auto &item:items) if(item.cue.startMs<=events[e] && item.cue.endMs>events[e]) {visible<<&item;total+=item.height;}
        if(total>h-2*margin) {error="同時顯示的字幕空間不足，請縮小字型或調整字幕";return {};}
        if(!visible.isEmpty() && assTime(events[e])==assTime(events[e+1])) {error="字幕事件短於 ASS 時間精度，請調整時間後重試";return {};}
        int y=h-margin-total;
        for(const auto *item:visible) {
            if(assTime(events[e])!=assTime(events[e+1]))
                out+=QString("Dialogue: 0,%1,%2,Default,,0,0,0,,{\\an8\\pos(%3,%4)}%5\n").arg(assTime(events[e]),assTime(events[e+1])).arg(w/2).arg(y).arg(escapeAss(item->cue.text));
            y+=item->height;
        }
    }
    return out;
}
QStringList VideoExporter::arguments(const ExportSettings &s,const QString &output) {
    QStringList a={"-nostdin","-n","-i",s.source,"-map","0:v:0"};
    if(s.audio)a<<"-map"<<"0:a:0?";
    a<<"-vf"<<"ass=subtitles.ass"<<"-c:v"<<"libx264"<<"-crf"<<QString::number(s.crf)<<"-preset"<<"medium";
    if(s.audio)a<<"-c:a"<<"aac";else a<<"-an";
    a<<"-progress"<<"pipe:1"<<"-nostats"<<"-movflags"<<"+faststart"<<"-f"<<"mp4"<<output;
    return a;
}
int VideoExporter::progressValue(const QByteArray &line,qint64 duration) {
    if(!line.startsWith("out_time_us=") || duration<=0)return -1;
    bool ok=false; qint64 us=line.mid(12).trimmed().toLongLong(&ok);
    return ok?int(qBound(0.0,double(us)/double(duration)/10.0,99.0)):-1;
}
VideoExporter::VideoExporter(QObject *parent):QObject(parent) {
    watchdog=new QTimer(this); watchdog->setSingleShot(true);
    connect(watchdog,&QTimer::timeout,this,[this]{diagnostics="FFmpeg 功能檢查逾時";process.kill();});
    connect(&process,&QProcess::readyReadStandardError,this,[this]{diagnostics+=process.readAllStandardError();diagnostics=diagnostics.right(16384);});
    connect(&process,&QProcess::readyReadStandardOutput,this,[this]{
        auto data=process.readAllStandardOutput();
        if(stage<2) {capabilities+=data;return;}
        pending+=data; int i;
        while((i=pending.indexOf('\n'))>=0){auto line=pending.left(i);pending.remove(0,i+1);int p=progressValue(line,settings.duration);if(p>=0)emit progress(p);}
        if(pending.size()>65536)pending.clear();
    });
    connect(&process,&QProcess::errorOccurred,this,[this](QProcess::ProcessError e){if(e==QProcess::FailedToStart)complete(false,"FFmpeg 無法啟動："+process.errorString());});
    connect(&process,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[this](int code,QProcess::ExitStatus status){
        watchdog->stop(); if(!active)return;
        if(cancelled){complete(false,"已取消輸出");return;}
        if(code!=0 || status!=QProcess::NormalExit){complete(false,"FFmpeg 失敗（請檢查影片、磁碟空間及權限）：\n"+QString::fromUtf8(diagnostics));return;}
        if(stage==0){if(!capabilities.contains("libx264") || (settings.audio && !capabilities.contains(" aac "))){complete(false,"FFmpeg 缺少 libx264 或 AAC 編碼器");return;}stage=1;launch({"-hide_banner","-filters"});return;}
        if(stage==1){if(!capabilities.contains(" ass ")){complete(false,"FFmpeg 缺少 libass 的 ass 字幕濾鏡");return;}stage=2;launch(arguments(settings,tempOutput));return;}
        QFile input(tempOutput); char header[12]={};
        if(!input.open(QIODevice::ReadOnly) || input.read(header,12)!=12 || QByteArray(header+4,4)!="ftyp" || input.size()<32){input.close();complete(false,"暫存 MP4 無效");return;}
        input.close();
        if(sameFile(settings.source,settings.target) || (QFileInfo::exists(settings.target) && !settings.overwrite)){complete(false,"輸出路徑衝突，未覆寫檔案");return;}
        // Commit in bounded asynchronous chunks so cancellation and GUI events remain responsive.
        auto output=std::make_shared<QSaveFile>(settings.target); output->setDirectWriteFallback(false);
        if(!output->open(QIODevice::WriteOnly)){complete(false,"無法建立目標檔案："+output->errorString());return;}
        auto source=std::make_shared<QFile>(tempOutput);
        if(!source->open(QIODevice::ReadOnly)){complete(false,"無法讀取暫存影片");return;}
        auto timer=new QTimer(this);
        connect(timer,&QTimer::timeout,this,[this,output,source,timer]{
            if(cancelled){source->close();output->cancelWriting();timer->stop();timer->deleteLater();complete(false,"已取消輸出");return;}
            auto bytes=source->read(1024*1024);
            if(source->error()!=QFile::NoError || output->write(bytes)!=bytes.size()){output->cancelWriting();timer->deleteLater();complete(false,"提交失敗：磁碟空間或寫入權限不足");return;}
            if(source->atEnd()){source->close();timer->stop();timer->deleteLater();if(sameFile(settings.source,settings.target) || (!settings.overwrite && QFileInfo::exists(settings.target))){output->cancelWriting();complete(false,"提交前目標路徑發生衝突");return;}if(!output->commit()){complete(false,"目標檔案提交失敗："+output->errorString());return;}emit progress(100);complete(true,"影片輸出完成");}
        });timer->start(0);
    });
}
void VideoExporter::launch(const QStringList &args){capabilities.clear();diagnostics.clear();process.setWorkingDirectory(temp->path());process.start(settings.executable,args);if(stage<2)watchdog->start(15000);}
void VideoExporter::start(const ExportSettings &s,const QVector<SubtitleItem> &cues,const QVector<SubtitleTrack> &tracks){
    if(active)return;
    active=true;cancelled=false;stage=0;settings=s;pending.clear();
    settings.source=QFileInfo(s.source).absoluteFilePath();settings.target=QFileInfo(s.target).absoluteFilePath();
    settings.executable=resolveExecutable(s.executable);
    if(settings.executable.isEmpty()){complete(false,"找不到 FFmpeg。請安裝含 libx264、AAC、libass 的 FFmpeg，加入 PATH 或在輸出設定指定執行檔。參閱 doc/guide/README.md。");return;}
    if(!QFileInfo(s.source).isFile() || sameFile(s.source,s.target) || s.target.isEmpty() || (QFileInfo::exists(s.target)&&!s.overwrite) || (s.crf!=18&&s.crf!=23&&s.crf!=28) || s.fontSize<12 || s.fontSize>96){complete(false,"來源、輸出路徑或設定無效，禁止覆寫來源影片");return;}
    temp=std::make_unique<QTemporaryDir>(QFileInfo(settings.target).absolutePath()+"/.subtitle-export-XXXXXX");
    if(!temp->isValid()){complete(false,"輸出資料夾不存在或無寫入權限");return;}
    QString error;auto text=ass(cues,tracks,s,error);if(!error.isEmpty()){complete(false,error);return;}
    QFile file(temp->filePath("subtitles.ass"));auto bytes=text.toUtf8();
    if(!file.open(QIODevice::WriteOnly)||file.write(bytes)!=bytes.size()||!file.flush()){file.close();complete(false,"字幕暫存檔寫入失敗");return;}file.close();
    tempOutput=temp->filePath("video.mp4");emit progress(0);launch({"-hide_banner","-encoders"});
}
void VideoExporter::cancel(){if(!active)return;cancelled=true;if(process.state()!=QProcess::NotRunning)process.kill();}
void VideoExporter::complete(bool ok,const QString &message){watchdog->stop();active=false;temp.reset();emit finished(ok,message);}

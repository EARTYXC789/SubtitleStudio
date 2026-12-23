#include <QJsonParseError>
#include <QJsonValue>
#include <utility>
#include "projectfile.h"
#include "subtitlemodel.h"
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QSaveFile>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QSet>
#include <cmath>
#include "version.h"

namespace {
QJsonObject encodeStyle(const SubtitleStyle &s)
{
    return {{"family",s.family},{"size",s.size},{"weight",int(s.weight)},
            {"textColor",s.textColor.name(QColor::HexArgb)},
            {"outlineColor",s.outlineColor.name(QColor::HexArgb)},
            {"outlineWidth",s.outlineWidth},{"horizontalAlignment",int(s.horizontalAlignment)},
            {"position",s.position},{"lineSpacing",s.lineSpacing},{"trackSpacing",s.trackSpacing},
            {"horizontalPadding",s.horizontalPadding},{"verticalPadding",s.verticalPadding},
            {"safeHorizontal",s.safeHorizontal},{"safeVertical",s.safeVertical}};
}

bool decodeStyle(const QJsonValue &value, SubtitleStyle &s)
{
    if (value.isUndefined()) return true;
    if (!value.isObject()) return false;
    const auto o = value.toObject();
    const auto number = [&o](const char *key, qreal min, qreal max, qreal &target) {
        const auto v = o[QLatin1String(key)];
        const auto n = v.toDouble();
        if (!v.isDouble() || !std::isfinite(n) || n < min || n > max) return false;
        target = n;
        return true;
    };
    const auto color = [&o](const char *key, QColor &target) {
        const auto text = o[QLatin1String(key)].toString();
        if (text.size() != 9 || !text.startsWith(QLatin1Char('#'))) return false;
        const QColor parsed(text);
        if (!parsed.isValid() || parsed.name(QColor::HexArgb).compare(text, Qt::CaseInsensitive) != 0)
            return false;
        target = parsed;
        return true;
    };
    s.family = o["family"].toString();
    if (s.family.trimmed().isEmpty() || s.family.size() > 128) return false;
    for (const auto c : s.family) if (c.category() == QChar::Other_Control) return false;

    qreal size, weight, align;
    if (!number("size",12,96,size) || size != std::floor(size)
        || !number("weight",1,1000,weight) || weight != std::floor(weight)
        || !number("horizontalAlignment",int(Qt::AlignLeft),int(Qt::AlignHCenter),align)
        || (align != Qt::AlignLeft && align != Qt::AlignRight && align != Qt::AlignHCenter))
        return false;
    s.size = int(size);
    s.weight = static_cast<QFont::Weight>(int(weight));
    s.horizontalAlignment = static_cast<Qt::AlignmentFlag>(int(align));
    return color("textColor",s.textColor) && color("outlineColor",s.outlineColor)
        && number("outlineWidth",0,24,s.outlineWidth) && number("position",0,1,s.position)
        && number("lineSpacing",0,108,s.lineSpacing) && number("trackSpacing",0,108,s.trackSpacing)
        && number("horizontalPadding",0,108,s.horizontalPadding)
        && number("verticalPadding",0,108,s.verticalPadding)
        && number("safeHorizontal",0,0.45,s.safeHorizontal)
        && number("safeVertical",0,0.45,s.safeVertical);
}
}

bool ProjectFile::decode(const QByteArray &bytes, const QString &path, StudioProject &output, QString &error) {
        error.clear();
        auto fail = [&] { error = QStringLiteral("Invalid or unsupported Subtitle Studio project (schemaVersion 1 required)."); return false; };
        if (QString::fromUtf8(bytes).toUtf8() != bytes) return fail();
        QJsonParseError parse;
        auto document = QJsonDocument::fromJson(bytes, &parse);
        if(parse.error != QJsonParseError::NoError || !document.isObject()) return fail();
        const auto o = document.object();
        auto integer = [](QJsonValue v, qint64 min, qint64 max, qint64 &out) {
            if(!v.isDouble()) return false;
            double n=v.toDouble(); if(!std::isfinite(n) || n<min || n>max || std::floor(n)!=n)return false;
            out=qint64(n);return true;
        };
        constexpr qint64 maxId=9007199254740991LL;
        qint64 n;
        if(o["format"] != QJsonValue("SubtitleStudioProject") || !integer(o["schemaVersion"],1,1,n)
           || !o["appVersion"].isString() || !o["name"].isString() || !o["videoPath"].isString()
           || !o["tracks"].isArray() || !o["cues"].isArray() || !o["snapping"].isBool() || !o["autoFollow"].isBool())return fail();
        StudioProject p;p.appVersion=o["appVersion"].toString();p.tracks.clear();p.name=o["name"].toString();p.videoPath=o["videoPath"].toString();
        if (!decodeStyle(o["subtitleStyle"], p.subtitleStyle)) {
            error = QStringLiteral("專案字幕樣式含無效欄位或數值。");
            return false;
        }
        if(!p.videoPath.isEmpty())p.videoPath=QDir(QFileInfo(path).absolutePath()).absoluteFilePath(p.videoPath);
        if(!integer(o["position"],0,3599999999999LL,p.position) || !integer(o["zoom"],1,1000000,n))return fail();
        p.zoom=int(n);
        if(!integer(o["selectedTrack"],1,maxId,n))return fail();
        p.selectedTrack=quint64(n);
        if(!integer(o["nextCueId"],1,maxId,n))return fail();
        p.nextCueId=quint64(n);
        if(!integer(o["nextTrackId"],1,maxId,n))return fail();
        p.nextTrackId=quint64(n);
        p.snapping=o["snapping"].toBool();p.autoFollow=o["autoFollow"].toBool();
        QSet<quint64> tracks, cues;
        for(const auto &v:o["tracks"].toArray()) {
            if(!v.isObject())return fail();
            auto t=v.toObject();
            if(!integer(t["id"],1,maxId,n) || !t["name"].isString() || !subtitleTrackNameValid(p.tracks,t["name"].toString(),0,true))return fail();
            quint64 id=quint64(n);if(tracks.contains(id) || id>=p.nextTrackId)return fail();
            tracks.insert(id);p.tracks.append({id,t["name"].toString()});
        }
        if(tracks.isEmpty() || !tracks.contains(p.selectedTrack))return fail();
        for(const auto &v:o["cues"].toArray()) {
            if(!v.isObject())return fail();
            auto c=v.toObject();SubtitleItem cue;
            if(!integer(c["id"],1,maxId,n))return fail();
            cue.id=quint64(n);
            if(cues.contains(cue.id) || cue.id>=p.nextCueId)return fail();
            cues.insert(cue.id);
            if(!integer(c["trackId"],1,maxId,n) || !tracks.contains(quint64(n)))return fail();
            cue.trackId=quint64(n);
            if(!integer(c["startMs"],0,3599999999999LL,cue.startMs) || !integer(c["endMs"],1,3599999999999LL,cue.endMs)
               || !SubtitleTimePolicy::valid(cue.startMs,cue.endMs) || !c["text"].isString())return fail();
            cue.text=c["text"].toString();cue.number=p.cues.size()+1;p.cues.append(cue);
        }
        output=std::move(p);return true;
}

QByteArray ProjectFile::encode(const StudioProject &p, const QString &path) {
        QJsonArray tracks,cues;
        for(const auto &t:p.tracks)tracks.append(QJsonObject{{"id",qint64(t.id)},{"name",t.name}});
        for(const auto &c:p.cues)cues.append(QJsonObject{{"id",qint64(c.id)},{"trackId",qint64(c.trackId)},{"startMs",c.startMs},{"endMs",c.endMs},{"text",c.text}});
        QString video=p.videoPath.isEmpty()?QString():QDir(QFileInfo(path).absolutePath()).relativeFilePath(p.videoPath);
        return QJsonDocument(QJsonObject{{"format","SubtitleStudioProject"},{"schemaVersion",1},{"appVersion",p.appVersion},
            {"name",p.name},{"videoPath",video},{"tracks",tracks},{"cues",cues},{"position",p.position},{"zoom",p.zoom},
            {"snapping",p.snapping},{"autoFollow",p.autoFollow},{"selectedTrack",qint64(p.selectedTrack)},
            {"nextCueId",qint64(p.nextCueId)},{"nextTrackId",qint64(p.nextTrackId)},
            {"subtitleStyle",encodeStyle(p.subtitleStyle)}}).toJson();
}

bool ProjectFile::load(const QString &path, StudioProject &p, QString &error) {
        QFile f(path);
        if(!f.open(QIODevice::ReadOnly)){error=f.errorString();return false;}
        const auto bytes=f.readAll();
        if(f.error()!=QFileDevice::NoError){error=f.errorString();return false;}
        return decode(bytes,path,p,error);
}

bool ProjectFile::save(const QString &path,const StudioProject &p,QString &error) {
        if (!p.subtitleStyle.textColor.isValid() || !p.subtitleStyle.outlineColor.isValid()) {
            error = QStringLiteral("專案字幕樣式含無效顏色。");
            return false;
        }
        auto bytes=encode(p,path);StudioProject validated;if(!decode(bytes,path,validated,error))return false;
        QSaveFile f(path);if(!f.open(QIODevice::WriteOnly) || f.write(bytes)!=bytes.size() || !f.commit()){error=f.errorString();return false;}return true;
}

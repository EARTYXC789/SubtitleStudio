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
#include <array>
#include "version.h"

namespace {
constexpr qsizetype maxProjectBytes = 128 * 1024 * 1024;

QJsonObject encodeStyle(const SubtitleStyleOverride &overrides)
{
    QJsonObject object;
    for (const auto &field : SubtitleStyles::properties()) {
        const auto key = QLatin1String(field.key);
        const auto value = overrides.constFind(key);
        if (value == overrides.cend()) continue;
        if (field.type == SubtitleStyles::Type::Color) {
            const auto color = value->value<QColor>();
            object.insert(key, color.isValid() ? QJsonValue(color.name(QColor::HexArgb)) : QJsonValue());
        } else {
            object.insert(key, QJsonValue::fromVariant(*value));
        }
    }
    return object;
}

bool decodeStyle(const QJsonValue &value, SubtitleStyleOverride &overrides, int required = 0,
                 bool legacy = false)
{
    if (value.isUndefined()) return required == 0;
    if (!value.isObject()) return false;
    const auto object = value.toObject();
    int index = 0;
    for (const auto &field : SubtitleStyles::properties()) {
        if (legacy && index == 14) break;
        const auto key = QLatin1String(field.key);
        const auto json = object.value(key);
        const bool mandatory = index++ < required;
        if (json.isUndefined()) {
            if (mandatory) return false;
            continue;
        }
        QVariant parsed;
        using Type = SubtitleStyles::Type;
        switch (field.type) {
        case Type::Family:
            if (!json.isString()) return false;
            parsed = json.toString();
            break;
        case Type::Color: {
            const auto text = json.toString();
            const QColor color(text);
            if (text.size() != 9 || !color.isValid()
                || color.name(QColor::HexArgb).compare(text, Qt::CaseInsensitive) != 0) return false;
            parsed = QVariant::fromValue(color);
            break;
        }
        case Type::Boolean:
            if (!json.isBool()) return false;
            parsed = json.toBool();
            break;
        default:
            if (!json.isDouble()) return false;
            parsed = json.toDouble();
            break;
        }
        if (!SubtitleStyles::valid(field, parsed)) return false;
        if (field.type == Type::Integer || field.type == Type::Horizontal || field.type == Type::Vertical)
            parsed = parsed.toInt();
        overrides.insert(key, parsed);
    }
    return true;
}

constexpr std::array<const char *, 9> anchors{"topLeft", "top", "topRight", "left",
    "center", "right", "bottomLeft", "bottom", "bottomRight"};

bool optionalBool(const QJsonObject &object, const char *key, bool &target)
{
    const auto value = object.value(QLatin1String(key));
    if (value.isUndefined()) return true;
    if (!value.isBool()) return false;
    target = value.toBool();
    return true;
}

bool normalized(const QJsonObject &object, const char *key, qreal &target)
{
    const auto value = object.value(QLatin1String(key));
    if (value.isUndefined()) return true;
    const auto n = value.toDouble();
    if (!value.isDouble() || !std::isfinite(n) || n < 0 || n > 1) return false;
    target = n;
    return true;
}
}

void ProjectFile::encodeCueAppearance(QJsonObject &object, const SubtitleItem &cue)
{
    const auto &p = cue.placement;
    if (!cue.styleOverride.isEmpty()) object.insert("styleOverride", encodeStyle(cue.styleOverride));
    object.insert("placement", QJsonObject{{"mode", p.manual ? "manual" : "auto"},
        {"x", p.x}, {"y", p.y}, {"anchor", int(p.anchor) >= 0 && int(p.anchor) < int(anchors.size())
            ? QString::fromLatin1(anchors[int(p.anchor)]) : QString()},
        {"width", p.width}, {"height", p.height}, {"wrap", p.wrap}});
}

bool ProjectFile::decodeCueAppearance(const QJsonObject &object, SubtitleItem &cue)
{
    if (!decodeStyle(object.value("styleOverride"), cue.styleOverride)) return false;
    const auto value = object.value("placement");
    if (value.isUndefined()) return true;
    if (!value.isObject()) return false;
    const auto placement = value.toObject();
    const auto mode = placement.value("mode").toString();
    if (mode != "auto" && mode != "manual") return false;
    auto &p = cue.placement;
    p.manual = mode == "manual";
    if (placement.contains("anchor")) {
        const auto anchor = placement.value("anchor").toString();
        int i = 0;
        while (i < int(anchors.size()) && anchor != QLatin1String(anchors[i])) ++i;
        if (i == int(anchors.size())) return false;
        p.anchor = static_cast<SubtitlePlacement::Anchor>(i);
    }
    return normalized(placement, "x", p.x) && normalized(placement, "y", p.y)
        && normalized(placement, "width", p.width)
        && normalized(placement, "height", p.height)
        && (p.width == 0 || p.width >= SubtitlePlacement::minimumWidth)
        && optionalBool(placement, "wrap", p.wrap);
}

bool ProjectFile::decode(const QByteArray &bytes, const QString &path, StudioProject &output, QString &error) {
        error.clear();
        auto fail = [&] { error = QStringLiteral("專案資料無效，或不支援此 Schema（支援 1 與 2）。"); return false; };
        if (bytes.size() > maxProjectBytes) {
            error = QStringLiteral("專案 JSON 超過 128 MiB 上限。");
            return false;
        }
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
        if(o["format"] != QJsonValue("SubtitleStudioProject") || !integer(o["schemaVersion"],1,2,n)
           || !o["appVersion"].isString() || !o["name"].isString() || !o["videoPath"].isString()
           || !o["tracks"].isArray() || !o["cues"].isArray() || !o["snapping"].isBool() || !o["autoFollow"].isBool())return fail();
        const bool legacy = n == 1;
        StudioProject p;p.appVersion=o["appVersion"].toString();p.tracks.clear();p.name=o["name"].toString();p.videoPath=o["videoPath"].toString();
        p.sourceSchema = int(n);
        if (p.videoPath.contains(QChar::Null)) return fail();
        SubtitleStyleOverride defaults;
        const auto style = o.value("subtitleStyle");
        if (!decodeStyle(style, defaults, legacy ? (style.isUndefined() ? 0 : 14)
            : int(SubtitleStyles::properties().size()), legacy)) {
            error = QStringLiteral("專案字幕樣式含無效欄位或數值。");
            return false;
        }
        p.subtitleStyle = SubtitleStyles::resolve(p.subtitleStyle, defaults);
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
            SubtitleTrack track{id, t["name"].toString()};
            if (!legacy && (!decodeStyle(t.value("styleOverride"), track.styleOverride)
                || !optionalBool(t, "visible", track.visible) || !optionalBool(t, "locked", track.locked)
                || !optionalBool(t, "exportEnabled", track.exportEnabled))) return fail();
            tracks.insert(id);p.tracks.append(track);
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
            if (!legacy && !decodeCueAppearance(c, cue)) return fail();
            cue.text=c["text"].toString();cue.number=p.cues.size()+1;p.cues.append(cue);
        }
        output=std::move(p);return true;
}

QByteArray ProjectFile::encode(const StudioProject &p, const QString &path) {
        QJsonArray tracks,cues;
        for (const auto &t : p.tracks) {
            tracks.append(QJsonObject{{"id",qint64(t.id)},{"name",t.name},{"styleOverride",encodeStyle(t.styleOverride)},
                {"visible",t.visible},{"locked",t.locked},{"exportEnabled",t.exportEnabled}});
        }
        for (const auto &c : p.cues) {
            QJsonObject object{{"id",qint64(c.id)},{"trackId",qint64(c.trackId)},{"startMs",c.startMs},{"endMs",c.endMs},{"text",c.text}};
            encodeCueAppearance(object,c);
            cues.append(object);
        }
        QString video=p.videoPath.isEmpty()?QString():QDir(QFileInfo(path).absolutePath()).relativeFilePath(p.videoPath);
        return QJsonDocument(QJsonObject{{"format","SubtitleStudioProject"},{"schemaVersion",2},{"appVersion",p.appVersion},
            {"name",p.name},{"videoPath",video},{"tracks",tracks},{"cues",cues},{"position",p.position},{"zoom",p.zoom},
            {"snapping",p.snapping},{"autoFollow",p.autoFollow},{"selectedTrack",qint64(p.selectedTrack)},
            {"nextCueId",qint64(p.nextCueId)},{"nextTrackId",qint64(p.nextTrackId)},
            {"subtitleStyle",encodeStyle(SubtitleStyles::all(p.subtitleStyle))}}).toJson();
}

bool ProjectFile::load(const QString &path, StudioProject &p, QString &error) {
        QFile f(path);
        if(!f.open(QIODevice::ReadOnly)){error=f.errorString();return false;}
        const auto bytes=f.read(maxProjectBytes + 1);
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

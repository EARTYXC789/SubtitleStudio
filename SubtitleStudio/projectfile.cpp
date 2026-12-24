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
#include <QTextStream>
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include <QStringConverter>
#endif
#include <cmath>
#include <array>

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

bool ProjectFile::decode(const QByteArray &bytes, const QString &path, StudioProject &output, QString &error)
{
    error.clear();
    const auto fail = [&error] {
        error = QStringLiteral("專案資料無效，或不支援此 Schema（支援 1 與 2）。");
        return false;
    };
    if (bytes.size() > maxProjectBytes) {
        error = QStringLiteral("專案 JSON 超過 128 MiB 上限。");
        return false;
    }
    if (QString::fromUtf8(bytes).toUtf8() != bytes) return fail();
    QJsonParseError parse;
    const auto document = QJsonDocument::fromJson(bytes, &parse);
    if (parse.error != QJsonParseError::NoError || !document.isObject()) return fail();

    const auto root = document.object();
    const auto readInteger = [](const QJsonValue &value, qint64 minimum, qint64 maximum, qint64 &result) {
        if (!value.isDouble()) return false;
        const double number = value.toDouble();
        if (!std::isfinite(number) || number < minimum || number > maximum || std::floor(number) != number)
            return false;
        result = qint64(number);
        return true;
    };
    constexpr qint64 maxId = 9007199254740991LL;
    constexpr qint64 lastSrtTimeMs = SubtitleTimePolicy::limit - 1;
    qint64 schemaVersion;
    if (root["format"] != QJsonValue("SubtitleStudioProject")
        || !readInteger(root["schemaVersion"], 1, 2, schemaVersion)
        || !root["appVersion"].isString() || !root["name"].isString() || !root["videoPath"].isString()
        || !root["tracks"].isArray() || !root["cues"].isArray()
        || !root["snapping"].isBool() || !root["autoFollow"].isBool()) return fail();

    // 所有欄位與 ID 參照都驗證成功後，才取代呼叫端的專案資料。
    const bool legacy = schemaVersion == 1;
    StudioProject project;
    project.appVersion = root["appVersion"].toString();
    project.tracks.clear();
    project.name = root["name"].toString();
    project.videoPath = root["videoPath"].toString();
    project.sourceSchema = int(schemaVersion);
    if (project.videoPath.contains(QChar::Null)) return fail();

    SubtitleStyleOverride defaults;
    const auto style = root.value("subtitleStyle");
    const int requiredFields = legacy ? (style.isUndefined() ? 0 : 14) : int(SubtitleStyles::properties().size());
    if (!decodeStyle(style, defaults, requiredFields, legacy)) {
        error = QStringLiteral("專案字幕樣式含無效欄位或數值。");
        return false;
    }
    project.subtitleStyle = SubtitleStyles::resolve(project.subtitleStyle, defaults);
    if (!project.videoPath.isEmpty())
        project.videoPath = QDir(QFileInfo(path).absolutePath()).absoluteFilePath(project.videoPath);

    qint64 zoom, selectedTrack, nextCueId, nextTrackId;
    if (!readInteger(root["position"], 0, lastSrtTimeMs, project.position)
        || !readInteger(root["zoom"], 1, 1000000, zoom)
        || !readInteger(root["selectedTrack"], 1, maxId, selectedTrack)
        || !readInteger(root["nextCueId"], 1, maxId, nextCueId)
        || !readInteger(root["nextTrackId"], 1, maxId, nextTrackId)) return fail();
    project.zoom = int(zoom);
    project.selectedTrack = quint64(selectedTrack);
    project.nextCueId = quint64(nextCueId);
    project.nextTrackId = quint64(nextTrackId);
    project.snapping = root["snapping"].toBool();
    project.autoFollow = root["autoFollow"].toBool();

    QSet<quint64> trackIds;
    for (const auto &value : root["tracks"].toArray()) {
        if (!value.isObject()) return fail();
        const auto fields = value.toObject();
        const auto name = fields["name"];
        qint64 id;
        if (!readInteger(fields["id"], 1, maxId, id) || !name.isString()) return fail();
        SubtitleTrack track;
        track.id = quint64(id);
        track.name = name.toString();
        if (!subtitleTrackNameValid(project.tracks, track.name, 0, true)
            || trackIds.contains(track.id) || track.id >= project.nextTrackId) return fail();
        if (!legacy && (!decodeStyle(fields.value("styleOverride"), track.styleOverride)
            || !optionalBool(fields, "visible", track.visible) || !optionalBool(fields, "locked", track.locked)
            || !optionalBool(fields, "exportEnabled", track.exportEnabled))) return fail();
        trackIds.insert(track.id);
        project.tracks.append(std::move(track));
    }
    if (!trackIds.contains(project.selectedTrack)) return fail();

    QSet<quint64> cueIds;
    for (const auto &value : root["cues"].toArray()) {
        if (!value.isObject()) return fail();
        const auto fields = value.toObject();
        SubtitleItem cue;
        qint64 cueId, trackId;
        if (!readInteger(fields["id"], 1, maxId, cueId)) return fail();
        cue.id = quint64(cueId);
        if (cueIds.contains(cue.id) || cue.id >= project.nextCueId) return fail();
        cueIds.insert(cue.id);
        if (!readInteger(fields["trackId"], 1, maxId, trackId) || !trackIds.contains(quint64(trackId)))
            return fail();
        cue.trackId = quint64(trackId);
        if (!readInteger(fields["startMs"], 0, lastSrtTimeMs, cue.startMs)
            || !readInteger(fields["endMs"], 1, lastSrtTimeMs, cue.endMs)
            || !SubtitleTimePolicy::valid(cue.startMs, cue.endMs) || !fields["text"].isString()) return fail();
        if (!legacy && !decodeCueAppearance(fields, cue)) return fail();
        cue.text = fields["text"].toString();
        cue.number = int(project.cues.size() + 1);
        project.cues.append(std::move(cue));
    }
    output = std::move(project);
    return true;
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

static void useUtf8(QTextStream &stream)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    stream.setEncoding(QStringConverter::Utf8);
#else
    stream.setCodec("UTF-8");
#endif
    stream.setAutoDetectUnicode(false);
}

bool SrtFileHandler::load(const QString &path, QVector<SubtitleItem> &items, QString &error)
{
    error.clear();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) { error = file.errorString(); return false; }
    QByteArray bytes = file.readAll();
    if (file.error() != QFileDevice::NoError) { error = file.errorString(); return false; }
    if (bytes.startsWith(QByteArray::fromHex("efbbbf"))) bytes.remove(0, 3);
    // Reject damaged UTF-8 instead of silently saving replacement characters.
    QString content = QString::fromUtf8(bytes);
    if (content.toUtf8() != bytes) {
        error = QStringLiteral("檔案不是有效的 UTF-8，請先轉換編碼後再匯入。");
        return false;
    }
    if (content.startsWith(QChar(0xfeff))) content.remove(0, 1);
    content.replace("\r\n", "\n");
    content.replace('\r', '\n');
    const auto lines = content.split('\n');
    QVector<SubtitleItem> parsed;
    int i = 0;
    // 完整解析成功才取代原資料，無效檔案不會破壞編輯中的字幕。
    while (i < lines.size()) {
        if (lines[i].trimmed().isEmpty()) { ++i; continue; }
        const int lineNumber = i + 1;
        bool ok = false;
        int number = lines[i++].trimmed().toInt(&ok);
        SubtitleItem item;
        bool valid = ok && number > 0 && i < lines.size();
        if (valid) {
            const auto times = lines[i++].split(QStringLiteral("-->"));
            valid = times.size() == 2 && SubtitleItem::parseTime(times[0], item.startMs)
                && SubtitleItem::parseTime(times[1], item.endMs) && SubtitleTimePolicy::valid(item.startMs, item.endMs);
        }
        QStringList text;
        while (valid && i < lines.size() && !lines[i].trimmed().isEmpty()) text.append(lines[i++]);
        if (!valid || text.isEmpty()) {
            error = QStringLiteral("第 %1 行附近的 SRT 格式無效：請確認編號、時間及非空白字幕內容。").arg(lineNumber);
            return false;
        }
        item.number = parsed.size() + 1;
        item.text = text.join('\n');
        parsed.append(item);
    }
    items = parsed;
    return true;
}

bool SrtFileHandler::save(const QString &path, const QVector<SubtitleItem> &items, QString &error)
{
    error.clear();
    const QString invalidCueError = QStringLiteral("字幕時間或內容無效；內容不可為空或包含空白分隔行。");
    for (const auto &item : items) {
        if (!SubtitleTimePolicy::valid(item.startMs, item.endMs)
            || item.text.trimmed().isEmpty() || item.text.contains('\r')) {
            error = invalidCueError;
            return false;
        }
        const auto lines = item.text.split('\n');
        // 無字元的空行優先回報一般格式錯誤，僅含空白字元的行另有訊息。
        if (lines.contains(QString())) {
            error = invalidCueError;
            return false;
        }
        for (const auto &line : lines) {
            if (line.trimmed().isEmpty()) {
                error = QStringLiteral("字幕內容不可包含空白分隔行。");
                return false;
            }
        }
    }
    // 暫存後原子取代，寫入失敗時保留原檔。
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) { error = file.errorString(); return false; }
    QTextStream stream(&file);
    useUtf8(stream);
    for (int i = 0; i < items.size(); ++i) {
        const auto &item = items[i];
        stream << i + 1 << '\n' << SubtitleItem::formatTime(item.startMs) << " --> "
               << SubtitleItem::formatTime(item.endMs) << '\n' << item.text << "\n\n";
    }
    stream.flush();
    if (stream.status() != QTextStream::Ok) { error = QStringLiteral("寫入失敗。"); return false; }
    if (!file.commit()) { error = file.errorString(); return false; }
    return true;
}

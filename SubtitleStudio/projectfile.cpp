#include "projectfile.h"
#include "subtitlemodel.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QSaveFile>
#include <QSet>
#include <QTextStream>
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include <QStringConverter>
#endif

#include <array>
#include <cmath>
#include <utility>

namespace {

// 限制單一專案 JSON 大小上限為 128 MiB，防止異常大檔耗盡記憶體。
constexpr qsizetype maxProjectBytes = 128LL * 1024 * 1024;

// JSON 雙精度浮點數可精確表示的最大正整數（2^53 - 1）。
constexpr qint64 maxExactJsonId = 9007199254740991LL;

constexpr std::array<const char *, 9> anchorNames{
    "topLeft", "top", "topRight",
    "left", "center", "right",
    "bottomLeft", "bottom", "bottomRight"
};

QJsonObject encodeStyle(const SubtitleStyleOverride &overrides)
{
    QJsonObject object;
    for (const auto &field : SubtitleStyles::properties()) {
        const QLatin1String key(field.key);
        const auto entry = overrides.constFind(key);
        if (entry == overrides.cend()) {
            continue;
        }
        if (field.type == SubtitleStyles::Type::Color) {
            const QColor color = entry->value<QColor>();
            object.insert(key, color.isValid() ? QJsonValue(color.name(QColor::HexArgb)) : QJsonValue());
        } else {
            object.insert(key, QJsonValue::fromVariant(*entry));
        }
    }
    return object;
}

bool decodeStyle(const QJsonValue &value,
                 SubtitleStyleOverride &overrides,
                 int requiredCount = 0,
                 bool legacySchema1 = false)
{
    if (value.isUndefined()) {
        return requiredCount == 0;
    }
    if (!value.isObject()) {
        return false;
    }

    const QJsonObject object = value.toObject();
    int fieldIndex = 0;
    for (const auto &field : SubtitleStyles::properties()) {
        // Schema 1 僅定義前 14 個基礎樣式欄位，後續欄位維持預設值。
        if (legacySchema1 && fieldIndex == 14) {
            break;
        }

        const QLatin1String key(field.key);
        const QJsonValue json = object.value(key);
        const bool mandatory = (fieldIndex++ < requiredCount);
        if (json.isUndefined()) {
            if (mandatory) {
                return false;
            }
            continue;
        }

        QVariant parsed;
        using Type = SubtitleStyles::Type;
        switch (field.type) {
        case Type::Family:
            if (!json.isString()) {
                return false;
            }
            parsed = json.toString();
            break;

        case Type::Color: {
            const QString text = json.toString();
            const QColor color(text);
            // 強制要求 #AARRGGBB 9 字元格式且色碼往返一致，拒絕模糊字串。
            if (text.size() != 9
                || !color.isValid()
                || color.name(QColor::HexArgb).compare(text, Qt::CaseInsensitive) != 0) {
                return false;
            }
            parsed = QVariant::fromValue(color);
            break;
        }

        case Type::Boolean:
            if (!json.isBool()) {
                return false;
            }
            parsed = json.toBool();
            break;

        case Type::Integer:
        case Type::Decimal:
        case Type::Horizontal:
        case Type::Vertical:
            if (!json.isDouble()) {
                return false;
            }
            parsed = json.toDouble();
            break;
        }

        if (!SubtitleStyles::valid(field, parsed)) {
            return false;
        }
        if (field.type == Type::Integer
            || field.type == Type::Horizontal
            || field.type == Type::Vertical) {
            parsed = parsed.toInt();
        }
        overrides.insert(key, parsed);
    }
    return true;
}

bool readOptionalBool(const QJsonObject &object, const char *key, bool &target)
{
    const QJsonValue value = object.value(QLatin1String(key));
    if (value.isUndefined()) {
        return true;
    }
    if (!value.isBool()) {
        return false;
    }
    target = value.toBool();
    return true;
}

bool readNormalizedCoord(const QJsonObject &object, const char *key, qreal &target)
{
    const QJsonValue value = object.value(QLatin1String(key));
    if (value.isUndefined()) {
        return true;
    }
    const double number = value.toDouble();
    if (!value.isDouble() || !std::isfinite(number) || number < 0.0 || number > 1.0) {
        return false;
    }
    target = number;
    return true;
}

void applyUtf8Encoding(QTextStream &stream)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    stream.setEncoding(QStringConverter::Utf8);
#else
    stream.setCodec("UTF-8");
#endif
    stream.setAutoDetectUnicode(false);
}

} // namespace

// ============================================================================
// ProjectFile：SSP 專案編解碼與原子讀寫
// ============================================================================

void ProjectFile::encodeCueAppearance(QJsonObject &object, const SubtitleItem &cue)
{
    if (!cue.styleOverride.isEmpty()) {
        object.insert(QStringLiteral("styleOverride"), encodeStyle(cue.styleOverride));
    }

    const SubtitlePlacement &p = cue.placement;
    const int anchorIndex = int(p.anchor);
    const QString anchorText = (anchorIndex >= 0 && anchorIndex < int(anchorNames.size()))
        ? QString::fromLatin1(anchorNames[std::size_t(anchorIndex)])
        : QString();

    object.insert(QStringLiteral("placement"), QJsonObject{
        {QStringLiteral("mode"), p.manual ? QStringLiteral("manual") : QStringLiteral("auto")},
        {QStringLiteral("x"), p.x},
        {QStringLiteral("y"), p.y},
        {QStringLiteral("anchor"), anchorText},
        {QStringLiteral("width"), p.width},
        {QStringLiteral("height"), p.height},
        {QStringLiteral("wrap"), p.wrap}
    });
}

bool ProjectFile::decodeCueAppearance(const QJsonObject &object, SubtitleItem &cue)
{
    if (!decodeStyle(object.value(QStringLiteral("styleOverride")), cue.styleOverride)) {
        return false;
    }

    const QJsonValue placementValue = object.value(QStringLiteral("placement"));
    if (placementValue.isUndefined()) {
        return true;
    }
    if (!placementValue.isObject()) {
        return false;
    }

    const QJsonObject placementObj = placementValue.toObject();
    const QString mode = placementObj.value(QStringLiteral("mode")).toString();
    if (mode != QLatin1String("auto") && mode != QLatin1String("manual")) {
        return false;
    }

    SubtitlePlacement &p = cue.placement;
    p.manual = (mode == QLatin1String("manual"));

    if (placementObj.contains(QStringLiteral("anchor"))) {
        const QString anchor = placementObj.value(QStringLiteral("anchor")).toString();
        int anchorIndex = 0;
        while (anchorIndex < int(anchorNames.size())
               && anchor != QLatin1String(anchorNames[std::size_t(anchorIndex)])) {
            ++anchorIndex;
        }
        if (anchorIndex == int(anchorNames.size())) {
            return false;
        }
        p.anchor = static_cast<SubtitlePlacement::Anchor>(anchorIndex);
    }

    return readNormalizedCoord(placementObj, "x", p.x)
        && readNormalizedCoord(placementObj, "y", p.y)
        && readNormalizedCoord(placementObj, "width", p.width)
        && readNormalizedCoord(placementObj, "height", p.height)
        && (p.width == 0.0 || p.width >= SubtitlePlacement::minimumWidth)
        && readOptionalBool(placementObj, "wrap", p.wrap);
}

bool ProjectFile::decode(const QByteArray &bytes,
                         const QString &path,
                         StudioProject &output,
                         QString &error)
{
    error.clear();
    const auto fail = [&error]() {
        error = QStringLiteral("專案檔案格式無效，或不支援此專案版本（僅支援 Schema 1 與 2）。");
        return false;
    };

    if (bytes.size() > maxProjectBytes) {
        error = QStringLiteral("專案檔案過大（超過 128 MB 上限），無法載入。");
        return false;
    }
    // 拒絕損毀的 UTF-8 位元組序列，避免靜默轉成替代字元寫回專案。
    if (QString::fromUtf8(bytes).toUtf8() != bytes) {
        return fail();
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        return fail();
    }

    const QJsonObject root = document.object();
    const auto readInteger = [](const QJsonValue &value, qint64 minimum, qint64 maximum, qint64 &result) {
        if (!value.isDouble()) {
            return false;
        }
        const double number = value.toDouble();
        if (!std::isfinite(number)
            || number < double(minimum)
            || number > double(maximum)
            || std::floor(number) != number) {
            return false;
        }
        result = qint64(number);
        return true;
    };

    constexpr qint64 lastSrtTimeMs = SubtitleTimePolicy::limit - 1;
    qint64 schemaVersion = 0;
    if (root[QStringLiteral("format")] != QJsonValue(QStringLiteral("SubtitleStudioProject"))
        || !readInteger(root[QStringLiteral("schemaVersion")], 1, 2, schemaVersion)
        || !root[QStringLiteral("appVersion")].isString()
        || !root[QStringLiteral("name")].isString()
        || !root[QStringLiteral("videoPath")].isString()
        || !root[QStringLiteral("tracks")].isArray()
        || !root[QStringLiteral("cues")].isArray()
        || !root[QStringLiteral("snapping")].isBool()
        || !root[QStringLiteral("autoFollow")].isBool()) {
        return fail();
    }

    // 先在區域暫存專案內完成所有結構與 ID 參照驗證，全部通過後才替換呼叫端資料。
    const bool legacySchema1 = (schemaVersion == 1);
    StudioProject project;
    project.appVersion = root[QStringLiteral("appVersion")].toString();
    project.tracks.clear();
    project.name = root[QStringLiteral("name")].toString();
    project.videoPath = root[QStringLiteral("videoPath")].toString();
    project.sourceSchema = int(schemaVersion);
    if (project.videoPath.contains(QChar::Null)) {
        return fail();
    }

    SubtitleStyleOverride styleDefaults;
    const QJsonValue styleValue = root.value(QStringLiteral("subtitleStyle"));
    const int requiredStyleFields = legacySchema1
        ? (styleValue.isUndefined() ? 0 : 14)
        : int(SubtitleStyles::properties().size());
    if (!decodeStyle(styleValue, styleDefaults, requiredStyleFields, legacySchema1)) {
        error = QStringLiteral("專案字幕樣式含無效欄位或數值。");
        return false;
    }
    project.subtitleStyle = SubtitleStyles::resolve(project.subtitleStyle, styleDefaults);

    // 影片路徑依目前專案檔所在目錄還原為絕對路徑。
    if (!project.videoPath.isEmpty()) {
        project.videoPath = QDir(QFileInfo(path).absolutePath()).absoluteFilePath(project.videoPath);
    }

    qint64 zoom = 0;
    qint64 selectedTrack = 0;
    qint64 nextCueId = 0;
    qint64 nextTrackId = 0;
    if (!readInteger(root[QStringLiteral("position")], 0, lastSrtTimeMs, project.position)
        || !readInteger(root[QStringLiteral("zoom")], 1, 1000000, zoom)
        || !readInteger(root[QStringLiteral("selectedTrack")], 1, maxExactJsonId, selectedTrack)
        || !readInteger(root[QStringLiteral("nextCueId")], 1, maxExactJsonId, nextCueId)
        || !readInteger(root[QStringLiteral("nextTrackId")], 1, maxExactJsonId, nextTrackId)) {
        return fail();
    }

    project.zoom = int(zoom);
    project.selectedTrack = quint64(selectedTrack);
    project.nextCueId = quint64(nextCueId);
    project.nextTrackId = quint64(nextTrackId);
    project.snapping = root[QStringLiteral("snapping")].toBool();
    project.autoFollow = root[QStringLiteral("autoFollow")].toBool();

    // 驗證軌道陣列：ID 必須唯一、嚴格小於 nextTrackId，且所選軌道必須存在。
    QSet<quint64> trackIds;
    const QJsonArray trackArray = root[QStringLiteral("tracks")].toArray();
    project.tracks.reserve(trackArray.size());
    for (const QJsonValue value : trackArray) {
        if (!value.isObject()) {
            return fail();
        }
        const QJsonObject fields = value.toObject();
        const QJsonValue nameValue = fields[QStringLiteral("name")];
        qint64 id = 0;
        if (!readInteger(fields[QStringLiteral("id")], 1, maxExactJsonId, id) || !nameValue.isString()) {
            return fail();
        }

        SubtitleTrack track;
        track.id = quint64(id);
        track.name = nameValue.toString();
        if (!subtitleTrackNameValid(project.tracks, track.name, 0, true)
            || trackIds.contains(track.id)
            || track.id >= project.nextTrackId) {
            return fail();
        }
        if (!legacySchema1
            && (!decodeStyle(fields.value(QStringLiteral("styleOverride")), track.styleOverride)
                || !readOptionalBool(fields, "visible", track.visible)
                || !readOptionalBool(fields, "locked", track.locked)
                || !readOptionalBool(fields, "exportEnabled", track.exportEnabled))) {
            return fail();
        }
        trackIds.insert(track.id);
        project.tracks.append(std::move(track));
    }
    if (!trackIds.contains(project.selectedTrack)) {
        return fail();
    }

    // 驗證字幕陣列：ID 唯一且小於 nextCueId、所屬軌道必須存在、時間符合政策。
    QSet<quint64> cueIds;
    const QJsonArray cueArray = root[QStringLiteral("cues")].toArray();
    project.cues.reserve(cueArray.size());
    for (const QJsonValue value : cueArray) {
        if (!value.isObject()) {
            return fail();
        }
        const QJsonObject fields = value.toObject();
        SubtitleItem cue;
        qint64 cueId = 0;
        qint64 trackId = 0;
        if (!readInteger(fields[QStringLiteral("id")], 1, maxExactJsonId, cueId)) {
            return fail();
        }
        cue.id = quint64(cueId);
        if (cueIds.contains(cue.id) || cue.id >= project.nextCueId) {
            return fail();
        }
        cueIds.insert(cue.id);

        if (!readInteger(fields[QStringLiteral("trackId")], 1, maxExactJsonId, trackId)
            || !trackIds.contains(quint64(trackId))) {
            return fail();
        }
        cue.trackId = quint64(trackId);

        if (!readInteger(fields[QStringLiteral("startMs")], 0, lastSrtTimeMs, cue.startMs)
            || !readInteger(fields[QStringLiteral("endMs")], 1, lastSrtTimeMs, cue.endMs)
            || !SubtitleTimePolicy::valid(cue.startMs, cue.endMs)
            || !fields[QStringLiteral("text")].isString()) {
            return fail();
        }
        if (!legacySchema1 && !decodeCueAppearance(fields, cue)) {
            return fail();
        }
        cue.text = fields[QStringLiteral("text")].toString();
        cue.number = int(project.cues.size() + 1);
        project.cues.append(std::move(cue));
    }

    output = std::move(project);
    return true;
}

QByteArray ProjectFile::encode(const StudioProject &project, const QString &path)
{
    QJsonArray tracksJson;
    for (const SubtitleTrack &track : project.tracks) {
        tracksJson.append(QJsonObject{
            {QStringLiteral("id"), qint64(track.id)},
            {QStringLiteral("name"), track.name},
            {QStringLiteral("styleOverride"), encodeStyle(track.styleOverride)},
            {QStringLiteral("visible"), track.visible},
            {QStringLiteral("locked"), track.locked},
            {QStringLiteral("exportEnabled"), track.exportEnabled}
        });
    }

    QJsonArray cuesJson;
    for (const SubtitleItem &cue : project.cues) {
        QJsonObject cueObject{
            {QStringLiteral("id"), qint64(cue.id)},
            {QStringLiteral("trackId"), qint64(cue.trackId)},
            {QStringLiteral("startMs"), cue.startMs},
            {QStringLiteral("endMs"), cue.endMs},
            {QStringLiteral("text"), cue.text}
        };
        encodeCueAppearance(cueObject, cue);
        cuesJson.append(cueObject);
    }

    const QString relativeVideoPath = project.videoPath.isEmpty()
        ? QString()
        : QDir(QFileInfo(path).absolutePath()).relativeFilePath(project.videoPath);

    const QJsonObject root{
        {QStringLiteral("format"), QStringLiteral("SubtitleStudioProject")},
        {QStringLiteral("schemaVersion"), 2},
        {QStringLiteral("appVersion"), project.appVersion},
        {QStringLiteral("name"), project.name},
        {QStringLiteral("videoPath"), relativeVideoPath},
        {QStringLiteral("tracks"), tracksJson},
        {QStringLiteral("cues"), cuesJson},
        {QStringLiteral("position"), project.position},
        {QStringLiteral("zoom"), project.zoom},
        {QStringLiteral("snapping"), project.snapping},
        {QStringLiteral("autoFollow"), project.autoFollow},
        {QStringLiteral("selectedTrack"), qint64(project.selectedTrack)},
        {QStringLiteral("nextCueId"), qint64(project.nextCueId)},
        {QStringLiteral("nextTrackId"), qint64(project.nextTrackId)},
        {QStringLiteral("subtitleStyle"), encodeStyle(SubtitleStyles::all(project.subtitleStyle))}
    };
    return QJsonDocument(root).toJson();
}

bool ProjectFile::load(const QString &path, StudioProject &project, QString &error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error = file.errorString();
        return false;
    }

    // 多讀 1 個位元組以偵測是否超出 128 MiB 上限，避免一次載入無限大檔案。
    const QByteArray bytes = file.read(maxProjectBytes + 1);
    if (file.error() != QFileDevice::NoError) {
        error = file.errorString();
        return false;
    }
    return decode(bytes, path, project, error);
}

bool ProjectFile::save(const QString &path, const StudioProject &project, QString &error)
{
    if (!project.subtitleStyle.textColor.isValid()
        || !project.subtitleStyle.outlineColor.isValid()
        || !project.subtitleStyle.backgroundColor.isValid()
        || !project.subtitleStyle.shadowColor.isValid()) {
        error = QStringLiteral("專案字幕樣式含無效顏色。");
        return false;
    }

    // 寫入磁碟前先做一次完整的記憶體往返解碼驗證，確保輸出的 JSON 100% 可重新載入。
    const QByteArray bytes = encode(project, path);
    StudioProject validated;
    if (!decode(bytes, path, validated, error)) {
        return false;
    }

    QSaveFile saveFile(path);
    if (!saveFile.open(QIODevice::WriteOnly)
        || saveFile.write(bytes) != bytes.size()
        || !saveFile.commit()) {
        error = saveFile.errorString();
        return false;
    }
    return true;
}

// ============================================================================
// SrtFileHandler：UTF-8 SRT 解析與原子匯出
// ============================================================================

bool SrtFileHandler::load(const QString &path, QVector<SubtitleItem> &items, QString &error)
{
    error.clear();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error = file.errorString();
        return false;
    }

    QByteArray bytes = file.readAll();
    if (file.error() != QFileDevice::NoError) {
        error = file.errorString();
        return false;
    }
    if (bytes.startsWith(QByteArray::fromHex("efbbbf"))) {
        bytes.remove(0, 3);
    }

    // 嚴格驗證 UTF-8 完整性，拒絕將錯誤編碼靜默替換為亂碼字元。
    QString content = QString::fromUtf8(bytes);
    if (content.toUtf8() != bytes) {
        error = QStringLiteral("字幕檔不是有效的 UTF-8 編碼，請先轉存為 UTF-8 後再匯入。");
        return false;
    }
    if (content.startsWith(QChar(0xfeff))) {
        content.remove(0, 1);
    }

    content.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    content.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    const QStringList lines = content.split(QLatin1Char('\n'));

    QVector<SubtitleItem> parsed;
    qsizetype i = 0;

    // 先完整解析至暫存陣列，任何區塊格式不合法皆保留呼叫端既有字幕不動。
    while (i < lines.size()) {
        if (lines[i].trimmed().isEmpty()) {
            ++i;
            continue;
        }

        const qsizetype blockStartLine = i + 1;
        bool numberOk = false;
        const int cueNumber = lines[i++].trimmed().toInt(&numberOk);

        SubtitleItem item;
        bool validBlock = numberOk && cueNumber > 0 && i < lines.size();
        if (validBlock) {
            const QStringList timeParts = lines[i++].split(QStringLiteral("-->"));
            validBlock = (timeParts.size() == 2)
                && SubtitleItem::parseTime(timeParts[0], item.startMs)
                && SubtitleItem::parseTime(timeParts[1], item.endMs)
                && SubtitleTimePolicy::valid(item.startMs, item.endMs);
        }

        QStringList textLines;
        while (validBlock && i < lines.size() && !lines[i].trimmed().isEmpty()) {
            textLines.append(lines[i++]);
        }
        if (!validBlock || textLines.isEmpty()) {
            error = QStringLiteral("第 %1 行附近的 SRT 格式無效：請確認編號、時間及非空白字幕內容。")
                        .arg(blockStartLine);
            return false;
        }

        item.number = int(parsed.size() + 1);
        item.text = textLines.join(QLatin1Char('\n'));
        parsed.append(std::move(item));
    }

    items = std::move(parsed);
    return true;
}

bool SrtFileHandler::save(const QString &path, const QVector<SubtitleItem> &items, QString &error)
{
    error.clear();
    const QString invalidCueError =
        QStringLiteral("字幕時間或內容無效；內容不可為空或包含空白分隔行。");

    for (const SubtitleItem &item : items) {
        if (!SubtitleTimePolicy::valid(item.startMs, item.endMs)
            || item.text.trimmed().isEmpty()
            || item.text.contains(QLatin1Char('\r'))) {
            error = invalidCueError;
            return false;
        }

        const QStringList lines = item.text.split(QLatin1Char('\n'));
        // 完全無字元的空行優先回報一般格式錯誤；僅含空白字元的分隔行則回報專屬提示。
        if (lines.contains(QString())) {
            error = invalidCueError;
            return false;
        }
        for (const QString &line : lines) {
            if (line.trimmed().isEmpty()) {
                error = QStringLiteral("字幕內容不可包含空白分隔行。");
                return false;
            }
        }
    }

    // 使用 QSaveFile 寫入暫存檔後原子提交，中途寫入失敗時保留原檔不受損。
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        error = file.errorString();
        return false;
    }

    QTextStream stream(&file);
    applyUtf8Encoding(stream);
    for (qsizetype i = 0; i < items.size(); ++i) {
        const SubtitleItem &item = items[i];
        stream << (i + 1) << '\n'
               << SubtitleItem::formatTime(item.startMs) << " --> "
               << SubtitleItem::formatTime(item.endMs) << '\n'
               << item.text << "\n\n";
    }

    stream.flush();
    if (stream.status() != QTextStream::Ok) {
        error = QStringLiteral("寫入失敗。");
        return false;
    }
    if (!file.commit()) {
        error = file.errorString();
        return false;
    }
    return true;
}

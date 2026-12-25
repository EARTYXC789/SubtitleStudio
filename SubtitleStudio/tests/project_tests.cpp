#include "projectfile.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QTemporaryDir>
#include <cstdio>
#include <cstdlib>

static void check(bool ok, const char *message)
{
    if (!ok) {
        qCritical() << message;
        std::exit(1);
    }
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir dir;
    QString error;
    StudioProject p;
    StudioProject out;

    // 1. 驗證空專案與多軌完整樣式／定位（SSP Schema 2）讀寫往返及三層繼承解析
    const QString path = dir.filePath(QString::fromUtf8("中文 project.ssp"));
    check(ProjectFile::save(path, p, error) && ProjectFile::load(path, out, error), "empty project");

    p.tracks = {{7, QString::fromUtf8("字幕")}, {2, QStringLiteral("S2")}};
    p.selectedTrack = 7;
    p.nextTrackId = 8;
    p.videoPath = dir.filePath(QStringLiteral("missing video.mp4"));
    p.position = 1234;
    p.zoom = 200;
    p.snapping = false;
    p.cues = {{1, 123, 9876, QString::fromUtf8("你好\nworld"), 2, 42}};
    p.nextCueId = 43;

    p.subtitleStyle.family = QStringLiteral("Example Sans");
    p.subtitleStyle.size = 72;
    p.subtitleStyle.weight = QFont::Bold;
    p.subtitleStyle.textColor = QColor(15, 25, 35, 220);
    p.subtitleStyle.outlineColor = QColor(6, 16, 26, 190);
    p.subtitleStyle.horizontalAlignment = Qt::AlignRight;
    p.subtitleStyle.outlineWidth = 5.5;
    p.subtitleStyle.position = 0.7;
    p.subtitleStyle.lineSpacing = 8;
    p.subtitleStyle.trackSpacing = 21;
    p.subtitleStyle.horizontalPadding = 19;
    p.subtitleStyle.verticalPadding = 9;
    p.subtitleStyle.safeHorizontal = 0.07;
    p.subtitleStyle.safeVertical = 0.09;
    p.subtitleStyle.underline = true;
    p.subtitleStyle.backgroundRadius = 10;
    p.subtitleStyle.shadowBlur = 5;

    p.tracks[1].visible = false;
    p.tracks[1].locked = true;
    p.tracks[1].exportEnabled = false;
    p.tracks[1].styleOverride = {
        {QStringLiteral("size"), 48},
        {QStringLiteral("italic"), true},
        {QStringLiteral("outlineWidth"), 7.0}
    };
    p.cues[0].styleOverride = {
        {QStringLiteral("italic"), false},
        {QStringLiteral("outlineWidth"), 0.0},
        {QStringLiteral("textColor"), QColor(1, 2, 3, 0)}
    };
    p.cues[0].placement = {true, 0.2, 0.8, SubtitlePlacement::BottomLeft, 0.45, 0.3, false};

    check(ProjectFile::save(path, p, error) && ProjectFile::load(path, out, error), "multitrack round trip");
    check(out.subtitleStyle == p.subtitleStyle, "complete project style round trip");
    check(out.sourceSchema == 2
              && out.tracks[1].styleOverride == p.tracks[1].styleOverride
              && !out.tracks[1].visible
              && out.tracks[1].locked
              && !out.tracks[1].exportEnabled,
          "schema 2 track state");
    check(out.cues[0].styleOverride == p.cues[0].styleOverride
              && out.cues[0].placement == p.cues[0].placement,
          "schema 2 cue appearance");

    const SubtitleStyle resolved = SubtitleStyles::resolveLayered(
        out.subtitleStyle, out.tracks[1].styleOverride, out.cues[0].styleOverride);
    check(resolved.size == 48
              && !resolved.italic
              && resolved.outlineWidth == 0.0
              && resolved.textColor.alpha() == 0
              && resolved.underline,
          "layered inheritance preserves explicit false, zero and alpha");
    check(out.cues[0].id == 42
              && out.cues[0].trackId == 2
              && out.cues[0].text == p.cues[0].text
              && out.cues[0].startMs == 123
              && out.cues[0].endMs == 9876,
          "cue round trip");
    check(out.tracks[0].id == 7
              && out.tracks[1].id == 2
              && out.videoPath == p.videoPath
              && out.position == 1234
              && !out.snapping,
          "metadata and missing video preserved");

    // 2. 驗證另存子目錄相對路徑重算與 Schema 1 向下相容遷移
    QDir().mkpath(dir.filePath(QStringLiteral("nested")));
    const QString moved = dir.filePath(QStringLiteral("nested/moved.ssp"));
    check(ProjectFile::save(moved, p, error)
              && ProjectFile::load(moved, out, error)
              && QDir::cleanPath(out.videoPath) == p.videoPath,
          "save as rebases path");

    const QJsonObject original = QJsonDocument::fromJson(ProjectFile::encode(p, path)).object();
    QJsonObject legacy = original;
    legacy[QStringLiteral("schemaVersion")] = 1;
    check(ProjectFile::decode(QJsonDocument(legacy).toJson(), path, out, error)
              && out.sourceSchema == 1
              && out.subtitleStyle.size == 72
              && !out.subtitleStyle.underline
              && out.tracks[1].visible
              && !out.tracks[1].locked
              && out.tracks[1].exportEnabled
              && !out.cues[0].placement.manual
              && out.cues[0].styleOverride.isEmpty(),
          "schema 1 migrates legacy fields only");

    legacy.remove(QStringLiteral("subtitleStyle"));
    check(ProjectFile::decode(QJsonDocument(legacy).toJson(), path, out, error)
              && out.subtitleStyle == SubtitleStyle{}
              && out.cues[0].id == 42,
          "legacy uses stable defaults");
    check(ProjectFile::decode(QJsonDocument(original).toJson(), path, out, error), "restore styled fixture");

    // 3. 驗證缺欄、型別錯誤、非法樣式／定位、重複 ID、懸空參照與損毀 JSON 的交易式拒絕
    for (const QString &key : original.keys()) {
        QJsonObject mutated = original;
        mutated.remove(key);
        check(!ProjectFile::decode(QJsonDocument(mutated).toJson(), path, out, error)
                  && out.cues[0].id == 42,
              "missing field transactional rejection");
    }

    const QJsonObject invalidStyle{
        {QStringLiteral("family"), QStringLiteral("")},
        {QStringLiteral("size"), 97},
        {QStringLiteral("weight"), 1.5},
        {QStringLiteral("textColor"), QStringLiteral("#ZZ443322")},
        {QStringLiteral("outlineColor"), false},
        {QStringLiteral("outlineWidth"), -1},
        {QStringLiteral("horizontalAlignment"), 3},
        {QStringLiteral("position"), 2},
        {QStringLiteral("lineSpacing"), QStringLiteral("NaN")},
        {QStringLiteral("trackSpacing"), 200},
        {QStringLiteral("horizontalPadding"), -1},
        {QStringLiteral("verticalPadding"), 200},
        {QStringLiteral("safeHorizontal"), 0.5},
        {QStringLiteral("safeVertical"), QStringLiteral("Infinity")}
    };
    for (auto it = invalidStyle.begin(); it != invalidStyle.end(); ++it) {
        QJsonObject mutated = original;
        QJsonObject style = mutated[QStringLiteral("subtitleStyle")].toObject();
        style[it.key()] = it.value();
        mutated[QStringLiteral("subtitleStyle")] = style;
        check(!ProjectFile::decode(QJsonDocument(mutated).toJson(), path, out, error)
                  && out.subtitleStyle == p.subtitleStyle
                  && out.cues[0].id == 42,
              "invalid style rejected transactionally");
    }

    for (const QString &key : original.keys()) {
        QJsonObject mutated = original;
        mutated[key] = QJsonValue::Null;
        check(!ProjectFile::decode(QJsonDocument(mutated).toJson(), path, out, error),
              "wrong required field type");
    }
    for (const QJsonValue &schemaVal : {QJsonValue(3), QJsonValue(QStringLiteral("1")), QJsonValue(1.5)}) {
        QJsonObject mutated = original;
        mutated[QStringLiteral("schemaVersion")] = schemaVal;
        check(!ProjectFile::decode(QJsonDocument(mutated).toJson(), path, out, error), "schema rejection");
    }

    const QJsonObject invalidPlacements[]{
        QJsonObject{{QStringLiteral("mode"), QStringLiteral("bad")}},
        QJsonObject{{QStringLiteral("mode"), QStringLiteral("manual")},
                    {QStringLiteral("anchor"), QStringLiteral("bad")}},
        QJsonObject{{QStringLiteral("mode"), QStringLiteral("manual")},
                    {QStringLiteral("width"), 0.01}},
        QJsonObject{{QStringLiteral("mode"), QStringLiteral("manual")},
                    {QStringLiteral("wrap"), QJsonValue::Null}}
    };
    for (const QJsonObject &invalidPlacement : invalidPlacements) {
        QJsonObject mutated = original;
        QJsonArray list = mutated[QStringLiteral("cues")].toArray();
        QJsonObject cue = list[0].toObject();
        cue[QStringLiteral("placement")] = invalidPlacement;
        list[0] = cue;
        mutated[QStringLiteral("cues")] = list;
        check(!ProjectFile::decode(QJsonDocument(mutated).toJson(), path, out, error)
                  && out.cues[0].placement == p.cues[0].placement,
              "malformed placement preserves current document");
    }

    for (const char *key : {"id", "trackId", "startMs", "endMs"}) {
        QJsonObject mutated = original;
        QJsonArray arr = mutated[QStringLiteral("cues")].toArray();
        QJsonObject cue = arr[0].toObject();
        cue[QLatin1String(key)] = -1;
        arr[0] = cue;
        mutated[QStringLiteral("cues")] = arr;
        check(!ProjectFile::decode(QJsonDocument(mutated).toJson(), path, out, error),
              "invalid cue rejection");
    }

    {
        QJsonObject mutated = original;
        QJsonArray arr = mutated[QStringLiteral("cues")].toArray();
        arr.append(arr[0]);
        mutated[QStringLiteral("cues")] = arr;
        check(!ProjectFile::decode(QJsonDocument(mutated).toJson(), path, out, error), "duplicate id");
    }
    {
        QJsonObject mutated = original;
        QJsonArray arr = mutated[QStringLiteral("tracks")].toArray();
        arr.append(arr[0]);
        mutated[QStringLiteral("tracks")] = arr;
        check(!ProjectFile::decode(QJsonDocument(mutated).toJson(), path, out, error), "duplicate track id");
    }

    for (const char *key : {"id", "name"}) {
        QJsonObject mutated = original;
        QJsonArray arr = mutated[QStringLiteral("tracks")].toArray();
        QJsonObject trk = arr[0].toObject();
        trk.remove(QLatin1String(key));
        arr[0] = trk;
        mutated[QStringLiteral("tracks")] = arr;
        check(!ProjectFile::decode(QJsonDocument(mutated).toJson(), path, out, error),
              "missing track field");
    }
    for (const char *key : {"id", "trackId", "startMs", "endMs", "text"}) {
        QJsonObject mutated = original;
        QJsonArray arr = mutated[QStringLiteral("cues")].toArray();
        QJsonObject cue = arr[0].toObject();
        cue.remove(QLatin1String(key));
        arr[0] = cue;
        mutated[QStringLiteral("cues")] = arr;
        check(!ProjectFile::decode(QJsonDocument(mutated).toJson(), path, out, error),
              "missing cue field");
    }

    {
        QJsonObject mutated = original;
        QJsonArray arr = mutated[QStringLiteral("cues")].toArray();
        QJsonObject cue = arr[0].toObject();
        cue[QStringLiteral("trackId")] = 6;
        arr[0] = cue;
        mutated[QStringLiteral("cues")] = arr;
        check(!ProjectFile::decode(QJsonDocument(mutated).toJson(), path, out, error),
              "dangling track reference");
    }

    for (const double badTime : {123.5, 3599999999999.0, 3600000000000.0}) {
        QJsonObject mutated = original;
        QJsonArray arr = mutated[QStringLiteral("cues")].toArray();
        QJsonObject cue = arr[0].toObject();
        cue[QStringLiteral("startMs")] = badTime;
        arr[0] = cue;
        mutated[QStringLiteral("cues")] = arr;
        check(!ProjectFile::decode(QJsonDocument(mutated).toJson(), path, out, error),
              "fractional or invalid time");
    }

    check(!ProjectFile::decode(QByteArray("{\"name\":\"") + QByteArray(1, char(0xff)) + "\"}",
                               path, out, error),
          "invalid UTF8");
    check(!ProjectFile::decode("{broken", path, out, error) && out.cues[0].id == 42,
          "broken JSON preserves output");

    // 4. 驗證儲存失敗保護原檔、53-bit 最大精確整數邊界、跨磁碟區路徑與萬筆效能基準
    QFile oldFile(path);
    check(oldFile.open(QIODevice::ReadOnly), "read original");
    const QByteArray beforeBytes = oldFile.readAll();
    oldFile.close();

    p.nextCueId = 1;
    check(!ProjectFile::save(path, p, error), "invalid save rejected");
    check(oldFile.open(QIODevice::ReadOnly) && oldFile.readAll() == beforeBytes,
          "failed save preserves existing bytes");
    oldFile.close();
    p.nextCueId = 43;

    check(!ProjectFile::save(dir.filePath(QStringLiteral("absent/file.ssp")), p, error), "I/O failure");

    StudioProject extremes = p;
    extremes.cues[0].id = 9007199254740990ULL;
    extremes.nextCueId = 9007199254740991ULL;
    extremes.cues[0].startMs = 3599999999998LL;
    extremes.cues[0].endMs = 3599999999999LL;
    check(ProjectFile::save(path, extremes, error)
              && ProjectFile::load(path, out, error)
              && out.cues[0].id == extremes.cues[0].id
              && out.cues[0].startMs == extremes.cues[0].startMs
              && out.cues[0].endMs == extremes.cues[0].endMs,
          "maximum exact IDs and SRT times round trip");

#ifdef Q_OS_WIN
    StudioProject crossDrive = p;
    crossDrive.videoPath = QStringLiteral("Z:/portable/video.mp4");
    check(QJsonDocument::fromJson(ProjectFile::encode(crossDrive, path))
              .object()[QStringLiteral("videoPath")].toString() == crossDrive.videoPath,
          "cross-drive source keeps absolute path");
#endif

    for (const int count : {100, 1000, 10000}) {
        p.cues.clear();
        p.cues.reserve(count);
        for (int i = 0; i < count; ++i) {
            p.cues.append({i + 1, i * 1000LL, i * 1000LL + 500, QStringLiteral("cue"), 7, quint64(i + 1)});
        }
        p.nextCueId = quint64(count + 1);

        QElapsedTimer timer;
        timer.start();
        check(ProjectFile::save(path, p, error), "performance save");
        const qint64 saveNs = timer.nsecsElapsed();

        timer.restart();
        check(ProjectFile::load(path, out, error) && out.cues.size() == count, "performance load");
        std::printf("PROJECT_PERF %d save_ns %lld load_ns %lld\n",
                    count,
                    static_cast<long long>(saveNs),
                    static_cast<long long>(timer.nsecsElapsed()));
    }
    return 0;
}

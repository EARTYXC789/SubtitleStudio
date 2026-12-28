#include "videoexporter.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTemporaryFile>
#include <QThread>
#include <QTimer>
#include <QVariant>
#include <QtGlobal>
#include <QtMath>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <limits>

// ============================================================================
// 執行檔搜尋、路徑正規化與原生檔案身分比對
// ============================================================================

QString VideoExporter::resolveExecutable(const QString &path)
{
    if (path.trimmed().isEmpty()) {
        const QString bundled = QStandardPaths::findExecutable(
            QStringLiteral("ffmpeg"),
            {QCoreApplication::applicationDirPath() + QStringLiteral("/ffmpeg")});
        return bundled.isEmpty() ? QStandardPaths::findExecutable(QStringLiteral("ffmpeg")) : bundled;
    }
    const QFileInfo info(path);
    return (info.isFile() && info.isExecutable()) ? info.absoluteFilePath() : QString();
}

QString VideoExporter::resolveProbe(const QString &executable)
{
    const QString program = resolveExecutable(executable);
    if (program.isEmpty()) {
        return QStandardPaths::findExecutable(QStringLiteral("ffprobe"));
    }

    // 優先選用與指定 ffmpeg 位於同一目錄下的 ffprobe，確保影音工具版本一致。
    const QString siblingName =
#ifdef Q_OS_WIN
        QStringLiteral("ffprobe.exe");
#else
        QStringLiteral("ffprobe");
#endif
    const QString siblingPath = QDir(QFileInfo(program).absolutePath()).filePath(siblingName);
    const QString resolvedSibling = resolveExecutable(siblingPath);
    return resolvedSibling.isEmpty()
        ? QStandardPaths::findExecutable(QStringLiteral("ffprobe"))
        : resolvedSibling;
}

bool VideoExporter::sameFile(const QString &a, const QString &b)
{
    if (a.isEmpty() || b.isEmpty()) {
        return false;
    }

#ifdef Q_OS_WIN
    const auto queryHandleInfo = [](const QString &path, BY_HANDLE_FILE_INFORMATION &info) {
        const QString nativePath = QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath());
        HANDLE handle = CreateFileW(
            reinterpret_cast<LPCWSTR>(nativePath.utf16()),
            FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr,
            OPEN_EXISTING,
            FILE_FLAG_BACKUP_SEMANTICS,
            nullptr);
        if (handle == INVALID_HANDLE_VALUE) {
            return false;
        }
        const bool ok = (GetFileInformationByHandle(handle, &info) != 0);
        CloseHandle(handle);
        return ok;
    };

    BY_HANDLE_FILE_INFORMATION leftInfo{};
    BY_HANDLE_FILE_INFORMATION rightInfo{};
    if (queryHandleInfo(a, leftInfo)
        && queryHandleInfo(b, rightInfo)
        && leftInfo.dwVolumeSerialNumber == rightInfo.dwVolumeSerialNumber
        && leftInfo.nFileIndexHigh == rightInfo.nFileIndexHigh
        && leftInfo.nFileIndexLow == rightInfo.nFileIndexLow) {
        return true;
    }
#else
    struct stat leftStat{};
    struct stat rightStat{};
    const QByteArray fromName = QFile::encodeName(a);
    const QByteArray toName = QFile::encodeName(b);
    if (::stat(fromName.constData(), &leftStat) == 0
        && ::stat(toName.constData(), &rightStat) == 0
        && leftStat.st_dev == rightStat.st_dev
        && leftStat.st_ino == rightStat.st_ino) {
        return true;
    }
#endif

    const auto normalizedKey = [](const QString &path) {
        const QFileInfo info(path);
        return info.exists() ? info.canonicalFilePath() : QDir::cleanPath(info.absoluteFilePath());
    };

#ifdef Q_OS_WIN
    return normalizedKey(a).compare(normalizedKey(b), Qt::CaseInsensitive) == 0;
#else
    return normalizedKey(a) == normalizedKey(b);
#endif
}

QString VideoExporter::normalizedTarget(const QString &path)
{
    if (path.trimmed().isEmpty()) {
        return {};
    }
    const QFileInfo info(path);
    QString fileName = info.fileName();
    if (fileName.isEmpty() || fileName == QLatin1String(".") || fileName == QLatin1String("..")) {
        return {};
    }
    if (!fileName.endsWith(QLatin1String(".mp4"), Qt::CaseInsensitive)) {
        fileName += QStringLiteral(".mp4");
    }

    // 先解析父目錄的真實正規路徑，避免透過目錄符號連結別名繞過衝突檢查。
    const QString parentCanonical = info.dir().canonicalPath();
    return parentCanonical.isEmpty() ? QString() : QDir(parentCanonical).absoluteFilePath(fileName);
}

QString VideoExporter::targetError(const ExportSettings &s)
{
    if (s.target.isEmpty() || !s.target.endsWith(QLatin1String(".mp4"), Qt::CaseInsensitive)) {
        return QStringLiteral("輸出檔名必須為 .mp4 格式");
    }

    const QFileInfo target(s.target);
#ifdef Q_OS_WIN
    const QString fileName = target.fileName();
    if (fileName.contains(QLatin1Char(':'))
        || fileName.endsWith(QLatin1Char(' '))
        || fileName.endsWith(QLatin1Char('.'))) {
        return QStringLiteral("輸出檔名不可包含冒號資料流（:）或以空白、句點結尾");
    }
#endif

    if (target.isSymLink() || target.isDir()) {
        return QStringLiteral("輸出位置必須是檔案，不可指向資料夾或捷徑連結");
    }
    if (sameFile(s.source, s.target)) {
        return QStringLiteral("不得覆寫來源影片");
    }
    for (const QString &protectedPath : s.protectedPaths) {
        if (!protectedPath.isEmpty() && sameFile(protectedPath, s.target)) {
            return QStringLiteral("不得覆寫目前專案或字幕檔");
        }
    }
    if (target.exists() && !s.overwrite) {
        return QStringLiteral("目標已存在，必須先確認覆寫");
    }
    return {};
}

// ============================================================================
// ffprobe 媒體資訊解析與串流對應檢查
// ============================================================================

namespace {

bool readStreamTime(const QJsonObject &object,
                    const char *secondsKey,
                    const char *ticksKey,
                    bool requirePositive,
                    qint64 &msOut,
                    qint64 *microsecondsOut = nullptr)
{
    const auto isAcceptableSeconds = [requirePositive](double seconds) {
        return std::isfinite(seconds)
            && std::abs(seconds) < 3600000000.0
            && (!requirePositive || seconds >= 0.0005);
    };

    bool ok = false;
    double seconds = object[QLatin1String(secondsKey)].toVariant().toDouble(&ok);
    if (!ok || !isAcceptableSeconds(seconds)) {
        if (!ticksKey) {
            return false;
        }
        const QStringList baseParts = object[QStringLiteral("time_base")].toString().split(QLatin1Char('/'));
        if (baseParts.size() != 2) {
            return false;
        }
        bool numOk = false;
        bool denOk = false;
        bool ticksOk = false;
        const qint64 numerator = baseParts[0].toLongLong(&numOk);
        const qint64 denominator = baseParts[1].toLongLong(&denOk);
        const qint64 ticks = object[QLatin1String(ticksKey)].toVariant().toLongLong(&ticksOk);
        if (!numOk || !denOk || !ticksOk || numerator <= 0 || denominator <= 0) {
            return false;
        }
        seconds = double(ticks) * (double(numerator) / double(denominator));
        if (!isAcceptableSeconds(seconds)) {
            return false;
        }
    }

    msOut = qRound64(seconds * 1000.0);
    if (microsecondsOut) {
        *microsecondsOut = qRound64(seconds * 1000000.0);
    }
    return true;
}

// 排除內嵌封面圖（attached_pic）並核對 Qt 預覽流，無法唯一識別實際影片流時保守拒絕輸出。
int selectUniqueVideoStream(const QJsonArray &streams, const ExportVideoTrack &track)
{
    int candidate = -1;
    int realVideoStreams = 0;
    int allVideoStreams = 0;
    int sizeMatches = 0;
    QSize candidateSize;

    for (const QJsonValue value : streams) {
        const QJsonObject stream = value.toObject();
        const int index = stream[QStringLiteral("index")].toInt(-1);
        const QSize size(stream[QStringLiteral("width")].toInt(),
                         stream[QStringLiteral("height")].toInt());
        if (index < 0 || stream[QStringLiteral("codec_type")] != QLatin1String("video")) {
            continue;
        }
        ++allVideoStreams;
        if (track.codedSize == size && !size.isEmpty()) {
            ++sizeMatches;
        }
        if (stream[QStringLiteral("disposition")].toObject()[QStringLiteral("attached_pic")].toInt() != 0) {
            continue;
        }
        ++realVideoStreams;
        if (size.isEmpty() || size.width() > 32768 || size.height() > 32768) {
            continue;
        }
        candidate = index;
        candidateSize = size;
    }

    if (realVideoStreams != 1 || candidate < 0) {
        return -1;
    }
    if (track.count == 0) {
        return candidate; // 無即時 Qt 播放器介入的純容器探測（如輸出後驗證）。
    }
    if (track.ordinal < 0 || track.ordinal >= track.count) {
        return -1;
    }
    if (allVideoStreams == 1 && track.count == 1) {
        return candidate;
    }
    return (sizeMatches == 1 && track.codedSize == candidateSize) ? candidate : -1;
}

double parseProbeRatio(const QJsonValue &value)
{
    const QStringList parts = value.toString().split(QLatin1Char(':'));
    if (parts.size() != 2) {
        return 0.0;
    }
    const int numerator = parts[0].toInt();
    const int denominator = parts[1].toInt();
    return (numerator > 0 && denominator > 0) ? (double(numerator) / double(denominator)) : 0.0;
}

bool parseProbeDocument(const QJsonDocument &document,
                        ExportMediaInfo &output,
                        QString &error,
                        const ExportVideoTrack &track)
{
    error.clear();
    if (!document.isObject()) {
        error = QStringLiteral("無法解析影片資訊（ffprobe 回傳格式異常）");
        return false;
    }

    ExportMediaInfo info;
    const QJsonObject root = document.object();
    const QJsonArray streams = root[QStringLiteral("streams")].toArray();
    const int videoStream = selectUniqueVideoStream(streams, track);

    for (const QJsonValue value : streams) {
        const QJsonObject stream = value.toObject();
        const QString type = stream[QStringLiteral("codec_type")].toString();
        const int index = stream[QStringLiteral("index")].toInt(-1);
        if (index < 0) {
            continue;
        }

        if (type == QLatin1String("audio")
            && stream[QStringLiteral("sample_rate")].toString().toInt() > 0
            && stream[QStringLiteral("channels")].toInt() > 0) {
            info.audioStreams.append(index);
            ExportAudioInfo audio;
            audio.index = index;
            const QJsonObject tags = stream[QStringLiteral("tags")].toObject();
            audio.language = tags[QStringLiteral("language")].toString();
            audio.title = tags[QStringLiteral("title")].toString();
            audio.hasStart = readStreamTime(stream, "start_time", "start_pts", false, audio.start);
            audio.hasDuration = readStreamTime(stream, "duration", "duration_ts", true, audio.duration);
            info.audioDetails.append(std::move(audio));
        }

        if (type != QLatin1String("video") || index != videoStream) {
            continue;
        }

        int width = stream[QStringLiteral("width")].toInt();
        int height = stream[QStringLiteral("height")].toInt();
        const double sar = parseProbeRatio(stream[QStringLiteral("sample_aspect_ratio")]);
        double aspect = parseProbeRatio(stream[QStringLiteral("display_aspect_ratio")]);
        if (aspect <= 0.0) {
            aspect = double(width) * (sar > 0.0 ? sar : 1.0) / double(height);
        }

        double rotation = stream[QStringLiteral("tags")].toObject()[QStringLiteral("rotate")].toString().toDouble();
        for (const QJsonValue entry : stream[QStringLiteral("side_data_list")].toArray()) {
            const QJsonObject sideData = entry.toObject();
            if (sideData.contains(QStringLiteral("rotation"))) {
                rotation = sideData[QStringLiteral("rotation")].toDouble();
            }
            if (sideData[QStringLiteral("displaymatrix")].isString()) {
                info.displayMatrix = sideData[QStringLiteral("displaymatrix")].toString();
            }
        }

        if (!std::isfinite(rotation) || std::abs(rotation) > 360000.0) {
            error = QStringLiteral("無效旋轉資訊");
            return false;
        }
        const int roundedAngle = qRound(rotation);
        const int angle = (roundedAngle % 360 + 360) % 360;
        if (angle % 90 != 0 || std::abs(rotation - roundedAngle) > 0.01) {
            error = QStringLiteral("暫不支援非 90° 倍數旋轉角度的影片");
            return false;
        }

        info.rotation = angle;
        if (angle == 90 || angle == 270) {
            std::swap(width, height);
            aspect = 1.0 / aspect;
        }
        if (!std::isfinite(aspect) || aspect < 1.0 / 32768.0 || aspect > 32768.0) {
            error = QStringLiteral("無效影片長寬比");
            return false;
        }

        // H.264 yuv420p 要求偶數長寬，奇數像素尺寸向上補齊 1 像素（與 FFmpeg pad 濾鏡一致）。
        info.resolution = {width + (width % 2), height + (height % 2)};
        info.displayAspect = aspect;
        info.videoStream = index;

        const QStringList timeBaseParts = stream[QStringLiteral("time_base")].toString().split(QLatin1Char('/'));
        if (timeBaseParts.size() == 2) {
            const int numerator = timeBaseParts[0].toInt();
            const int denominator = timeBaseParts[1].toInt();
            if (numerator > 0 && denominator > 0) {
                info.videoTimeBase = QStringLiteral("%1:%2").arg(numerator).arg(denominator);
            }
        }
        info.hasVideoStart = readStreamTime(stream, "start_time", "start_pts", false, info.videoStart);
        info.hasVideoDuration = readStreamTime(stream, "duration", "duration_ts", true, info.duration);
    }

    if (info.videoStream < 0) {
        error = QStringLiteral("偵測到多個視訊軌道，無法確認與預覽畫面對應的影片流，請改用僅含單一視訊軌的影片檔。");
        return false;
    }

    const QJsonObject formatObj = root[QStringLiteral("format")].toObject();
    readStreamTime(formatObj, "duration", nullptr, true, info.containerDuration);
    info.hasOrigin = readStreamTime(formatObj, "start_time", nullptr, false, info.origin, &info.originUs);

    output = std::move(info);
    return true;
}

} // namespace

bool VideoExporter::parseProbe(const QByteArray &bytes,
                               ExportMediaInfo &output,
                               QString &error,
                               ExportVideoTrack track)
{
    return parseProbeDocument(QJsonDocument::fromJson(bytes), output, error, track);
}

// ============================================================================
// FFmpeg 命令列組裝、進度計算與非同步程序管線
// ============================================================================

QStringList VideoExporter::arguments(const ExportSettings &s, const QString &output, bool hasOverlay)
{
    // 以 copyts + start_at_zero 對齊容器相對零點；主影片流決定每一幀時間戳，passthrough 保留原始 VFR。
    QStringList args{
        QStringLiteral("-nostdin"),
        QStringLiteral("-n"),
        QStringLiteral("-xerror"),
        QStringLiteral("-abort_on"),
        QStringLiteral("empty_output+empty_output_stream"),
        QStringLiteral("-copyts"),
        QStringLiteral("-start_at_zero"),
        QStringLiteral("-i"),
        s.source
    };

    const QString videoInput = QStringLiteral("0:%1").arg(s.videoStream);
    QString videoFilters = QStringLiteral("pad=ceil(iw/2)*2:ceil(ih/2)*2");
    if (s.displayAspect > 0.0) {
        videoFilters += QStringLiteral(",setdar=dar=%1:max=65535").arg(s.displayAspect, 0, 'g', 12);
    }

    if (hasOverlay) {
        args << QStringLiteral("-f") << QStringLiteral("concat")
             << QStringLiteral("-safe") << QStringLiteral("0")
             << QStringLiteral("-protocol_whitelist") << QStringLiteral("file")
             << QStringLiteral("-i") << QLatin1String(SubtitleOverlay::manifestName);

        const QString filterGraph = QStringLiteral(
            "[%1]%2[base];[1:v]format=rgba[caption];"
            "[base][caption]overlay=eof_action=repeat:repeatlast=1:shortest=0:format=yuv420:alpha=straight[out]")
            .arg(videoInput, videoFilters);
        args << QStringLiteral("-filter_complex") << filterGraph
             << QStringLiteral("-map") << QStringLiteral("[out]");
    } else {
        args << QStringLiteral("-map") << videoInput
             << QStringLiteral("-vf") << videoFilters;
    }

    if (s.audioStream >= 0) {
        args << QStringLiteral("-map") << QStringLiteral("0:%1").arg(s.audioStream);
    }

    args << QStringLiteral("-c:v") << QStringLiteral("libx264")
         << QStringLiteral("-pix_fmt") << QStringLiteral("yuv420p")
         << QStringLiteral("-crf") << QString::number(s.crf)
         << QStringLiteral("-preset") << QStringLiteral("medium");

    if (s.audioStream >= 0) {
        args << QStringLiteral("-c:a") << QStringLiteral("aac");
    } else {
        args << QStringLiteral("-an");
    }

    args << QStringLiteral("-fps_mode:v:0") << QStringLiteral("passthrough")
         << QStringLiteral("-enc_time_base:v:0") << s.videoTimeBase
         << QStringLiteral("-avoid_negative_ts") << QStringLiteral("disabled")
         << QStringLiteral("-metadata:s:v:0") << QStringLiteral("rotate=0")
         << QStringLiteral("-progress") << QStringLiteral("pipe:1")
         << QStringLiteral("-nostats")
         << QStringLiteral("-movflags") << QStringLiteral("+faststart")
         << QStringLiteral("-f") << QStringLiteral("mp4")
         << output;
    return args;
}

int VideoExporter::progressValue(const QByteArray &line, qint64 duration)
{
    if (!line.startsWith("out_time_us=") || duration <= 0) {
        return -1;
    }
    bool ok = false;
    const qint64 elapsedUs = line.mid(12).trimmed().toLongLong(&ok);
    return ok ? int(qBound(0.0, double(elapsedUs) / double(duration) / 10.0, 99.0)) : -1;
}

void VideoExporter::reportProgress(int value)
{
    const int monotonic = qBound(lastProgress, value, 100);
    if (monotonic != lastProgress) {
        lastProgress = monotonic;
        emit progress(monotonic);
    }
}

VideoExporter::VideoExporter(QObject *parent)
    : QObject(parent)
{
    // 讓成員 QProcess 作為子物件跟隨同一執行緒親和性，以便背景媒體探測執行緒重用此類別。
    process.setParent(this);

    watchdog = new QTimer(this);
    watchdog->setSingleShot(true);
    connect(watchdog, &QTimer::timeout, this, [this]() {
        diagnostics = "外部工具無回應或長時間沒有時間戳進展，已中止";
        process.kill();
    });

    connect(&process, &QProcess::readyReadStandardError, this, [this]() {
        diagnostics += process.readAllStandardError();
        diagnostics = diagnostics.right(16384);
    });

    connect(&process, &QProcess::readyReadStandardOutput, this, &VideoExporter::consumeOutput);

    connect(&process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError procError) {
        if (procError == QProcess::FailedToStart) {
            complete(false, QStringLiteral("無法啟動 FFmpeg／ffprobe 工具：") + process.errorString());
        }
    });

    connect(&process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished),
            this, &VideoExporter::processFinished);
}

VideoExporter::~VideoExporter()
{
    if (copyTimer) {
        copyTimer->stop();
        delete copyTimer;
        copyTimer = nullptr;
    }
    if (stopGeneration) {
        stopGeneration->store(true);
    }
    if (subtitleThread) {
        subtitleThread->disconnect(this);
        subtitleThread->wait();
        delete subtitleThread;
        subtitleThread = nullptr;
    }
    process.disconnect(this);
    if (process.state() != QProcess::NotRunning) {
        process.kill();
        process.waitForFinished(3000);
    }
}

void VideoExporter::consumeOutput()
{
    const QByteArray data = process.readAllStandardOutput();
    if (!active) {
        return;
    }

    if (stage != Stage::Encoding && stage != Stage::Decode) {
        capabilities += data;
        if (capabilities.size() > 16LL * 1024 * 1024) {
            diagnostics = "工具輸出過大";
            process.kill();
        }
        return;
    }

    pending += data;
    qsizetype newlineIdx = -1;
    while ((newlineIdx = pending.indexOf('\n')) >= 0) {
        const QByteArray line = pending.left(newlineIdx);
        pending.remove(0, newlineIdx + 1);

        if (line.startsWith("frame=")) {
            bool ok = false;
            const qint64 frames = line.mid(6).trimmed().toLongLong(&ok);
            if (ok) {
                processFrames = frames;
            }
        }
        if (line.startsWith("out_time_us=")) {
            bool ok = false;
            const qint64 timestamp = line.mid(12).trimmed().toLongLong(&ok);
            // 僅當輸出時間戳實際往前推進時才重置無回應看門狗。
            if (ok && timestamp > lastProcessTime) {
                lastProcessTime = timestamp;
                const qint64 activeBytes =
                    QFileInfo(stage == Stage::Decode ? tempOutput : settings.source).size();
                watchdog->start(inactivityTimeout(activeBytes, settings.duration));
            }
        }

        const int pct = progressValue(line, settings.duration);
        if (pct >= 0) {
            const int mapped = (stage == Stage::Encoding)
                ? (15 + pct * 60 / 99)
                : (80 + pct * 17 / 99);
            reportProgress(mapped);
        }
    }

    if (pending.size() > 65536) {
        pending.clear();
    }
}

void VideoExporter::processFinished(int code, QProcess::ExitStatus exitStatus)
{
    watchdog->stop();
    if (!active) {
        return;
    }

    consumeOutput();
    diagnostics += process.readAllStandardError();

    if (cancelled) {
        complete(false, QStringLiteral("已取消輸出"));
        return;
    }
    if (code != 0 || exitStatus != QProcess::NormalExit) {
        complete(false,
                 QStringLiteral("外部工具失敗（檢查影片、空間及權限）：\n")
                     + QString::fromUtf8(diagnostics));
        return;
    }
    if (!sourceUnchanged()) {
        complete(false, QStringLiteral("來源影片檔案已變更，請重新讀取影片資訊並確認音軌後再輸出"));
        return;
    }

    // 外部子程序正常結束且來源檔案未被變動後，依目前階段推進至下一里程碑。
    switch (stage) {
    case Stage::SourceProbe:
        finishSourceProbe();
        return;

    case Stage::Encoders:
        if (!capabilities.contains("libx264")
            || (settings.audioStream >= 0 && !capabilities.contains(" aac "))) {
            complete(false, QStringLiteral("目前的 FFmpeg 缺少 H.264（libx264）或 AAC 編碼器，請更換完整版 FFmpeg"));
            return;
        }
        stage = Stage::Filters;
        launch({QStringLiteral("-hide_banner"), QStringLiteral("-filters")});
        return;

    case Stage::Filters:
        if (!capabilities.contains(" overlay ")
            || !capabilities.contains(" format ")
            || !capabilities.contains(" pad ")
            || !capabilities.contains(" setdar ")) {
            complete(false, QStringLiteral("目前的 FFmpeg 缺少必要的影像合成濾鏡（overlay／format／pad／setdar），請更換完整版 FFmpeg"));
            return;
        }
        reportProgress(5);
        prepareSubtitles();
        return;

    case Stage::Encoding:
        encodedFrames = processFrames;
        stage = Stage::OutputProbe;
        emit statusChanged(QStringLiteral("正在檢查輸出影片格式與串流資訊…"));
        reportProgress(76);
        launch({
            QStringLiteral("-v"), QStringLiteral("error"),
            QStringLiteral("-show_streams"),
            QStringLiteral("-show_format"),
            QStringLiteral("-of"), QStringLiteral("json"),
            tempOutput
        });
        return;

    case Stage::OutputProbe:
        finishOutputProbe();
        return;

    case Stage::Decode:
        if (!diagnostics.trimmed().isEmpty()
            || encodedFrames <= 0
            || processFrames != encodedFrames) {
            complete(false,
                     QStringLiteral("輸出影片完整解碼或影格數驗證失敗：")
                         + QString::fromUtf8(diagnostics));
            return;
        }
        commitOutput();
        return;

    case Stage::Subtitles:
    case Stage::Commit:
        // 字幕影像準備與最終檔案提交各自透過獨立執行緒與計時器推進，不經由 QProcess 回呼。
        return;
    }
}

void VideoExporter::finishSourceProbe()
{
    ExportMediaInfo media;
    QString error;
    if (!parseProbe(capabilities, media, error, settings.previewTrack)) {
        complete(false, error);
        return;
    }

    media.source = probedSource;
    if (inspectionOnly) {
        sourceMedia = media;
        complete(true, {});
        return;
    }
    if (!media.matchesSourceVideo(settings.confirmedMedia)) {
        complete(false, QStringLiteral("來源影片的視訊軌、音軌或時間規格已變更，請重新讀取影片資訊後再輸出"));
        return;
    }

    sourceMedia = media;
    settings.resolution = media.resolution;
    settings.displayAspect = media.displayAspect;
    settings.videoStream = media.videoStream;
    settings.videoTimeBase = media.videoTimeBase;

    // 僅在影片流本身具備起點與時長時才以此裁切字幕上界；容器總時長僅供估算進度百分比。
    settings.videoEnd = (media.hasVideoDuration && media.hasVideoStart && media.hasOrigin)
        ? qMax(qint64(0), media.videoStart - media.origin + media.duration)
        : 0;
    if (media.containerDuration > 0) {
        settings.duration = media.containerDuration;
    } else if (settings.duration <= 0) {
        settings.duration = settings.videoEnd;
    }

    settings.audioStream = -1;
    if (settings.selectedAudioStream >= 0) {
        if (!media.audioStreams.contains(settings.selectedAudioStream)) {
            complete(false, QStringLiteral("所選音軌已不存在或無效，請重新讀取影片音軌後再選擇"));
            return;
        }
        settings.audioStream = settings.selectedAudioStream;
    } else if (settings.selectedAudioStream == -1 && !media.audioStreams.isEmpty()) {
        settings.audioStream = media.audioStreams.first();
    }

    reportProgress(3);
    stage = Stage::Encoders;
    emit statusChanged(QStringLiteral("正在檢查 FFmpeg 編碼環境…"));
    launch({QStringLiteral("-hide_banner"), QStringLiteral("-encoders")});
}

void VideoExporter::finishOutputProbe()
{
    const QJsonDocument document = QJsonDocument::fromJson(capabilities);
    const QJsonObject root = document.object();
    const QString formatName = root[QStringLiteral("format")].toObject()[QStringLiteral("format_name")].toString();
    const qint64 durationToleranceMs = qMax(qint64(500), sourceMedia.duration / 10000);

    ExportMediaInfo media;
    QString error;
    if (!diagnostics.trimmed().isEmpty()
        || !parseProbeDocument(document, media, error, {})
        || !formatName.split(QLatin1Char(',')).contains(QStringLiteral("mp4"))
        || media.resolution != settings.resolution
        || (sourceMedia.hasVideoDuration
            && (!media.hasVideoDuration
                || qAbs(media.duration - sourceMedia.duration) > durationToleranceMs))
        || (settings.audioStream >= 0 && media.audioStreams.isEmpty())) {
        complete(false,
                 QStringLiteral("輸出影片容器、串流或時長驗證失敗：")
                     + error + QString::fromUtf8(diagnostics));
        return;
    }

    bool validVideoCodec = false;
    for (const QJsonValue value : root[QStringLiteral("streams")].toArray()) {
        const QJsonObject stream = value.toObject();
        if (stream[QStringLiteral("index")].toInt(-1) == media.videoStream) {
            validVideoCodec = (stream[QStringLiteral("codec_name")] == QLatin1String("h264")
                               && stream[QStringLiteral("pix_fmt")] == QLatin1String("yuv420p"));
        }
        if (stream[QStringLiteral("codec_type")] == QLatin1String("audio")
            && stream[QStringLiteral("codec_name")] != QLatin1String("aac")) {
            complete(false, QStringLiteral("輸出音訊編碼驗證失敗"));
            return;
        }
    }

    if (settings.audioStream < 0 && !media.audioStreams.isEmpty()) {
        complete(false, QStringLiteral("靜音輸出包含非預期音訊"));
        return;
    }
    if (std::abs(media.displayAspect - settings.displayAspect) > settings.displayAspect * 0.005) {
        complete(false, QStringLiteral("輸出長寬比驗證失敗"));
        return;
    }
    if (!validVideoCodec) {
        complete(false, QStringLiteral("輸出影片的 H.264 編碼或色彩格式（yuv420p）驗證失敗"));
        return;
    }

    const QString timing = timingError(sourceMedia, media, settings.audioStream);
    if (!timing.isEmpty()) {
        complete(false, timing);
        return;
    }

    stage = Stage::Decode;
    emit statusChanged(QStringLiteral("正在進行完整解碼驗證，確保影片可正常播放（可隨時取消）…"));
    reportProgress(80);
    launch({
        QStringLiteral("-abort_on"), QStringLiteral("empty_output+empty_output_stream"),
        QStringLiteral("-progress"), QStringLiteral("pipe:1"),
        QStringLiteral("-nostats"),
        QStringLiteral("-v"), QStringLiteral("error"),
        QStringLiteral("-xerror"),
        QStringLiteral("-nostdin"),
        QStringLiteral("-i"), tempOutput,
        QStringLiteral("-map"), QStringLiteral("0:V:0"),
        QStringLiteral("-map"), QStringLiteral("0:a?"),
        QStringLiteral("-fps_mode:v:0"), QStringLiteral("passthrough"),
        QStringLiteral("-enc_time_base:v:0"), settings.videoTimeBase,
        QStringLiteral("-f"), QStringLiteral("null"),
        QStringLiteral("-")
    });
}

// ============================================================================
// 來源／目標身分驗證與原子提交機制
// ============================================================================

QString VideoExporter::fileIdentity(const QString &path)
{
#ifdef Q_OS_WIN
    const QString nativePath = QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath());
    HANDLE handle = CreateFileW(
        reinterpret_cast<LPCWSTR>(nativePath.utf16()),
        FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS,
        nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        return {};
    }
    BY_HANDLE_FILE_INFORMATION info{};
    const bool ok = (GetFileInformationByHandle(handle, &info) != 0);
    CloseHandle(handle);
    if (!ok) {
        return {};
    }
    return QStringLiteral("%1:%2:%3")
        .arg(info.dwVolumeSerialNumber)
        .arg(info.nFileIndexHigh)
        .arg(info.nFileIndexLow);
#else
    const QByteArray encodedName = QFile::encodeName(path);
    struct stat info{};
    if (::stat(encodedName.constData(), &info) != 0) {
        return {};
    }
    return QStringLiteral("%1:%2").arg(qulonglong(info.st_dev)).arg(qulonglong(info.st_ino));
#endif
}

SourceFileSnapshot VideoExporter::sourceSnapshot(const QString &path)
{
    if (path.isEmpty()) {
        return {};
    }
    const QString canonical = QFileInfo(path).canonicalFilePath();
    if (canonical.isEmpty()) {
        return {};
    }

#ifdef Q_OS_WIN
    const QString nativePath = QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath());
    HANDLE handle = CreateFileW(
        reinterpret_cast<LPCWSTR>(nativePath.utf16()),
        FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS,
        nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        return {};
    }
    BY_HANDLE_FILE_INFORMATION info{};
    const bool ok = (GetFileInformationByHandle(handle, &info) != 0)
        && (GetFileType(handle) == FILE_TYPE_DISK);
    CloseHandle(handle);
    if (!ok || (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
        return {};
    }

    const QString identity = QStringLiteral("%1:%2:%3")
        .arg(info.dwVolumeSerialNumber)
        .arg(info.nFileIndexHigh)
        .arg(info.nFileIndexLow);
    const quint64 size = (quint64(info.nFileSizeHigh) << 32) | info.nFileSizeLow;
    const quint64 ticks =
        (quint64(info.ftLastWriteTime.dwHighDateTime) << 32) | info.ftLastWriteTime.dwLowDateTime;
    if (size > quint64(std::numeric_limits<qint64>::max())) {
        return {};
    }
    const qint64 milliseconds = qint64(ticks / 10000) - 11644473600000LL;
    const quint32 submillisecond = quint32(ticks % 10000) * 100;
#else
    const QByteArray encodedName = QFile::encodeName(path);
    struct stat info{};
    if (::stat(encodedName.constData(), &info) != 0 || !S_ISREG(info.st_mode)) {
        return {};
    }
    const QString identity =
        QStringLiteral("%1:%2").arg(qulonglong(info.st_dev)).arg(qulonglong(info.st_ino));
    const auto size = info.st_size;
#if defined(Q_OS_MACOS)
    const auto writeTime = info.st_mtimespec;
#else
    const auto writeTime = info.st_mtim;
#endif
    const qint64 milliseconds = qint64(writeTime.tv_sec) * 1000 + writeTime.tv_nsec / 1000000;
    const quint32 submillisecond = quint32(writeTime.tv_nsec % 1000000);
#endif

    if (fileIdentity(canonical) != identity || fileIdentity(path) != identity) {
        return {};
    }
    return {
        canonical,
        identity,
        qint64(size),
        QDateTime::fromMSecsSinceEpoch(milliseconds),
        submillisecond
    };
}

bool VideoExporter::sourceUnchanged() const
{
    return probedSource.isValid() && (sourceSnapshot(settings.source) == probedSource);
}

QString VideoExporter::successMessage() const
{
    return sourceMedia.hasVideoDuration
        ? QStringLiteral("影片輸出完成")
        : QStringLiteral("影片輸出完成（已通過完整解碼與影格數量驗證）");
}

bool VideoExporter::targetUnchanged() const
{
    const QFileInfo info(settings.target);
    return !parentIdentity.isEmpty()
        && fileIdentity(targetParent) == parentIdentity
        && info.dir().canonicalPath() == targetParent
        && info.exists() == targetExisted
        && (!targetExisted
            || (!targetIdentity.isEmpty()
                && fileIdentity(settings.target) == targetIdentity
                && info.size() == targetSize
                && info.lastModified() == targetModified))
        && targetError(settings).isEmpty();
}

void VideoExporter::commitOutput(CommitMode mode)
{
    if (!active || commitStarted || published) {
        return;
    }
    commitStarted = true;
    const quint64 serial = jobSerial;

    if (cancelled) {
        complete(false, QStringLiteral("已取消輸出"));
        return;
    }
    if (!targetUnchanged()) {
        complete(false, QStringLiteral("目標檔案在輸出期間改變，請重新確認"));
        return;
    }

    stage = Stage::Commit;
    emit statusChanged(QStringLiteral("正在安全寫入最終影片檔案…"));
    reportProgress(98);

    // 進度通知訊號可能觸發模態對話框處理巢狀事件（例如按下取消），返回後須重新確認工作與檔案狀態。
    if (!active || jobSerial != serial || published) {
        return;
    }
    if (cancelled) {
        complete(false, QStringLiteral("已取消輸出"));
        return;
    }
    if (!sourceUnchanged()) {
        complete(false, QStringLiteral("來源影片檔案已變更，請重新讀取影片資訊並確認音軌後再輸出"));
        return;
    }
    if (!targetUnchanged()) {
        complete(false, QStringLiteral("提交前目標已變更"));
        return;
    }

    // 1. 新目標檔案：以禁止覆寫模式在同一檔案系統直接搬移暫存輸出，避免重複複製且防止覆寫新出現的同名檔。
    if (!targetExisted) {
#ifdef Q_OS_WIN
        const bool publicationSucceeded =
            (MoveFileExW(reinterpret_cast<LPCWSTR>(tempOutput.utf16()),
                         reinterpret_cast<LPCWSTR>(settings.target.utf16()),
                         0) != 0);
#else
        const QByteArray fromPath = QFile::encodeName(tempOutput);
        const QByteArray toPath = QFile::encodeName(settings.target);
        const bool publicationSucceeded = (::link(fromPath.constData(), toPath.constData()) == 0);
        if (publicationSucceeded) {
            ::unlink(fromPath.constData());
        }
#endif
        if (!publicationSucceeded) {
            complete(false, QStringLiteral("無法安全寫入新檔案，目標可能已存在或此磁碟不支援安全替換"));
            return;
        }
        published = true;
        reportProgress(100);
        complete(true, successMessage());
        return;
    }

    if (!targetUnchanged()) {
        complete(false, QStringLiteral("輸出路徑衝突，未覆寫檔案"));
        return;
    }

    // 2. 既有目標檔案：本機固定 NTFS / ReFS（或 POSIX）優先使用原生同磁區原子替換。
#ifdef Q_OS_WIN
    const QStorageInfo storage(targetParent);
    const QByteArray fsType = storage.fileSystemType().toLower();
    const QString rootPath = QDir::toNativeSeparators(storage.rootPath());
    const bool supportsNativeReplace = storage.isValid()
        && storage.isReady()
        && GetDriveTypeW(reinterpret_cast<LPCWSTR>(rootPath.utf16())) == DRIVE_FIXED
        && (fsType == "ntfs" || fsType == "refs")
        && !QDir::toNativeSeparators(targetParent).startsWith(QLatin1String("\\\\"));

    if (mode == CommitMode::AtomicReplace || (mode == CommitMode::Automatic && supportsNativeReplace)) {
        if (!active || jobSerial != serial || cancelled || published || !targetUnchanged()) {
            complete(false, QStringLiteral("提交前工作或目標狀態已變更"));
            return;
        }
        const bool moved =
            (MoveFileExW(reinterpret_cast<LPCWSTR>(tempOutput.utf16()),
                         reinterpret_cast<LPCWSTR>(settings.target.utf16()),
                         MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0);
        if (!moved) {
            complete(false, QStringLiteral("替換既有檔案失敗（已保留原檔），請檢查寫入權限或確認該檔案未被其他程式開啟"));
            return;
        }
        published = true;
        reportProgress(100);
        complete(true, successMessage());
        return;
    }
#else
    if (mode != CommitMode::SaveFile) {
        if (!active || jobSerial != serial || cancelled || published || !targetUnchanged()) {
            complete(false, QStringLiteral("提交前工作或目標狀態已變更"));
            return;
        }
        const QByteArray fromPath = QFile::encodeName(tempOutput);
        const QByteArray toPath = QFile::encodeName(settings.target);
        if (std::rename(fromPath.constData(), toPath.constData()) != 0) {
            complete(false, QStringLiteral("替換既有檔案失敗，已保留原始檔案"));
            return;
        }
        published = true;
        reportProgress(100);
        complete(true, successMessage());
        return;
    }
#endif

    // 3. 其他檔案系統後備路徑：以 1 MiB 分批非同步寫入 QSaveFile（停用直接寫入退回），保持介面與取消回應。
    auto saveOutput = std::make_shared<QSaveFile>(settings.target);
    saveOutput->setDirectWriteFallback(false);
    if (!saveOutput->open(QIODevice::WriteOnly)) {
        complete(false, QStringLiteral("無法建立目標檔案：") + saveOutput->errorString());
        return;
    }

    auto tempSource = std::make_shared<QFile>(tempOutput);
    if (!tempSource->open(QIODevice::ReadOnly)) {
        complete(false, QStringLiteral("無法讀取暫存影片"));
        return;
    }

    auto *timer = new QTimer(this);
    copyTimer = timer;
    connect(timer, &QTimer::timeout, this, [this, saveOutput, tempSource, timer, serial]() {
        if (!active || jobSerial != serial || published) {
            tempSource->close();
            saveOutput->cancelWriting();
            timer->stop();
            timer->deleteLater();
            return;
        }
        if (cancelled) {
            tempSource->close();
            saveOutput->cancelWriting();
            timer->stop();
            timer->deleteLater();
            complete(false, QStringLiteral("已取消輸出"));
            return;
        }

        const QByteArray chunk = tempSource->read(1024LL * 1024);
        if (tempSource->error() != QFile::NoError || saveOutput->write(chunk) != chunk.size()) {
            tempSource->close();
            saveOutput->cancelWriting();
            timer->stop();
            timer->deleteLater();
            complete(false, QStringLiteral("提交失敗：磁碟空間或寫入權限不足"));
            return;
        }

        if (tempSource->atEnd()) {
            tempSource->close();
            timer->stop();
            timer->deleteLater();

            if (!sourceUnchanged() || !targetUnchanged()) {
                saveOutput->cancelWriting();
                complete(false, QStringLiteral("提交前來源或目標已變更，請重新確認"));
                return;
            }
            if (cancelled) {
                saveOutput->cancelWriting();
                complete(false, QStringLiteral("已取消輸出"));
                return;
            }
            if (!saveOutput->commit()) {
                complete(false, QStringLiteral("目標檔案提交失敗：") + saveOutput->errorString());
                return;
            }
            published = true;
            reportProgress(100);
            complete(true, successMessage());
        }
    });
    timer->start(0);
}

// ============================================================================
// 工作啟動、背景字幕圖層準備、取消與探測入口
// ============================================================================

void VideoExporter::launch(const QStringList &args)
{
    if (!active || published) {
        return;
    }
    if (cancelled) {
        complete(false, QStringLiteral("已取消輸出"));
        return;
    }
    if ((stage == Stage::SourceProbe || stage == Stage::Encoding) && !sourceUnchanged()) {
        complete(false, QStringLiteral("來源影片檔案已變更，請重新讀取影片資訊並確認音軌後再輸出"));
        return;
    }

    processFrames = -1;
    capabilities.clear();
    diagnostics.clear();
    pending.clear();
    lastProcessTime = -1;
    process.setWorkingDirectory(temp->path());

    const quint64 serial = jobSerial;
    const Stage launchingStage = stage;
    const QString program = (stage == Stage::SourceProbe || stage == Stage::OutputProbe)
        ? probeExecutable
        : settings.executable;

    process.start(program, args);
    if (!active || jobSerial != serial || stage != launchingStage) {
        return;
    }

    const int timeoutMs = (stage == Stage::Encoding || stage == Stage::Decode)
        ? inactivityTimeout(QFileInfo(stage == Stage::Decode ? tempOutput : settings.source).size(),
                            settings.duration)
        : 30000;
    watchdog->start(timeoutMs);
}

void VideoExporter::start(const ExportSettings &s,
                          const QVector<SubtitleItem> &cues,
                          const QVector<SubtitleTrack> &tracks)
{
    if (active || subtitleThread || copyTimer || process.state() != QProcess::NotRunning) {
        return;
    }

    ++jobSerial;
    inspectionOnly = false;
    commitStarted = false;
    published = false;
    active = true;
    cancelled = false;
    stage = Stage::Encoders;
    settings = s;
    pending.clear();
    lastProgress = 0;

    settings.source = QFileInfo(s.source).absoluteFilePath();
    settings.target = normalizedTarget(s.target);

    const QString pathError = targetError(settings);
    if (!pathError.isEmpty()) {
        complete(false, pathError);
        return;
    }

    const QFileInfo destination(settings.target);
    targetExisted = destination.exists();
    targetSize = destination.size();
    targetModified = destination.lastModified();
    targetParent = destination.dir().canonicalPath();
    parentIdentity = fileIdentity(targetParent);
    targetIdentity = targetExisted ? fileIdentity(settings.target) : QString();

    if (parentIdentity.isEmpty() || (targetExisted && targetIdentity.isEmpty())) {
        complete(false, QStringLiteral("無法確認輸出目錄或目標檔案身分"));
        return;
    }

    settings.executable = resolveExecutable(s.executable);
    if (settings.executable.isEmpty()) {
        complete(false,
                 QStringLiteral("找不到 FFmpeg。請安裝完整版 FFmpeg（含 H.264 與 AAC 支援），加入系統 PATH 或於「設定 FFmpeg」指定執行檔位置。"));
        return;
    }

    // 統一以正規化後的 settings.source 與 settings.target 檢查，避免未附 .mp4 副檔名時與同名資料夾誤判衝突。
    const bool validCrf = (std::find(std::begin(exportQualityCrfs),
                                     std::end(exportQualityCrfs),
                                     settings.crf) != std::end(exportQualityCrfs));
    if (!QFileInfo(settings.source).isFile()
        || sameFile(settings.source, settings.target)
        || settings.target.isEmpty()
        || (QFileInfo::exists(settings.target) && !settings.overwrite)
        || !validCrf
        || settings.style.size < 12
        || settings.style.size > 96) {
        complete(false, QStringLiteral("來源、輸出路徑或設定無效，禁止覆寫來源影片"));
        return;
    }

    temp = std::make_unique<QTemporaryDir>(
        QFileInfo(settings.target).absolutePath() + QStringLiteral("/.subtitle-export-XXXXXX"));
    if (!temp->isValid()) {
        complete(false, QStringLiteral("輸出資料夾不存在或無寫入權限"));
        return;
    }

    cueSnapshot = cues;
    trackSnapshot = tracks;
    probeExecutable = resolveProbe(settings.executable);
    if (probeExecutable.isEmpty()) {
        complete(false, QStringLiteral("找不到媒體檢查工具 ffprobe，請確認已將 ffprobe 與 ffmpeg 放在同一資料夾或加入系統 PATH"));
        return;
    }

    probedSource = sourceSnapshot(settings.source);
    if (!probedSource.isValid() || probedSource != s.confirmedMedia.source) {
        complete(false, QStringLiteral("來源影片檔案已變更，請重新讀取影片資訊並確認音軌後再輸出"));
        return;
    }

    stage = Stage::SourceProbe;
    emit progress(0);
    emit statusChanged(QStringLiteral("讀取影片資訊…"));
    launch({
        QStringLiteral("-v"), QStringLiteral("error"),
        QStringLiteral("-show_streams"),
        QStringLiteral("-show_format"),
        QStringLiteral("-of"), QStringLiteral("json"),
        settings.source
    });
}

void VideoExporter::prepareSubtitles()
{
    stage = Stage::Subtitles;
    reportProgress(7);
    emit statusChanged(QStringLiteral("準備透明字幕影像…"));

    if (!active || published) {
        return;
    }
    if (cancelled) {
        complete(false, QStringLiteral("已取消輸出"));
        return;
    }

    auto result = std::make_shared<SubtitleOverlay::Result>();
    stopGeneration = std::make_shared<std::atomic_bool>(false);
    const auto stopFlag = stopGeneration;
    const ExportSettings snapshot = settings;
    const quint64 serial = jobSerial;
    const QString tempDirPath = temp->path();

    subtitleThread = QThread::create(
        [this, snapshot, cues = cueSnapshot, tracks = trackSnapshot, stopFlag, result, tempDirPath, serial]() {
        try {
            *result = SubtitleOverlay::prepare(
                tempDirPath,
                cues,
                tracks,
                snapshot.style,
                snapshot.resolution,
                snapshot.displayAspect,
                snapshot.videoEnd,
                stopFlag.get(),
                {},
                [this, serial, lastReported = 7](int percent) mutable {
                    const int milestone = 7 + percent * 7 / 100;
                    if (milestone == lastReported) {
                        return;
                    }
                    lastReported = milestone;
                    QMetaObject::invokeMethod(this, [this, serial, milestone]() {
                        if (active && !cancelled && jobSerial == serial && stage == Stage::Subtitles) {
                            reportProgress(milestone);
                        }
                    }, Qt::QueuedConnection);
                });
        } catch (...) {
            result->error = QStringLiteral("字幕影像準備失敗：記憶體不足或文字處理錯誤");
        }
    });

    connect(subtitleThread, &QThread::finished, this, [this, result, serial]() {
        if (jobSerial != serial || !active) {
            return;
        }
        subtitleThread->deleteLater();
        subtitleThread = nullptr;
        stopGeneration.reset();

        if (cancelled) {
            complete(false, QStringLiteral("已取消輸出"));
            return;
        }
        if (!result->error.isEmpty()) {
            complete(false, result->error);
            return;
        }
        if (!sourceUnchanged()) {
            complete(false, QStringLiteral("來源影片檔案已變更，請重新讀取影片資訊並確認音軌後再輸出"));
            return;
        }

        tempOutput = temp->filePath(QStringLiteral("video.mp4"));
        stage = Stage::Encoding;
        emit statusChanged(QStringLiteral("編碼影片…"));
        reportProgress(15);
        launch(arguments(settings, tempOutput, result->hasStream));
    });

    subtitleThread->start();
}

void VideoExporter::cancel()
{
    if (!active || published) {
        return;
    }
    cancelled = true;
    if (stopGeneration) {
        stopGeneration->store(true);
    }
    if (process.state() != QProcess::NotRunning) {
        process.kill();
    }
}

void VideoExporter::complete(bool ok, const QString &message)
{
    if (!active) {
        return;
    }
    watchdog->stop();

    if (copyTimer) {
        copyTimer->stop();
        copyTimer->disconnect(this);
        copyTimer->deleteLater();
        copyTimer = nullptr;
    }

    cueSnapshot.clear();
    trackSnapshot.clear();
    active = false;

    QString finalMessage = message;
    if (temp && !temp->remove()) {
        finalMessage += QStringLiteral("\n暫存檔清理失敗，請檢查：") + temp->path();
    }
    temp.reset();

    if (inspectionOnly) {
        emit inspectionFinished(inspectionRevision, ok ? sourceMedia : ExportMediaInfo{}, finalMessage);
    } else {
        emit finished(ok, finalMessage);
    }
}

void VideoExporter::inspect(const QString &source,
                            const QString &executable,
                            ExportVideoTrack track,
                            const SourceFileSnapshot &loaded,
                            quint64 revision)
{
    if (active || subtitleThread || copyTimer || process.state() != QProcess::NotRunning) {
        return;
    }

    ++jobSerial;
    active = true;
    cancelled = false;
    published = false;
    commitStarted = false;
    inspectionOnly = true;
    inspectionRevision = revision;

    settings = {};
    settings.source = QFileInfo(source).absoluteFilePath();
    settings.executable = resolveExecutable(executable);
    settings.previewTrack = track;
    probedSource = loaded;

    if (!sourceUnchanged()) {
        complete(false, QStringLiteral("來源影片已變更，請重新連結影片。"));
        return;
    }
    if (settings.executable.isEmpty()) {
        complete(false, QStringLiteral("找不到 FFmpeg，請設定執行檔後重新讀取。"));
        return;
    }

    probeExecutable = resolveProbe(settings.executable);
    if (probeExecutable.isEmpty()) {
        complete(false, QStringLiteral("找不到 FFmpeg 或 ffprobe，請於設定中指定完整套件路徑後重新讀取影片資訊"));
        return;
    }

    temp = std::make_unique<QTemporaryDir>();
    if (!temp->isValid()) {
        complete(false, QStringLiteral("無法建立探測暫存目錄"));
        return;
    }

    stage = Stage::SourceProbe;
    launch({
        QStringLiteral("-v"), QStringLiteral("error"),
        QStringLiteral("-show_streams"),
        QStringLiteral("-show_format"),
        QStringLiteral("-of"), QStringLiteral("json"),
        settings.source
    });
}

// ============================================================================
// 來源規格比對、無回應逾時估算與輸出影音相對時間驗證
// ============================================================================

bool ExportMediaInfo::matchesSourceVideo(const ExportMediaInfo &other) const
{
    return source.isValid()
        && source == other.source
        && videoStream == other.videoStream
        && resolution == other.resolution
        && rotation == other.rotation
        && displayMatrix == other.displayMatrix
        && displayAspect == other.displayAspect
        && videoTimeBase == other.videoTimeBase
        && hasOrigin == other.hasOrigin
        && originUs == other.originUs
        && hasVideoStart == other.hasVideoStart
        && videoStart == other.videoStart
        && hasVideoDuration == other.hasVideoDuration
        && duration == other.duration
        && audioStreams == other.audioStreams;
}

int VideoExporter::inactivityTimeout(qint64 bytes, qint64 duration)
{
    // 大容量或超長片在兩個時間戳回報之間可能耗時較久，於 120～900 秒範圍內動態放寬看門狗上限。
    const qint64 seconds = 120
        + qMax(qint64(0), bytes) / (256LL * 1024 * 1024)
        + (qMax(qint64(0), duration) / 3600000) * 30;
    return int(qBound(qint64(120), seconds, qint64(900)) * 1000);
}

QString VideoExporter::timingError(const ExportMediaInfo &source,
                                   const ExportMediaInfo &output,
                                   int audioStream)
{
    // 250 ms 為 AAC 編碼器延遲（priming）與封包邊界的工程容差檢查。
    constexpr qint64 toleranceMs = 250;

    if (source.hasOrigin
        && source.hasVideoStart
        && (!output.hasVideoStart
            || qAbs(output.videoStart - (source.videoStart - source.origin)) > toleranceMs)) {
        return QStringLiteral("輸出影像起始時間與來源時間基準不符");
    }
    if (audioStream < 0) {
        return {};
    }

    const ExportAudioInfo *originalAudio = nullptr;
    for (const ExportAudioInfo &audio : source.audioDetails) {
        if (audio.index == audioStream) {
            originalAudio = &audio;
        }
    }
    if (!originalAudio || output.audioDetails.size() != 1) {
        return QStringLiteral("輸出音訊串流數目或來源選擇不符");
    }

    const ExportAudioInfo &encodedAudio = output.audioDetails.first();
    if (source.hasOrigin
        && originalAudio->hasStart
        && (!encodedAudio.hasStart
            || qAbs(encodedAudio.start - (originalAudio->start - source.origin)) > toleranceMs)) {
        return QStringLiteral("輸出音訊延遲與來源不符");
    }

    const qint64 durationTolerance = qMax(toleranceMs, originalAudio->duration / 10000);
    if (originalAudio->hasDuration
        && (!encodedAudio.hasDuration
            || qAbs(encodedAudio.duration - originalAudio->duration) > durationTolerance)) {
        return QStringLiteral("輸出音訊持續時間與來源不符");
    }

    if (source.hasVideoStart
        && originalAudio->hasStart
        && output.hasVideoStart
        && encodedAudio.hasStart
        && qAbs((encodedAudio.start - output.videoStart)
                - (originalAudio->start - source.videoStart)) > toleranceMs) {
        return QStringLiteral("輸出音畫相對時間與來源不符");
    }
    return {};
}

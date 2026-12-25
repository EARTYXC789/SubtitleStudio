#pragma once

#include "subtitlemodel.h"
#include "subtitlerenderer.h"

#include <QByteArray>
#include <QDateTime>
#include <QMetaType>
#include <QObject>
#include <QProcess>
#include <QSize>
#include <QStringList>
#include <QTemporaryDir>
#include <atomic>
#include <memory>

class QThread;
class QTimer;

// ============================================================================
// 媒體串流探測、來源檔案身分快照與 MP4 輸出設定結構
// ============================================================================

struct ExportAudioInfo {
    int index = -1;
    QString language;
    QString title;
    qint64 start = 0;
    qint64 duration = 0;
    bool hasStart = false;
    bool hasDuration = false;
};

struct ExportVideoTrack {
    int ordinal = -1;
    int count = 0;
    QSize codedSize;

    bool operator==(const ExportVideoTrack &other) const
    {
        return ordinal == other.ordinal
            && count == other.count
            && codedSize == other.codedSize;
    }
};

// 本機檔案身分快照（含原生磁碟區序號＋File ID / Inode、大小與奈秒級修改時間），防止輸出中途來源被抽換。
struct SourceFileSnapshot {
    QString path;
    QString identity;
    qint64 size = -1;
    QDateTime modified;
    quint32 modifiedSubmillisecond = 0;

    bool isValid() const
    {
        return !path.isEmpty() && !identity.isEmpty() && size >= 0 && modified.isValid();
    }

    bool operator==(const SourceFileSnapshot &other) const
    {
        return path == other.path
            && identity == other.identity
            && size == other.size
            && modified == other.modified
            && modifiedSubmillisecond == other.modifiedSubmillisecond;
    }
    bool operator!=(const SourceFileSnapshot &other) const { return !(*this == other); }
};

struct ExportMediaInfo {
    QSize resolution;
    qint64 duration = 0;
    qint64 containerDuration = 0;
    int videoStream = -1;
    QVector<int> audioStreams;
    QVector<ExportAudioInfo> audioDetails;
    qint64 origin = 0;
    qint64 videoStart = 0;
    qint64 originUs = 0;
    bool hasOrigin = false;
    bool hasVideoStart = false;
    bool hasVideoDuration = false;
    double displayAspect = 0.0;
    int rotation = 0;
    QString displayMatrix;
    QString videoTimeBase = QStringLiteral("1:1000000");
    SourceFileSnapshot source;

    bool matchesSourceVideo(const ExportMediaInfo &other) const;
};
Q_DECLARE_METATYPE(ExportMediaInfo)

inline constexpr int exportQualityCrfs[] = {18, 23, 28};

struct ExportSettings {
    QString source;
    QString target;
    QString executable;
    QStringList protectedPaths;
    QSize resolution;
    qint64 duration = 0;
    qint64 videoEnd = 0;
    ExportMediaInfo confirmedMedia;
    ExportVideoTrack previewTrack;
    // -1：自動選取第一條有效音訊；-2：靜音；>= 0：指定 ffprobe 絕對音訊串流索引。
    int selectedAudioStream = -1;
    int videoStream = 0;
    int audioStream = -1;
    double displayAspect = 0.0;
    QString videoTimeBase = QStringLiteral("1:1000000");
    int crf = exportQualityCrfs[1];
    SubtitleStyle style;
    bool overwrite = false;
};

// ============================================================================
// VideoExporter：非同步 ffprobe 探測、FFmpeg 合成編碼、完整解碼驗證與原子提交器
// ============================================================================

class VideoExporter : public QObject {
    Q_OBJECT

public:
    explicit VideoExporter(QObject *parent = nullptr);
    ~VideoExporter() override;

    bool busy() const { return active; }

    void start(const ExportSettings &settings,
               const QVector<SubtitleItem> &cues,
               const QVector<SubtitleTrack> &tracks);
    void cancel();
    void inspect(const QString &source,
                 const QString &executable,
                 ExportVideoTrack track,
                 const SourceFileSnapshot &loaded,
                 quint64 revision);

    static QString resolveProbe(const QString &executable);
    static QString resolveExecutable(const QString &path);
    static bool parseProbe(const QByteArray &bytes,
                           ExportMediaInfo &output,
                           QString &error,
                           ExportVideoTrack track = {});
    static QString timingError(const ExportMediaInfo &source,
                               const ExportMediaInfo &output,
                               int audioStream);
    static int inactivityTimeout(qint64 bytes, qint64 duration);
    static QString normalizedTarget(const QString &path);
    static QString targetError(const ExportSettings &settings);
    static bool sameFile(const QString &a, const QString &b);
    static SourceFileSnapshot sourceSnapshot(const QString &path);
    static QStringList arguments(const ExportSettings &settings,
                                 const QString &output,
                                 bool hasOverlay);
    static int progressValue(const QByteArray &line, qint64 duration);

signals:
    void inspectionFinished(quint64 revision, const ExportMediaInfo &info, const QString &error);
    void progress(int percent);
    void statusChanged(const QString &status);
    void finished(bool success, const QString &message);

private:
    friend struct ExportChecks;

    enum class Stage {
        SourceProbe,
        Encoders,
        Filters,
        Subtitles,
        Encoding,
        OutputProbe,
        Decode,
        Commit
    };

    enum class CommitMode {
        Automatic,
        AtomicReplace,
        SaveFile
    };

    static QString fileIdentity(const QString &path);

    void reportProgress(int value);
    bool targetUnchanged() const;
    bool sourceUnchanged() const;
    QString successMessage() const;

    void prepareSubtitles();
    void processFinished(int code, QProcess::ExitStatus exitStatus);
    void finishSourceProbe();
    void finishOutputProbe();
    void commitOutput(CommitMode mode = CommitMode::Automatic);
    void consumeOutput();
    void launch(const QStringList &args);
    void complete(bool ok, const QString &message);

    QThread *subtitleThread = nullptr;
    std::shared_ptr<std::atomic_bool> stopGeneration;
    QProcess process;
    QTimer *watchdog = nullptr;

    bool active = false;
    bool cancelled = false;
    bool commitStarted = false;
    bool published = false;
    quint64 jobSerial = 0;

    Stage stage = Stage::Encoders;
    int lastProgress = 0;
    qint64 lastProcessTime = -1;
    qint64 processFrames = -1;
    qint64 encodedFrames = -1;

    ExportSettings settings;
    ExportMediaInfo sourceMedia;
    SourceFileSnapshot probedSource;
    bool inspectionOnly = false;
    quint64 inspectionRevision = 0;

    QVector<SubtitleItem> cueSnapshot;
    QVector<SubtitleTrack> trackSnapshot;
    QString probeExecutable;
    QTimer *copyTimer = nullptr;

    bool targetExisted = false;
    qint64 targetSize = -1;
    QDateTime targetModified;
    QString targetParent;
    QString targetIdentity;
    QString parentIdentity;

    QString tempOutput;
    QByteArray diagnostics;
    QByteArray pending;
    QByteArray capabilities;
    std::unique_ptr<QTemporaryDir> temp;
};

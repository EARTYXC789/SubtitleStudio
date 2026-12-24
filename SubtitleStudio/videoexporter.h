#pragma once
#include <QByteArray>
#include <QObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QSize>
#include <QStringList>
#include <memory>
#include <atomic>
#include <QDateTime>
#include <QMetaType>
#include "subtitlemodel.h"
#include "subtitlerenderer.h"
class QTimer;
class QThread;
struct ExportAudioInfo {
    int index = -1;
    QString language, title;
    qint64 start = 0, duration = 0;
    bool hasStart = false, hasDuration = false;
};
struct ExportVideoTrack {
    int ordinal = -1;
    int count = 0;
    QSize codedSize;
    bool operator==(const ExportVideoTrack &other) const {
        return ordinal == other.ordinal && count == other.count && codedSize == other.codedSize;
    }
};
struct SourceFileSnapshot {
    QString path, identity;
    qint64 size = -1;
    QDateTime modified;
    quint32 modifiedSubmillisecond = 0;
    bool isValid() const { return !path.isEmpty() && !identity.isEmpty() && size >= 0 && modified.isValid(); }
    bool operator==(const SourceFileSnapshot &other) const {
        return path == other.path && identity == other.identity && size == other.size
            && modified == other.modified && modifiedSubmillisecond == other.modifiedSubmillisecond;
    }
    bool operator!=(const SourceFileSnapshot &other) const { return !(*this == other); }
};
struct ExportMediaInfo {
    QSize resolution;
    qint64 duration = 0, containerDuration = 0;
    int videoStream = -1;
    QVector<int> audioStreams;
    QVector<ExportAudioInfo> audioDetails;
    qint64 origin = 0, videoStart = 0;
    qint64 originUs = 0;
    bool hasOrigin = false, hasVideoStart = false, hasVideoDuration = false;
    double displayAspect = 0;
    int rotation = 0;
    QString displayMatrix;
    QString videoTimeBase = QStringLiteral("1:1000000");
    SourceFileSnapshot source;
    bool matchesSourceVideo(const ExportMediaInfo &other) const;
};
Q_DECLARE_METATYPE(ExportMediaInfo)
inline constexpr int exportQualityCrfs[] = {18,23,28};
struct ExportSettings {
    QString source, target, executable;
    QStringList protectedPaths;
    QSize resolution;
    qint64 duration = 0, videoEnd = 0;
    ExportMediaInfo confirmedMedia;
    ExportVideoTrack previewTrack;
    // -1 auto; -2 mute; nonnegative values are absolute ffprobe stream indices.
    int selectedAudioStream = -1;
    int videoStream = 0, audioStream = -1;
    double displayAspect = 0;
    QString videoTimeBase = QStringLiteral("1:1000000");
    int crf = exportQualityCrfs[1];
    SubtitleStyle style;
    bool overwrite = false;
};
class VideoExporter : public QObject {
    Q_OBJECT
public:
    explicit VideoExporter(QObject *parent = nullptr);
    ~VideoExporter() override;
    bool busy() const { return active; }
    void start(const ExportSettings &, const QVector<SubtitleItem> &, const QVector<SubtitleTrack> &);
    void cancel();
    void inspect(const QString &source, const QString &executable, ExportVideoTrack track,
                 const SourceFileSnapshot &loaded, quint64 revision);
    static QString resolveProbe(const QString &executable);
    static QString resolveExecutable(const QString &);
    static bool parseProbe(const QByteArray &, ExportMediaInfo &, QString &error, ExportVideoTrack track = {});
    static QString timingError(const ExportMediaInfo &source, const ExportMediaInfo &output, int audioStream);
    static int inactivityTimeout(qint64 bytes, qint64 duration);
    static QString normalizedTarget(const QString &);
    static QString targetError(const ExportSettings &);
    static bool sameFile(const QString &, const QString &);
    static SourceFileSnapshot sourceSnapshot(const QString &path);
    static QStringList arguments(const ExportSettings &, const QString &output, bool hasOverlay);
    static int progressValue(const QByteArray &, qint64);
signals:
    void inspectionFinished(quint64 revision, const ExportMediaInfo &, const QString &error);
    void progress(int);
    void statusChanged(const QString &);
    void finished(bool success, const QString &message);
private:
    friend struct ExportChecks;
    QThread *subtitleThread = nullptr;
    std::shared_ptr<std::atomic_bool> stopGeneration;
    QProcess process;
    QTimer *watchdog = nullptr;
    bool active = false, cancelled = false;
    bool commitStarted = false, published = false;
    quint64 jobSerial = 0;
    enum class Stage { SourceProbe, Encoders, Filters, Subtitles, Encoding, OutputProbe, Decode, Commit };
    Stage stage = Stage::Encoders;
    int lastProgress = 0;
    qint64 lastProcessTime = -1;
    qint64 processFrames = -1, encodedFrames = -1;
    void reportProgress(int);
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
    QString targetParent, targetIdentity, parentIdentity;
    static QString fileIdentity(const QString &);
    bool targetUnchanged() const;
    void prepareSubtitles();
    void processFinished(int, QProcess::ExitStatus);
    void finishSourceProbe();
    void finishOutputProbe();
    enum class CommitMode { Automatic, AtomicReplace, SaveFile };
    void commitOutput(CommitMode mode = CommitMode::Automatic);
    bool sourceUnchanged() const;
    QString successMessage() const;
    void consumeOutput();
    QString tempOutput;
    QByteArray diagnostics, pending, capabilities;
    std::unique_ptr<QTemporaryDir> temp;
    void launch(const QStringList &);
    void complete(bool, const QString &);
};

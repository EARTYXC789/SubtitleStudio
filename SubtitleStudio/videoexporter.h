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
#include "subtitlemodel.h"
class QTimer;
class QThread;
struct ExportAudioInfo {
    int index = -1;
    QString language, title;
    qint64 start = 0, duration = 0;
    bool hasStart = false, hasDuration = false;
};
struct ExportMediaInfo {
    QSize resolution;
    qint64 duration = 0;
    int videoStream = -1;
    QVector<int> audioStreams;
    QVector<ExportAudioInfo> audioDetails;
    qint64 origin = 0, videoStart = 0;
    bool hasVideoStart = false, hasVideoDuration = false;
    double displayAspect = 0;
};
inline constexpr int exportQualityCrfs[] = {18,23,28};
struct ExportSettings {
    QString source, target, executable;
    QStringList protectedPaths;
    QSize resolution;
    qint64 duration = 0;
    // -1 auto; -2 mute; nonnegative values are absolute ffprobe stream indices.
    int selectedAudioStream = -1;
    qint64 timelineOrigin = 0;
    int videoStream = 0, audioStream = -1;
    double displayAspect = 0;
    int crf = exportQualityCrfs[1], fontSize = 36; // font size at 1080p
    bool audio = true, overwrite = false;
};
class VideoExporter : public QObject {
    Q_OBJECT
public:
    explicit VideoExporter(QObject *parent = nullptr);
    ~VideoExporter() override;
    bool busy() const { return active; }
    void start(const ExportSettings &, const QVector<SubtitleItem> &, const QVector<SubtitleTrack> &);
    void cancel();
    void inspect(const QString &source, const QString &executable);
    static QString resolveProbe(const QString &executable);
    static QString resolveExecutable(const QString &);
    static bool parseProbe(const QByteArray &, ExportMediaInfo &, QString &error);
    static QString timingError(const ExportMediaInfo &source, const ExportMediaInfo &output, int audioStream);
    static int inactivityTimeout(qint64 bytes, qint64 duration);
    static QString normalizedTarget(const QString &);
    static QString targetError(const ExportSettings &);
    static bool sameFile(const QString &, const QString &);
    static QString ass(const QVector<SubtitleItem> &, const QVector<SubtitleTrack> &, const ExportSettings &, QString &error, const std::atomic_bool *cancel = nullptr);
    static QStringList arguments(const ExportSettings &, const QString &output);
    static int progressValue(const QByteArray &, qint64);
signals:
    void mediaReady(const ExportMediaInfo &);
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
    void reportProgress(int);
    ExportSettings settings;
    ExportMediaInfo sourceMedia;
    bool inspectionOnly = false;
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
    void commitOutput();
    void consumeOutput();
    QString tempOutput;
    QByteArray diagnostics, pending, capabilities;
    std::unique_ptr<QTemporaryDir> temp;
    void launch(const QStringList &);
    void complete(bool, const QString &);
};

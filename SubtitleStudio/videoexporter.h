#pragma once
#include <QObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QSize>
#include <memory>
#include "subtitleitem.hpp"
#include "subtitletrack.hpp"
class QTimer;
struct ExportSettings {
    QString source, target, executable;
    QSize resolution;
    qint64 duration = 0;
    int crf = 23, fontSize = 36; // font size at 1080p
    bool audio = true, overwrite = false;
};
class VideoExporter : public QObject {
    Q_OBJECT
public:
    explicit VideoExporter(QObject *parent = nullptr);
    bool busy() const { return active; }
    void start(const ExportSettings &, const QVector<SubtitleItem> &, const QVector<SubtitleTrack> &);
    void cancel();
    static QString resolveExecutable(const QString &);
    static bool sameFile(const QString &, const QString &);
    static QString ass(const QVector<SubtitleItem> &, const QVector<SubtitleTrack> &, const ExportSettings &, QString &error);
    static QStringList arguments(const ExportSettings &, const QString &output);
    static int progressValue(const QByteArray &, qint64);
signals:
    void progress(int);
    void finished(bool success, const QString &message);
private:
    friend struct ExportChecks;
    QProcess process;
    QTimer *watchdog = nullptr;
    bool active = false, cancelled = false;
    int stage = 0;
    ExportSettings settings;
    QString tempOutput;
    QByteArray diagnostics, pending, capabilities;
    std::unique_ptr<QTemporaryDir> temp;
    void launch(const QStringList &);
    void complete(bool, const QString &);
};

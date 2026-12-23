#pragma once
#include <QString>
#include <QVector>
#include "subtitlemodel.h"
#include "subtitlestyle.h"
#include "version.h"
#include <QByteArray>

class QJsonObject;
struct StudioProject {
    QString appVersion = QString::fromLatin1(StudioVersion::display);
    QString name = QStringLiteral("Untitled"), videoPath;
    QVector<SubtitleTrack> tracks{{1, QStringLiteral("S1")}};
    QVector<SubtitleItem> cues;
    SubtitleStyle subtitleStyle;
    qint64 position = 0;
    int zoom = 50;
    bool snapping = true, autoFollow = true;
    quint64 selectedTrack = 1, nextCueId = 1, nextTrackId = 2;
    int sourceSchema = 2; // Read metadata; encode always writes schema 2.
};

// Transactional codec: decode and validate a temporary document before assigning output.
class ProjectFile {
public:
    static void encodeCueAppearance(QJsonObject &object, const SubtitleItem &cue);
    static bool decodeCueAppearance(const QJsonObject &object, SubtitleItem &cue);
    static bool decode(const QByteArray &bytes, const QString &path, StudioProject &output, QString &error);
    static QByteArray encode(const StudioProject &p, const QString &path);
    static bool load(const QString &path, StudioProject &p, QString &error);
    static bool save(const QString &path,const StudioProject &p,QString &error);
};

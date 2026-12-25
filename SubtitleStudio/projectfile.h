#pragma once

#include "subtitlemodel.h"

#include <QByteArray>
#include <QString>
#include <QVector>

class QJsonObject;

// ============================================================================
// SSP 專案值物件與交易式檔案讀寫介面（ProjectFile / SrtFileHandler）
// ============================================================================

// 儲存與載入邊界使用的專案快照結構；主視窗平時直接操作自身的字幕與軌道陣列。
struct StudioProject {
    QString appVersion = QString::fromLatin1(StudioVersion::display);
    QString name = QStringLiteral("Untitled");
    QString videoPath;
    QVector<SubtitleTrack> tracks{{1, QStringLiteral("S1")}};
    QVector<SubtitleItem> cues;
    SubtitleStyle subtitleStyle;
    qint64 position = 0;
    int zoom = 50;
    bool snapping = true;
    bool autoFollow = true;
    quint64 selectedTrack = 1;
    quint64 nextCueId = 1;
    quint64 nextTrackId = 2;
    int sourceSchema = 2; // 僅記錄載入來源的 Schema 版本（1 或 2），正式儲存統一寫入 Schema 2。
};

// SSP JSON（Schema 1 讀取遷移 / Schema 2 完整讀寫）交易式驗證與 QSaveFile 原子儲存。
class ProjectFile {
public:
    static void encodeCueAppearance(QJsonObject &object, const SubtitleItem &cue);
    static bool decodeCueAppearance(const QJsonObject &object, SubtitleItem &cue);
    static bool decode(const QByteArray &bytes, const QString &path, StudioProject &output, QString &error);
    static QByteArray encode(const StudioProject &project, const QString &path);
    static bool load(const QString &path, StudioProject &project, QString &error);
    static bool save(const QString &path, const StudioProject &project, QString &error);
};

// UTF-8 SRT 字幕檔解析（相容 BOM / LF / CRLF）與 QSaveFile 原子匯出。
class SrtFileHandler {
public:
    static bool load(const QString &path, QVector<SubtitleItem> &items, QString &error);
    static bool save(const QString &path, const QVector<SubtitleItem> &items, QString &error);
};

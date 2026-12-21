#pragma once
#include <QString>
#include <QVector>
#include <QtGlobal>

// Vector order is visual order, top first. IDs survive reorder and are never reused.
struct SubtitleTrack {
    quint64 id = 1;
    QString name = QStringLiteral("S1");
};
inline int subtitleTrackIndex(const QVector<SubtitleTrack> &tracks, quint64 id) {
    for (int i=0; i<tracks.size(); ++i) if (tracks[i].id == id) return i;
    return -1;
}

inline bool subtitleTrackNameValid(const QVector<SubtitleTrack> &tracks,
                                  const QString &name, quint64 except = 0, bool preserveLegacyNames = false) {
    if (name.trimmed().isEmpty()) return false;
    if(preserveLegacyNames)return true; // schema 1 accepted duplicates; never remap by name.
    for (const auto &track : tracks)
        if (track.id != except && track.name.trimmed() == name.trimmed()) return false;
    return true;
}

inline QString subtitleTrackLabel(const SubtitleTrack &track) {
    return QString("%1 [#%2]").arg(track.name).arg(track.id);
}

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

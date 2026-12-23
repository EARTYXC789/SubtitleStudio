#pragma once

#include "subtitlemodel.h"
#include "subtitlerenderer.h"

#include <QSize>
#include <QString>
#include <QVector>
#include <atomic>
#include <functional>

namespace SubtitleOverlay {
inline constexpr auto manifestName = "captions.ffconcat";

struct Limits {
    int cues = 20000;
    int images = 12000;
    qint64 bytes = 8LL * 1024 * 1024 * 1024;
    qint64 workingBytes = 256LL * 1024 * 1024;
};

struct Result {
    bool hasStream = false;
    QString error;
};

// Writes into the export job's owned temporary directory. Each PNG is stored
// once per distinct active set, and each manifest timestamp is media-relative.
Result prepare(const QString &directory, const QVector<SubtitleItem> &cues,
               const QVector<SubtitleTrack> &tracks, const SubtitleStyle &style,
               const QSize &storage, double displayAspect, qint64 videoEnd,
               const std::atomic_bool *cancel = nullptr, Limits limits = {},
               const std::function<void(int)> &progress = {});
}

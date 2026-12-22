#include "subtitleoverlay.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImageWriter>
#include <algorithm>
#include <set>

namespace {
struct Event {
    qint64 time;
    int rank;
    bool start;
};

struct Cue {
    int row;
    int track;
    qint64 start;
    qint64 end;
};

QString timestamp(qint64 milliseconds)
{
    return QStringLiteral("%1.%2").arg(milliseconds / 1000)
        .arg(milliseconds % 1000, 3, 10, QLatin1Char('0'));
}
}

SubtitleOverlay::Result SubtitleOverlay::prepare(
    const QString &directory, const QVector<SubtitleItem> &cues, const QVector<SubtitleTrack> &tracks,
    const SubtitleStyle &style, const QSize &storage, double displayAspect, qint64 videoEnd,
    const std::atomic_bool *cancel, Limits limits, const std::function<void(int)> &progress)
{
    const auto stopped = [cancel] { return cancel && cancel->load(); };
    const auto cancelled = Result{false, QStringLiteral("已取消字幕準備")};
    const auto diskError = Result{false, QStringLiteral("寫入字幕暫存檔失敗，請檢查空間及權限")};
    const auto limitError = Result{false, QStringLiteral("字幕暫存資源超出上限，請減少字幕事件或分批輸出")};
    if (stopped()) return cancelled;
    if (cues.size() > limits.cues) return limitError;

    QVector<Cue> ordered;
    ordered.reserve(cues.size());
    for (int row = 0; row < cues.size(); ++row) {
        if (stopped()) return cancelled;
        const auto &cue = cues[row];
        const qint64 start = qMax(qint64(0), cue.startMs);
        const qint64 end = videoEnd > 0 ? qMin(videoEnd, cue.endMs) : cue.endMs;
        if (start >= end || cue.text.isEmpty()) continue;
        if (end > 9000000000000LL) return {false, QStringLiteral("字幕時間超出輸出範圍")};
        const int track = subtitleTrackIndex(tracks, cue.trackId);
        if (track < 0) return {false, QStringLiteral("字幕軌道不存在")};
        ordered.append({row, track, start, end});
    }
    if (ordered.isEmpty()) return {};
    if (storage.isEmpty() || qint64(storage.height()) * style.size < 2160)
        return {false, QStringLiteral("影片像素高度不足以清楚輸出目前字級的字幕")};
    std::sort(ordered.begin(), ordered.end(), [&cues](const Cue &a, const Cue &b) {
        return subtitlePriorityBefore(a.track, cues[a.row].startMs, a.row,
                                      b.track, cues[b.row].startMs, b.row);
    });

    QVector<Event> events;
    events.reserve(2 * ordered.size());
    for (int rank = 0; rank < ordered.size(); ++rank) {
        events.append({ordered[rank].start, rank, true});
        events.append({ordered[rank].end, rank, false});
    }
    std::sort(events.begin(), events.end(), [](const Event &a, const Event &b) {
        if (a.time != b.time) return a.time < b.time;
        return a.start < b.start;
    });

    QDir dir(directory);
    QFile manifest(dir.filePath(QLatin1String(manifestName)));
    const QByteArray header = "ffconcat version 1.0\n";
    if (!manifest.open(QIODevice::WriteOnly) || manifest.write(header) != header.size())
        return diskError;

    QHash<QVector<int>, QString> images;
    std::set<int> active;
    qint64 diskBytes = 0;
    int cursor = 0;
    qint64 time = 0;
    int lastProgress = 0;
    while (true) {
        if (stopped()) return cancelled;
        while (cursor < events.size() && events[cursor].time == time) {
            const auto &event = events[cursor++];
            if (event.start) active.insert(event.rank);
            else active.erase(event.rank);
        }
        const QVector<int> key(active.cbegin(), active.cend());
        auto name = images.value(key);
        if (name.isEmpty()) {
            if (images.size() >= limits.images) return limitError;
            QVector<RenderCaption> captions;
            captions.reserve(key.size());
            for (int rank : key) {
                const auto &cue = cues[ordered[rank].row];
                captions.append({cue.text, {}, cue.id});
            }
            const auto layout = SubtitleRenderer::layout(displayAspect, style, captions);
            if (layout.overflow)
                return {false, QStringLiteral("字幕在 %1 秒超出安全範圍，請縮小字級或調整字幕").arg(timestamp(time))};
            if (stopped()) return cancelled;
            auto frame = SubtitleRenderer::rasterize(layout, storage);
            if (frame.isNull()) return {false, QStringLiteral("字幕解析度超過影像記憶體上限")};
            // QPainter paints premultiplied samples, PNG stores straight RGBA.
            frame = frame.convertToFormat(QImage::Format_RGBA8888);
            name = QStringLiteral("caption-%1.png").arg(images.size());
            const auto path = dir.filePath(name);
            {
                QImageWriter writer(path, "png");
                if (frame.isNull() || !writer.write(frame)) return diskError;
            }
            if (stopped()) return cancelled;
            diskBytes += QFileInfo(path).size();
            if (diskBytes > limits.bytes) return limitError;
            images.insert(key, name);
        }

        // One packet per interval at 1/1000 time base. The last packet clears
        // the secondary stream, so repeat-last stays transparent after all cues.
        QByteArray entry = "file " + name.toLatin1() + "\noption framerate 1000\n";
        if (cursor < events.size())
            entry += "duration " + timestamp(events[cursor].time - time).toLatin1() + '\n';
        if (manifest.write(entry) != entry.size()) return diskError;
        const int percent = int(100LL * cursor / events.size());
        if (progress && percent > lastProgress) {
            lastProgress = percent;
            progress(percent);
        }
        if (cursor == events.size()) break;
        time = events[cursor].time;
    }
    if (!manifest.flush()) return diskError;
    return {true, {}};
}

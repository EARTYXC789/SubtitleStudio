#include "subtitleoverlay.h"

#include <QDir>
#include <QFile>
#include <QHash>
#include <QImageWriter>
#include <QStorageInfo>
#include <QStringList>
#include <algorithm>
#include <climits>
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

class BoundedPngFile : public QFile {
public:
    BoundedPngFile(const QString &path, qint64 budget) : QFile(path), remaining(budget) {}
    bool hitLimit = false;
    qint64 bytesLeft() const { return remaining; }
protected:
    qint64 writeData(const char *data, qint64 length) override
    {
        if (length > remaining) {
            hitLimit = true;
            return -1;
        }
        const auto written = QFile::writeData(data, length);
        if (written > 0) remaining -= written;
        return written;
    }
private:
    qint64 remaining;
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
    if (cues.size() > limits.cues || cues.size() > INT_MAX / 2) return limitError;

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
    // Conversion can hold both premultiplied and straight 32-bit rasters.
    const qint64 pixels = qint64(storage.width()) * storage.height();
    if (pixels > limits.workingBytes / 8)
        return {false, QStringLiteral("字幕暫存影像的像素記憶體需求超出上限")};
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
    if (!manifest.open(QIODevice::WriteOnly | QIODevice::NewOnly) || manifest.write(header) != header.size())
        return diskError;

    QStorageInfo volume(dir.absolutePath());
    // Style, display geometry and target raster are immutable for a job.
    // Only the ordered rendered text can change. IDs and editor guides are
    // absent from the export layer.
    QHash<QStringList, QString> images;
    std::set<int> active;
    qint64 diskBytes = 0;
    int cursor = 0;
    qint64 time = 0;
    int lastProgress = 0;
    QString previousImage;
    qint64 imageStart = 0;
    const auto writeEntry = [&manifest](const QString &name, qint64 duration) {
        QByteArray entry = "file " + name.toLatin1() + "\noption framerate 1000\n";
        if (duration > 0) entry += "duration " + timestamp(duration).toLatin1() + '\n';
        return manifest.write(entry) == entry.size();
    };
    while (true) {
        if (stopped()) return cancelled;
        while (cursor < events.size() && events[cursor].time == time) {
            const auto &event = events[cursor++];
            if (event.start) active.insert(event.rank);
            else active.erase(event.rank);
        }
        QStringList key;
        key.reserve(qsizetype(active.size()));
        for (int rank : active) key.append(cues[ordered[rank].row].text);
        auto name = images.value(key);
        if (name.isEmpty()) {
            if (images.size() >= limits.images || diskBytes >= limits.bytes) return limitError;
            const qint64 remaining = limits.bytes - diskBytes;
            volume.refresh();
            const qint64 freeBytes = volume.bytesAvailable();
            const bool diskLimited = volume.isReady() && freeBytes >= 0 && freeBytes < remaining;
            const qint64 budget = diskLimited ? freeBytes : remaining;
            if (budget <= 0) return diskError;
            QVector<RenderCaption> captions;
            captions.reserve(key.size());
            for (const auto &text : key) captions.append({text, {}, 0});
            const auto layout = SubtitleRenderer::layout(displayAspect, style, captions);
            if (layout.overflow)
                return {false, QStringLiteral("字幕在 %1 秒超出安全範圍，請縮小字級或調整字幕").arg(timestamp(time))};
            if (stopped()) return cancelled;
            auto frame = SubtitleRenderer::rasterize(layout, storage);
            if (frame.isNull()) return {false, QStringLiteral("字幕解析度超過影像記憶體上限")};
            // QPainter paints premultiplied samples, PNG stores straight RGBA.
            frame = frame.convertToFormat(QImage::Format_RGBA8888);
            if (frame.isNull()) return {false, QStringLiteral("無法配置字幕 RGBA 轉換記憶體")};
            name = QStringLiteral("caption-%1.png").arg(images.size());
            BoundedPngFile file(dir.filePath(name), budget);
            if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly | QIODevice::Unbuffered))
                return diskError;
            QImageWriter writer(&file, "png");
            if (!writer.write(frame) || file.hitLimit || !file.flush())
                return file.hitLimit && !diskLimited ? limitError : diskError;
            if (stopped()) return cancelled;
            diskBytes += budget - file.bytesLeft();
            images.insert(key, name);
        }

        if (name != previousImage) {
            if (!previousImage.isEmpty() && !writeEntry(previousImage, time - imageStart))
                return diskError;
            previousImage = name;
            imageStart = time;
        }
        const int percent = int(100LL * cursor / events.size());
        if (progress && percent > lastProgress) {
            lastProgress = percent;
            progress(percent);
        }
        if (cursor == events.size()) break;
        time = events[cursor].time;
    }
    // The final transparent image clears the secondary stream for repeat-last.
    if (!writeEntry(previousImage, 0) || !manifest.flush()) return diskError;
    return {true, {}};
}

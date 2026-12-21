#include "srtfilehandler.hpp"
#include "subtitletimepolicy.hpp"
#include <QFile>
#include <QSaveFile>
#include <QTextStream>
#include <QRegularExpression>
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include <QStringConverter>
#endif

static void useUtf8(QTextStream &stream)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    stream.setEncoding(QStringConverter::Utf8);
#else
    stream.setCodec("UTF-8");
#endif
    stream.setAutoDetectUnicode(false);
}

bool SrtFileHandler::load(const QString &path, QVector<SubtitleItem> &items, QString &error)
{
    error.clear();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) { error = file.errorString(); return false; }
    QByteArray bytes = file.readAll();
    if (file.error() != QFileDevice::NoError) { error = file.errorString(); return false; }
    if (bytes.startsWith(QByteArray::fromHex("efbbbf"))) bytes.remove(0, 3);
    // Reject damaged UTF-8 instead of silently saving replacement characters.
    QString content = QString::fromUtf8(bytes);
    if (content.toUtf8() != bytes) {
        error = QStringLiteral("檔案不是有效的 UTF-8，請先轉換編碼後再匯入。");
        return false;
    }
    if (content.startsWith(QChar(0xfeff))) content.remove(0, 1);
    content.replace("\r\n", "\n");
    content.replace('\r', '\n');
    const auto lines = content.split('\n');
    QVector<SubtitleItem> parsed;
    int i = 0;
    // 完整解析成功才取代原資料，無效檔案不會破壞編輯中的字幕。
    while (i < lines.size()) {
        if (lines[i].trimmed().isEmpty()) { ++i; continue; }
        const int lineNumber = i + 1;
        bool ok = false;
        int number = lines[i++].trimmed().toInt(&ok);
        SubtitleItem item;
        bool valid = ok && number > 0 && i < lines.size();
        if (valid) {
            const auto times = lines[i++].split(QStringLiteral("-->"));
            valid = times.size() == 2 && SubtitleItem::parseTime(times[0], item.startMs)
                && SubtitleItem::parseTime(times[1], item.endMs) && SubtitleTimePolicy::valid(item.startMs,item.endMs);
        }
        QStringList text;
        while (valid && i < lines.size() && !lines[i].trimmed().isEmpty()) text.append(lines[i++]);
        if (!valid || text.isEmpty()) {
            error = QStringLiteral("第 %1 行附近的 SRT 格式無效：請確認編號、時間及非空白字幕內容。").arg(lineNumber);
            return false;
        }
        item.number = parsed.size() + 1;
        item.text = text.join('\n');
        parsed.append(item);
    }
    items = parsed;
    return true;
}

bool SrtFileHandler::save(const QString &path, const QVector<SubtitleItem> &items, QString &error)
{
    error.clear();
    for (const auto &item : items) {
        if (!SubtitleTimePolicy::valid(item.startMs,item.endMs)
            || item.text.trimmed().isEmpty() || item.text.contains('\r')
            || item.text.split('\n').contains(QString()) ) {
            error = QStringLiteral("字幕時間或內容無效；內容不可為空或包含空白分隔行。"); return false;
        }
        for (const auto &line : item.text.split('\n')) {
            if (line.trimmed().isEmpty()) { error = QStringLiteral("字幕內容不可包含空白分隔行。"); return false; }
        }
    }
    // 暫存後原子取代，寫入失敗時保留原檔。
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) { error = file.errorString(); return false; }
    QTextStream stream(&file);
    useUtf8(stream);
    for (int i = 0; i < items.size(); ++i) {
        const auto &item = items[i];
        stream << i + 1 << '\n' << SubtitleItem::formatTime(item.startMs) << " --> "
               << SubtitleItem::formatTime(item.endMs) << '\n' << item.text << "\n\n";
    }
    stream.flush();
    if (stream.status() != QTextStream::Ok) { error = QStringLiteral("寫入失敗。"); return false; }
    if (!file.commit()) { error = file.errorString(); return false; }
    return true;
}

#include "subtitlemodel.h"
#include <QRegularExpression>

QString SubtitleItem::formatTime(qint64 ms)
{
    return QStringLiteral("%1:%2:%3,%4")
        .arg(ms / 3600000, 2, 10, QLatin1Char('0'))
        .arg(ms / 60000 % 60, 2, 10, QLatin1Char('0'))
        .arg(ms / 1000 % 60, 2, 10, QLatin1Char('0'))
        .arg(ms % 1000, 3, 10, QLatin1Char('0'));
}

bool SubtitleItem::parseTime(const QString &text, qint64 &ms)
{
    static const QRegularExpression pattern(QStringLiteral("^(\\d{2,6}):([0-5]\\d):([0-5]\\d)[,.](\\d{3})$"));
    const auto match = pattern.match(text.trimmed());
    if (!match.hasMatch()) return false;
    ms = match.captured(1).toLongLong() * 3600000
        + match.captured(2).toLongLong() * 60000
        + match.captured(3).toLongLong() * 1000 + match.captured(4).toLongLong();
    return true;
}

bool subtitlePriorityBefore(int trackA, qint64 startA, int rowA, int trackB, qint64 startB, int rowB) {
    if(trackA != trackB)return trackA < trackB;
    if(startA != startB)return startA > startB;
    return rowA > rowB;
}

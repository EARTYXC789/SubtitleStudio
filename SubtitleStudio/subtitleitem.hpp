#pragma once
#include <QString>

// 以毫秒儲存時間，避免 QTime 的 24 小時限制。
struct SubtitleItem {
    int number = 1;
    qint64 startMs = 0;
    qint64 endMs = 2000;
    QString text;
    quint64 trackId = 1; // SRT imports start on S1; future project formats retain this ID.
    quint64 id = 0; // Stable project identity; independent of display number.
    static QString formatTime(qint64 ms);
    static bool parseTime(const QString &text, qint64 &ms);
};

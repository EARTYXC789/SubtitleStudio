#pragma once
#include "subtitlemodel.h"
#include <QVector>

class SrtFileHandler {
public:
    static bool load(const QString &path, QVector<SubtitleItem> &items, QString &error);
    static bool save(const QString &path, const QVector<SubtitleItem> &items, QString &error);
};

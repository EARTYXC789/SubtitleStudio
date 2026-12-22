#pragma once
#include <QColor>
#include <QtGlobal>
// Stable across project reloads and track reordering, without a schema field.
inline QColor subtitleTrackColor(quint64 id) {
    return QColor::fromHsv(int((id % 360 * 137) % 360), 155, 245);
}

#pragma once

#include <QColor>
#include <QIcon>

namespace StudioIcons {

enum class Glyph {
    Open,
    Save,
    Video,
    Undo,
    Redo,
    Add,
    Remove,
    Split,
    Style,
    Placement,
    Snap,
    Export,
    Play,
    Pause,
    Stop,
    Fullscreen,
    Restore,
    EyeOn,
    EyeOff,
    LockOn,
    LockOff,
    ExportOn,
    ExportOff,
    Up,
    Down,
    Rename,
    Settings
};

QIcon icon(Glyph glyph, int logicalSize = 16);
QIcon coloredIcon(Glyph glyph, const QColor &color, int logicalSize = 16);

} // namespace StudioIcons

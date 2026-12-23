#pragma once

#include <QColor>
#include <QIcon>
#include <QPalette>
#include <QString>

namespace StudioTheme {

// Pure Neutral Black-Gray palette tokens (zero blue cast).
inline constexpr const char *kCanvas       = "#101010";
inline constexpr const char *kWell         = "#141414";
inline constexpr const char *kPanel        = "#1B1B1B";
inline constexpr const char *kHeader       = "#232323";
inline constexpr const char *kControl      = "#2E2E2E";
inline constexpr const char *kControlHover = "#3A3A3A";
inline constexpr const char *kControlPress = "#202020";
inline constexpr const char *kDisabledBg   = "#181818";
inline constexpr const char *kBorder       = "#333333";
inline constexpr const char *kBorderHi     = "#565656";
inline constexpr const char *kSelection    = "#444444";
inline constexpr const char *kText         = "#ECECEC";
inline constexpr const char *kTextMuted    = "#A4A4A4";
inline constexpr const char *kTextDim      = "#6A6A6A";

// High-contrast vibrant peach-red for preview drag alignment/snap guide lines.
inline QColor dragGuideColor() { return QColor(QStringLiteral("#FF3B6B")); }
inline QColor playRowColor()   { return QColor(QStringLiteral("#2A2A2A")); }
inline QColor successColor()   { return QColor(QStringLiteral("#22C55E")); }
inline QColor warningColor()   { return QColor(QStringLiteral("#EAB308")); }
inline QColor errorColor()     { return QColor(QStringLiteral("#EF4444")); }
inline QColor mixedColor()     { return QColor(QStringLiteral("#C084FC")); }

QPalette palette();
QString styleSheet();

} // namespace StudioTheme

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
QIcon paletteIcon(const QColor &current);

} // namespace StudioIcons

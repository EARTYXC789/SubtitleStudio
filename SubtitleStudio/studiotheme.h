#pragma once

#include <QColor>
#include <QIcon>
#include <QPalette>
#include <QString>

// ============================================================================
// StudioTheme：黑灰無縫 FILL 主題色票、調色盤與全域 QSS 樣式表
// ============================================================================

namespace StudioTheme {

// 純中性黑灰階色票常數（零藍偏色，確保影片預覽色彩判斷不受介面色溫干擾）。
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

// 預覽畫面拖曳吸附導線與安全區輔助線採用高對比桃亮紅色，與各軌道配色清楚區隔。
inline QColor dragGuideColor() { return QColor(QStringLiteral("#FF3B6B")); }
inline QColor playRowColor()   { return QColor(QStringLiteral("#2A2A2A")); }
inline QColor successColor()   { return QColor(QStringLiteral("#22C55E")); }
inline QColor warningColor()   { return QColor(QStringLiteral("#EAB308")); }
inline QColor errorColor()     { return QColor(QStringLiteral("#EF4444")); }
inline QColor mixedColor()     { return QColor(QStringLiteral("#C084FC")); }

QPalette palette();
QString styleSheet();

} // namespace StudioTheme

// ============================================================================
// StudioIcons：零外部 SVG 依賴之多 DPI 向量繪製圖示庫
// ============================================================================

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

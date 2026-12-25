#include "studiotheme.h"

#include <QPainter>
#include <QPainterPath>
#include <QPixmap>

#include <cmath>
#include <utility>

namespace StudioTheme {

// 設定 Qt Fusion 基底調色盤，讓原生對話框與輸入框在未覆寫 QSS 處同樣維持一致深色對比。
QPalette palette()
{
    QPalette dark;
    dark.setColor(QPalette::Window, QColor(kPanel));
    dark.setColor(QPalette::WindowText, QColor(kText));
    dark.setColor(QPalette::Base, QColor(kWell));
    dark.setColor(QPalette::AlternateBase, QColor(kPanel));
    dark.setColor(QPalette::Text, QColor(kText));
    dark.setColor(QPalette::Button, QColor(kControl));
    dark.setColor(QPalette::ButtonText, QColor(kText));
    dark.setColor(QPalette::Highlight, QColor(kSelection));
    dark.setColor(QPalette::HighlightedText, Qt::white);
    dark.setColor(QPalette::ToolTipBase, QColor(kHeader));
    dark.setColor(QPalette::ToolTipText, QColor(kText));
    dark.setColor(QPalette::PlaceholderText, QColor(kTextDim));
    dark.setColor(QPalette::Mid, QColor(kBorder));
    dark.setColor(QPalette::Dark, QColor(kCanvas));
    dark.setColor(QPalette::Light, QColor(kBorderHi));

    for (const QPalette::ColorRole role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText}) {
        dark.setColor(QPalette::Disabled, role, QColor(kTextDim));
    }
    return dark;
}

// 全域 QSS 樣式表：定義無縫 FILL 工作區面板、工具列、軌道狀態籤、字幕清單與對話框外觀。
QString styleSheet()
{
    return QStringLiteral(R"QSS(
QMainWindow, QWidget#centralwidget {
    background: #101010;
    color: #ECECEC;
}
QWidget {
    font-family: "Microsoft JhengHei UI", "Segoe UI", sans-serif;
    font-size: 13px;
    color: #ECECEC;
}

/* 傳統桌面選單列 */
QMenuBar {
    background: #232323;
    color: #ECECEC;
    border-bottom: 1px solid #333333;
    padding: 1px 4px;
    spacing: 2px;
}
QMenuBar::item {
    background: transparent;
    padding: 4px 10px;
}
QMenuBar::item:selected, QMenuBar::item:pressed {
    background: #3E3E3E;
    color: #FFFFFF;
}
QMenu {
    background: #232323;
    color: #ECECEC;
    border: 1px solid #484848;
    padding: 4px 0;
}
QMenu::item {
    padding: 5px 24px 5px 14px;
}
QMenu::item:selected {
    background: #444444;
    color: #FFFFFF;
}
QMenu::item:disabled {
    color: #6A6A6A;
}
QMenu::separator {
    height: 1px;
    background: #333333;
    margin: 4px 8px;
}

/* 精簡單色工具列 */
QToolBar {
    background: #1B1B1B;
    border: none;
    border-bottom: 1px solid #333333;
    spacing: 2px;
    padding: 2px 6px;
}
QToolBar::separator {
    width: 1px;
    background: #333333;
    margin: 4px 5px;
}
QToolButton {
    background: transparent;
    color: #ECECEC;
    border: 1px solid transparent;
    border-radius: 2px;
    padding: 3px 6px;
}
QToolButton:hover {
    background: #2E2E2E;
    border-color: #484848;
}
QToolButton:pressed {
    background: #202020;
}
QToolButton:checked {
    background: #3D3D3D;
    border-color: #7A7A7A;
    color: #FFFFFF;
}
QToolButton:disabled {
    color: #6A6A6A;
    background: transparent;
    border-color: transparent;
}

/* 無縫滿版工作區面板（0 圓角、0 外邊距） */
QFrame#previewPanel, QFrame#subtitlePanel, QFrame#timelinePanel {
    background: #1B1B1B;
    border: none;
    border-radius: 0px;
}
QFrame#previewHeaderBar, QFrame#subtitleHeaderBar, QFrame#timelineControlBar {
    background: #232323;
    border: none;
    border-bottom: 1px solid #333333;
}
QFrame#previewMediaAlertBar {
    background: #2A1616;
    border: none;
    border-top: 1px solid #5C2828;
    border-bottom: 1px solid #5C2828;
}
QFrame#previewTransportBar {
    background: #1B1B1B;
    border: none;
    border-top: 1px solid #333333;
}
QFrame#videoSurface {
    background: #000000;
    border: none;
}

/* 分割器拖曳把手 */
QSplitter::handle {
    background: #0D0D0D;
}
QSplitter::handle:horizontal {
    width: 4px;
    border-left: 1px solid #2A2A2A;
    border-right: 1px solid #2A2A2A;
}
QSplitter::handle:vertical {
    height: 4px;
    border-top: 1px solid #2A2A2A;
    border-bottom: 1px solid #2A2A2A;
}
QSplitter::handle:hover {
    background: #555555;
}

/* 一般與強調按鈕 */
QPushButton {
    background: #2E2E2E;
    border: 1px solid #4A4A4A;
    border-radius: 2px;
    padding: 4px 10px;
    color: #ECECEC;
    min-height: 20px;
}
QPushButton:hover {
    background: #3B3B3B;
    border-color: #6E6E6E;
}
QPushButton:pressed {
    background: #222222;
}
QPushButton:focus {
    border-color: #9A9A9A;
}
QPushButton:disabled {
    background: #181818;
    border-color: #2B2B2B;
    color: #666666;
}
QPushButton[emphasis="primary"] {
    background: #444444;
    border-color: #9E9E9E;
    color: #FFFFFF;
    font-weight: 600;
}
QPushButton[emphasis="primary"]:hover {
    background: #525252;
    border-color: #CCCCCC;
}
QPushButton[emphasis="primary"]:disabled {
    background: #1B1B1B;
    border-color: #2F2F2F;
    color: #666666;
}
QPushButton[emphasis="danger"] {
    background: #3A1D1D;
    border-color: #884040;
    color: #FCA5A5;
}
QPushButton[emphasis="danger"]:hover {
    background: #4D2424;
    border-color: #EF4444;
}

/* 軌道三狀態切換籤（顯示／鎖定／輸出） */
QToolButton[flagChip="true"] {
    background: #262626;
    border: 1px solid #444444;
    padding: 2px 7px;
    font-size: 12px;
}
QToolButton[flagChip="true"]:hover {
    background: #343434;
    border-color: #666666;
}
QToolButton[flagChip="true"][flagTone="on"]:checked {
    background: #183422;
    border-color: #22C55E;
    color: #86EFAC;
}
QToolButton[flagChip="true"][flagTone="lock"]:checked {
    background: #3D1A1A;
    border-color: #EF4444;
    color: #FCA5A5;
}
QToolButton[flagChip="true"][flagTone="export"]:checked {
    background: #3A3A3A;
    border-color: #C4C4C4;
    color: #FFFFFF;
}
QToolButton[flagChip="true"][flagTone="export"]:!checked {
    background: #342A12;
    border-color: #B48A18;
    color: #FDE047;
}

/* 標題與狀態標籤 */
QLabel#previewHeading, QLabel#timelineHeading, QLabel#tableHeading {
    font-size: 12px;
    font-weight: 600;
    color: #D4D4D4;
}
QLabel#mediaState, QLabel#subtitleCount {
    color: #A4A4A4;
    font-size: 12px;
}
QLabel#playbackTime {
    color: #DCDCDC;
    font-family: "Cascadia Mono", "Consolas", monospace;
    font-size: 12px;
}
QLabel#previewOverflow {
    background: #332912;
    color: #FDE047;
    border-top: 1px solid #66521C;
    border-bottom: 1px solid #66521C;
    padding: 3px 8px;
    font-size: 12px;
}
QLabel#timingStatus {
    background: #1B1B1B;
    color: #9A9A9A;
    border-top: 1px solid #2C2C2C;
    padding: 2px 8px;
    font-size: 11px;
}
QLabel#mediaInspectionState {
    padding: 1px 8px;
    font-size: 12px;
    color: #DCDCDC;
}
QLabel[badge="warn"] {
    background: #362B12;
    color: #FDE047;
    border: 1px solid #85681C;
    padding: 1px 6px;
    font-size: 11px;
}
QLabel[badge="error"] {
    background: #3E1919;
    color: #FCA5A5;
    border: 1px solid #993333;
    padding: 2px 6px;
    font-size: 12px;
}
QLabel[badge="ok"] {
    background: #163320;
    color: #86EFAC;
    border: 1px solid #2A7A46;
    padding: 1px 6px;
    font-size: 11px;
}
QLabel[badge="draft"] {
    background: #421420;
    color: #FF9AB4;
    border: 1px solid #FF3B6B;
    padding: 1px 7px;
    font-size: 11px;
    font-weight: 600;
}

/* 輸入框與下拉選單 */
QLineEdit, QTextEdit, QPlainTextEdit, QComboBox, QDoubleSpinBox, QSpinBox {
    background: #141414;
    color: #ECECEC;
    border: 1px solid #444444;
    border-radius: 2px;
    padding: 3px 6px;
    selection-background-color: #525252;
    selection-color: #FFFFFF;
}
QLineEdit:focus, QTextEdit:focus, QPlainTextEdit:focus,
QComboBox:focus, QDoubleSpinBox:focus, QSpinBox:focus {
    border-color: #9A9A9A;
}
QLineEdit:disabled, QComboBox:disabled, QDoubleSpinBox:disabled, QSpinBox:disabled {
    background: #181818;
    color: #666666;
    border-color: #2B2B2B;
}
QLineEdit[invalid="true"], QDoubleSpinBox[invalid="true"] {
    border: 1px solid #EF4444;
    background: #261414;
    color: #FCA5A5;
}
QComboBox QAbstractItemView {
    background: #232323;
    color: #ECECEC;
    border: 1px solid #4A4A4A;
    selection-background-color: #444444;
    selection-color: #FFFFFF;
}

/* 核取方塊（保留 Fusion 原生勾選指示器以確保跨 DPI 清晰可見） */
QCheckBox {
    spacing: 6px;
    color: #DCDCDC;
}
QCheckBox:disabled {
    color: #666666;
}

/* 播放進度與音量滑桿 */
QSlider::groove:horizontal {
    height: 4px;
    background: #363636;
    border-radius: 2px;
}
QSlider::sub-page:horizontal {
    background: #9E9E9E;
    border-radius: 2px;
}
QSlider::handle:horizontal {
    width: 10px;
    height: 14px;
    margin: -5px 0;
    border-radius: 2px;
    background: #E0E0E0;
    border: 1px solid #141414;
}
QSlider::handle:horizontal:hover {
    background: #FFFFFF;
}
QSlider::handle:horizontal:disabled {
    background: #4A4A4A;
}

/* 滿版字幕清單表格 */
QTableWidget {
    background: #141414;
    alternate-background-color: #181818;
    color: #ECECEC;
    border: none;
    gridline-color: #262626;
    selection-background-color: #444444;
    selection-color: #FFFFFF;
    outline: 0;
}
QTableWidget::item {
    padding: 3px 6px;
}
QTableWidget::item:selected {
    background: #444444;
    color: #FFFFFF;
}
QHeaderView::section {
    background: #232323;
    color: #CCCCCC;
    font-weight: 600;
    font-size: 12px;
    border: none;
    border-right: 1px solid #333333;
    border-bottom: 1px solid #333333;
    padding: 5px 8px;
}

/* 分頁籤與對話框 */
QDialog, QMessageBox {
    background: #1B1B1B;
    color: #ECECEC;
}
QDialog QLabel {
    color: #ECECEC;
    background: transparent;
}
QTabWidget::pane {
    border: 1px solid #333333;
    background: #141414;
    top: -1px;
}
QTabBar::tab {
    background: #232323;
    color: #A4A4A4;
    border: 1px solid #333333;
    padding: 6px 12px;
    margin-right: 2px;
}
QTabBar::tab:selected {
    background: #363636;
    color: #FFFFFF;
    border-color: #666666;
    border-bottom-color: #363636;
}
QTabBar::tab:hover:!selected {
    background: #2C2C2C;
    color: #DCDCDC;
}
QScrollArea {
    background: #141414;
    border: none;
}
QFrame[card="panel"] {
    background: #141414;
    border: 1px solid #333333;
}
QToolButton[anchorCell="true"] {
    background: #2A2A2A;
    border: 1px solid #444444;
    color: #CCCCCC;
    min-width: 44px;
    min-height: 26px;
    font-size: 11px;
}
QToolButton[anchorCell="true"]:hover {
    background: #3A3A3A;
    border-color: #777777;
}
QToolButton[anchorCell="true"]:checked {
    background: #FF3B6B;
    border-color: #FFFFFF;
    color: #FFFFFF;
    font-weight: 600;
}
QToolButton[anchorCell="true"]:disabled {
    background: #1A1A1A;
    border-color: #2A2A2A;
    color: #555555;
}

/* 進度條與捲軸 */
QProgressBar {
    background: #141414;
    border: 1px solid #3A3A3A;
    text-align: center;
    color: #ECECEC;
    min-height: 16px;
}
QProgressBar::chunk {
    background: #6E6E6E;
}
QScrollBar:vertical {
    background: #141414;
    width: 11px;
    margin: 0;
}
QScrollBar::handle:vertical {
    background: #3C3C3C;
    min-height: 24px;
}
QScrollBar::handle:vertical:hover {
    background: #555555;
}
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {
    height: 0px;
}
QScrollBar:horizontal {
    background: #141414;
    height: 11px;
    margin: 0;
}
QScrollBar::handle:horizontal {
    background: #3C3C3C;
    min-width: 24px;
}
QScrollBar::handle:horizontal:hover {
    background: #555555;
}
QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal {
    width: 0px;
}

/* 狀態列與浮動提示 */
QStatusBar {
    background: #232323;
    color: #A4A4A4;
    border-top: 1px solid #333333;
    font-size: 12px;
}
QStatusBar::item {
    border: none;
}
QToolTip {
    background: #262626;
    color: #ECECEC;
    border: 1px solid #555555;
    padding: 4px 6px;
}
)QSS");
}

} // namespace StudioTheme

// ============================================================================
// StudioIcons：16×16 參考空間向量圖形繪製與多倍數 DPR 光柵化
// ============================================================================

namespace {

void paintGlyph(QPainter &p, StudioIcons::Glyph glyph, const QColor &color)
{
    p.setRenderHint(QPainter::Antialiasing, true);
    QPen pen(color, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);

    using G = StudioIcons::Glyph;
    switch (glyph) {
    case G::Open: {
        QPainterPath path;
        path.moveTo(2.0, 4.5);
        path.lineTo(6.2, 4.5);
        path.lineTo(7.6, 6.0);
        path.lineTo(14.0, 6.0);
        path.lineTo(14.0, 12.8);
        path.lineTo(2.0, 12.8);
        path.closeSubpath();
        p.drawPath(path);
        break;
    }
    case G::Save:
        p.drawRect(QRectF(2.5, 2.5, 11.0, 11.0));
        p.drawRect(QRectF(5.0, 2.5, 6.0, 4.0));
        p.drawRect(QRectF(4.5, 9.0, 7.0, 4.5));
        break;

    case G::Video: {
        p.drawRect(QRectF(2.0, 4.0, 8.8, 8.0));
        const QPolygonF lens{{11.0, 7.0}, {14.2, 5.0}, {14.2, 11.0}, {11.0, 9.0}};
        p.drawPolygon(lens);
        break;
    }
    case G::Undo: {
        QPainterPath arrow;
        arrow.moveTo(5.5, 4.0);
        arrow.lineTo(2.5, 7.0);
        arrow.lineTo(5.5, 10.0);
        p.drawPath(arrow);

        QPainterPath arc;
        arc.moveTo(3.0, 7.0);
        arc.lineTo(9.8, 7.0);
        arc.cubicTo(13.2, 7.0, 13.5, 12.2, 9.2, 12.2);
        arc.lineTo(6.5, 12.2);
        p.drawPath(arc);
        break;
    }
    case G::Redo: {
        QPainterPath arrow;
        arrow.moveTo(10.5, 4.0);
        arrow.lineTo(13.5, 7.0);
        arrow.lineTo(10.5, 10.0);
        p.drawPath(arrow);

        QPainterPath arc;
        arc.moveTo(13.0, 7.0);
        arc.lineTo(6.2, 7.0);
        arc.cubicTo(2.8, 7.0, 2.5, 12.2, 6.8, 12.2);
        arc.lineTo(9.5, 12.2);
        p.drawPath(arc);
        break;
    }
    case G::Add:
        p.drawLine(QPointF(8.0, 3.0), QPointF(8.0, 13.0));
        p.drawLine(QPointF(3.0, 8.0), QPointF(13.0, 8.0));
        break;

    case G::Remove:
        p.drawLine(QPointF(3.0, 4.5), QPointF(13.0, 4.5));
        p.drawLine(QPointF(6.0, 2.5), QPointF(10.0, 2.5));
        p.drawRect(QRectF(4.2, 4.5, 7.6, 9.0));
        p.drawLine(QPointF(6.7, 7.0), QPointF(6.7, 11.2));
        p.drawLine(QPointF(9.3, 7.0), QPointF(9.3, 11.2));
        break;

    case G::Split:
        p.drawLine(QPointF(8.0, 2.0), QPointF(8.0, 14.0));
        p.drawRect(QRectF(2.2, 5.2, 3.6, 5.6));
        p.drawRect(QRectF(10.2, 5.2, 3.6, 5.6));
        break;

    case G::Style:
        p.drawLine(QPointF(3.5, 13.0), QPointF(7.8, 3.0));
        p.drawLine(QPointF(7.8, 3.0), QPointF(12.2, 13.0));
        p.drawLine(QPointF(5.2, 9.6), QPointF(10.5, 9.6));
        break;

    case G::Placement:
        p.drawRect(QRectF(2.5, 2.5, 11.0, 11.0));
        p.drawLine(QPointF(8.0, 5.0), QPointF(8.0, 11.0));
        p.drawLine(QPointF(5.0, 8.0), QPointF(11.0, 8.0));
        break;

    case G::Snap:
        p.drawLine(QPointF(8.0, 2.0), QPointF(8.0, 14.0));
        p.drawLine(QPointF(2.0, 8.0), QPointF(14.0, 8.0));
        p.drawRect(QRectF(5.5, 5.5, 5.0, 5.0));
        break;

    case G::Export:
        p.drawLine(QPointF(8.0, 10.5), QPointF(8.0, 2.8));
        p.drawLine(QPointF(5.0, 5.8), QPointF(8.0, 2.8));
        p.drawLine(QPointF(11.0, 5.8), QPointF(8.0, 2.8));
        p.drawLine(QPointF(2.8, 10.5), QPointF(2.8, 13.2));
        p.drawLine(QPointF(2.8, 13.2), QPointF(13.2, 13.2));
        p.drawLine(QPointF(13.2, 13.2), QPointF(13.2, 10.5));
        break;

    case G::Play: {
        p.setBrush(color);
        p.setPen(Qt::NoPen);
        const QPolygonF triangle{{4.5, 3.0}, {13.0, 8.0}, {4.5, 13.0}};
        p.drawPolygon(triangle);
        break;
    }
    case G::Pause:
        p.setBrush(color);
        p.setPen(Qt::NoPen);
        p.drawRect(QRectF(4.0, 3.0, 2.8, 10.0));
        p.drawRect(QRectF(9.2, 3.0, 2.8, 10.0));
        break;

    case G::Stop:
        p.setBrush(color);
        p.setPen(Qt::NoPen);
        p.drawRect(QRectF(3.8, 3.8, 8.4, 8.4));
        break;

    case G::Fullscreen:
        p.drawLine(QPointF(2.5, 6.0), QPointF(2.5, 2.5));
        p.drawLine(QPointF(2.5, 2.5), QPointF(6.0, 2.5));
        p.drawLine(QPointF(10.0, 2.5), QPointF(13.5, 2.5));
        p.drawLine(QPointF(13.5, 2.5), QPointF(13.5, 6.0));
        p.drawLine(QPointF(2.5, 10.0), QPointF(2.5, 13.5));
        p.drawLine(QPointF(2.5, 13.5), QPointF(6.0, 13.5));
        p.drawLine(QPointF(10.0, 13.5), QPointF(13.5, 13.5));
        p.drawLine(QPointF(13.5, 13.5), QPointF(13.5, 10.0));
        break;

    case G::Restore:
        p.drawRect(QRectF(3.0, 5.5, 7.5, 7.5));
        p.drawLine(QPointF(5.5, 5.5), QPointF(5.5, 3.0));
        p.drawLine(QPointF(5.5, 3.0), QPointF(13.0, 3.0));
        p.drawLine(QPointF(13.0, 3.0), QPointF(13.0, 10.5));
        p.drawLine(QPointF(13.0, 10.5), QPointF(10.5, 10.5));
        break;

    case G::EyeOn:
    case G::EyeOff: {
        QPainterPath eye;
        eye.moveTo(1.8, 8.0);
        eye.quadTo(8.0, 3.0, 14.2, 8.0);
        eye.quadTo(8.0, 13.0, 1.8, 8.0);
        p.drawPath(eye);
        p.drawEllipse(QPointF(8.0, 8.0), 2.0, 2.0);
        if (glyph == G::EyeOff) {
            p.drawLine(QPointF(2.5, 13.5), QPointF(13.5, 2.5));
        }
        break;
    }
    case G::LockOn:
    case G::LockOff: {
        p.drawRect(QRectF(3.5, 7.5, 9.0, 6.0));
        QPainterPath shackle;
        shackle.moveTo(5.5, 7.5);
        shackle.lineTo(5.5, 5.2);
        shackle.cubicTo(5.5, 2.8, 10.5, 2.8, 10.5, 5.2);
        if (glyph == G::LockOn) {
            shackle.lineTo(10.5, 7.5);
        }
        p.drawPath(shackle);
        break;
    }
    case G::ExportOn:
    case G::ExportOff:
        p.drawRect(QRectF(2.2, 3.5, 11.6, 9.0));
        p.drawLine(QPointF(5.0, 3.5), QPointF(5.0, 12.5));
        p.drawLine(QPointF(11.0, 3.5), QPointF(11.0, 12.5));
        if (glyph == G::ExportOff) {
            p.drawLine(QPointF(2.2, 13.2), QPointF(13.8, 2.8));
        }
        break;

    case G::Up:
        p.drawLine(QPointF(8.0, 12.8), QPointF(8.0, 3.4));
        p.drawLine(QPointF(4.4, 6.8), QPointF(8.0, 3.2));
        p.drawLine(QPointF(11.6, 6.8), QPointF(8.0, 3.2));
        break;

    case G::Down:
        p.drawLine(QPointF(8.0, 3.2), QPointF(8.0, 12.6));
        p.drawLine(QPointF(4.4, 9.2), QPointF(8.0, 12.8));
        p.drawLine(QPointF(11.6, 9.2), QPointF(8.0, 12.8));
        break;

    case G::Rename:
        p.drawLine(QPointF(3.0, 13.0), QPointF(5.8, 12.2));
        p.drawLine(QPointF(5.8, 12.2), QPointF(12.8, 5.2));
        p.drawLine(QPointF(12.8, 5.2), QPointF(10.8, 3.2));
        p.drawLine(QPointF(10.8, 3.2), QPointF(3.8, 10.2));
        p.drawLine(QPointF(3.8, 10.2), QPointF(3.0, 13.0));
        break;

    case G::Settings:
        p.drawEllipse(QPointF(8.0, 8.0), 2.6, 2.6);
        for (int i = 0; i < 8; ++i) {
            const double angle = i * 3.141592653589793 / 4.0;
            p.drawLine(QPointF(8.0 + 4.2 * std::cos(angle), 8.0 + 4.2 * std::sin(angle)),
                       QPointF(8.0 + 5.8 * std::cos(angle), 8.0 + 5.8 * std::sin(angle)));
        }
        break;
    }
}

// 針對指定螢幕縮放倍率（DPR）建立清晰向量光柵圖，支援 100% / 150% / 200% 多螢幕顯示。
QPixmap renderPixmap(StudioIcons::Glyph glyph, const QColor &color, int logicalSize, qreal dpr)
{
    const int pixelSize = int(std::round(logicalSize * dpr));
    QPixmap pixmap(pixelSize, pixelSize);
    pixmap.setDevicePixelRatio(dpr);
    pixmap.fill(Qt::transparent);

    QPainter painter(&pixmap);
    const qreal scale = logicalSize / 16.0;
    painter.scale(scale, scale);
    paintGlyph(painter, glyph, color);
    painter.end();
    return pixmap;
}

} // namespace

namespace StudioIcons {

QIcon icon(Glyph glyph, int logicalSize)
{
    QIcon result;
    for (const qreal dpr : {1.0, 1.5, 2.0}) {
        result.addPixmap(renderPixmap(glyph, QColor(QStringLiteral("#DCDCDC")), logicalSize, dpr), QIcon::Normal);
        result.addPixmap(renderPixmap(glyph, QColor(QStringLiteral("#FFFFFF")), logicalSize, dpr), QIcon::Active);
        result.addPixmap(renderPixmap(glyph, QColor(QStringLiteral("#626262")), logicalSize, dpr), QIcon::Disabled);
    }
    return result;
}

QIcon coloredIcon(Glyph glyph, const QColor &color, int logicalSize)
{
    QIcon result;
    for (const qreal dpr : {1.0, 1.5, 2.0}) {
        result.addPixmap(renderPixmap(glyph, color, logicalSize, dpr), QIcon::Normal);
        result.addPixmap(renderPixmap(glyph, color.lighter(115), logicalSize, dpr), QIcon::Active);
        result.addPixmap(renderPixmap(glyph, QColor(QStringLiteral("#626262")), logicalSize, dpr), QIcon::Disabled);
    }
    return result;
}

// 快捷樣式列專用調色盤圖示，底部色條即時反映目前選取字幕的文字顏色。
QIcon paletteIcon(const QColor &current)
{
    QIcon result;
    for (const qreal dpr : {1.0, 1.5, 2.0}) {
        const int pixelSize = int(std::round(22.0 * dpr));
        QPixmap pixmap(pixelSize, pixelSize);
        pixmap.setDevicePixelRatio(dpr);
        pixmap.fill(Qt::transparent);

        QPainter p(&pixmap);
        p.setRenderHint(QPainter::Antialiasing);
        p.scale(22.0 / 64.0, 22.0 / 64.0);
        p.setPen(Qt::NoPen);

        p.setBrush(QColor(QStringLiteral("#E2CEA6")));
        p.drawEllipse(QRectF(4.0, 2.0, 56.0, 46.0));
        p.setBrush(QColor(QStringLiteral("#1B1B1B")));
        p.drawEllipse(QRectF(38.0, 29.0, 13.0, 11.0));

        static constexpr std::pair<QPointF, const char *> pigmentDots[]{
            {{18.0, 30.0}, "#EF4444"},
            {{19.0, 16.0}, "#F59E0B"},
            {{33.0, 11.0}, "#22C55E"},
            {{47.0, 17.0}, "#3B82F6"}
        };
        for (const auto &[center, hexColor] : pigmentDots) {
            p.setBrush(QColor(QLatin1String(hexColor)));
            p.drawEllipse(center, 6.0, 6.0);
        }

        if (current.isValid()) {
            p.setPen(QPen(QColor(QStringLiteral("#787878")), 2.5));
            p.setBrush(current);
            p.drawRoundedRect(QRectF(5.0, 51.0, 54.0, 11.0), 2.0, 2.0);
        }
        p.end();
        result.addPixmap(pixmap);
    }
    return result;
}

} // namespace StudioIcons

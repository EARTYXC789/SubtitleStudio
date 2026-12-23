#include "studiotheme.h"

namespace StudioTheme {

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
    for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
        dark.setColor(QPalette::Disabled, role, QColor(kTextDim));
    return dark;
}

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

/* Classic Desktop Menu Bar */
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

/* Slim Classic Toolbar */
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

/* Seamless FILL Panes (Zero Rounded Cards) */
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

/* Splitters */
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

/* Buttons */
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

/* Track Flag Chips */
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

/* Labels & Status Badges */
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

/* Inputs & Combos */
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

/* CheckBoxes */
QCheckBox {
    spacing: 6px;
    color: #DCDCDC;
}
QCheckBox:disabled {
    color: #666666;
}

/* Sliders */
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

/* Full-Bleed Cue Table */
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

/* Tabs & Dialogs */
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

/* Progress & ScrollBars */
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

/* StatusBar & ToolTip */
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

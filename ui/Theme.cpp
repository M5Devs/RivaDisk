// RivaDisk - GPLv3 - see LICENSE

#include "ui/Theme.hpp"

namespace rivadisk::ui {

QString applicationStyleSheet() {
    return QStringLiteral(R"QSS(
QWidget {
    background-color: #0f1115;
    color: #e6e9ef;
    font-size: 13px;
}

QLabel,
QFrame#sidebar QLabel,
QFrame#sidebar QWidget {
    background: transparent;
}

QMainWindow, QStackedWidget {
    background-color: #0f1115;
}

QFrame#sidebar {
    background-color: #141824;
    border-right: 1px solid #232a38;
}

QLabel#brandTitle {
    font-size: 20px;
    font-weight: 700;
    color: #f5f7fb;
}

QLabel#brandSubtitle {
    color: #8b95a7;
    font-size: 11px;
}

QLabel#navGroupLabel {
    color: #6b7688;
    font-size: 10px;
    font-weight: 600;
    letter-spacing: 1px;
    padding: 6px 10px 2px 10px;
}

QPushButton#navButton {
    text-align: left;
    padding: 7px 10px;
    border: 1px solid transparent;
    border-radius: 7px;
    background: transparent;
    color: #c3cad8;
    font-size: 13px;
}

QPushButton#navButton:hover {
    background-color: #1c2230;
    color: #eef1f7;
}

QPushButton#navButton:checked {
    background-color: #1d2b47;
    border-color: #2c4776;
    color: #ffffff;
    font-weight: 600;
}

QLabel#versionLabel {
    color: #6b7688;
    font-size: 10px;
    padding: 4px 10px;
}

QLabel#pageTitle {
    font-size: 22px;
    font-weight: 700;
    color: #f5f7fb;
}

QLabel#pageSubtitle {
    color: #8b95a7;
    font-size: 12px;
}

QFrame#card {
    background-color: #161b26;
    border: 1px solid #232a38;
    border-radius: 10px;
}

QLabel#sectionTitle {
    font-size: 13px;
    font-weight: 600;
    color: #dfe4ee;
}

QLabel#muted {
    color: #8b95a7;
}

QLabel#messageBar {
    background-color: #2a1f22;
    border: 1px solid #6e3a41;
    border-radius: 8px;
    color: #ffb4bc;
    padding: 8px 10px;
}

QLabel#milestoneBadge {
    background-color: #1d2b47;
    border: 1px solid #2c4776;
    border-radius: 9px;
    color: #9dc0ff;
    font-size: 10px;
    font-weight: 700;
    padding: 3px 9px;
}

QComboBox, QLineEdit {
    background-color: #10141d;
    border: 1px solid #2a3242;
    border-radius: 7px;
    padding: 6px 8px;
    color: #e6e9ef;
    selection-background-color: #2c4776;
}

QComboBox:focus, QLineEdit:focus {
    border-color: #4f8cff;
}

QComboBox QAbstractItemView {
    background-color: #161b26;
    border: 1px solid #2a3242;
    selection-background-color: #1d2b47;
}

QPushButton#primaryButton {
    background-color: #4f8cff;
    border: none;
    border-radius: 7px;
    color: #ffffff;
    font-weight: 600;
    padding: 7px 16px;
}

QPushButton#primaryButton:hover {
    background-color: #6ba1ff;
}

QPushButton#primaryButton:disabled {
    background-color: #2b3445;
    color: #7d8798;
}

QPushButton#ghostButton {
    background-color: transparent;
    border: 1px solid #2a3242;
    border-radius: 7px;
    color: #c3cad8;
    padding: 7px 14px;
}

QPushButton#ghostButton:hover {
    border-color: #3d4a61;
    background-color: #1a202c;
}

QCheckBox {
    color: #a8b1c1;
    spacing: 6px;
}

QTreeView, QTableView {
    background-color: #121722;
    border: 1px solid #232a38;
    border-radius: 8px;
    alternate-background-color: #151b27;
    outline: none;
}

QTreeView::item, QTableView::item {
    padding: 4px 6px;
}

QTreeView::item:selected, QTableView::item:selected {
    background-color: #1d2b47;
    color: #ffffff;
}

QHeaderView::section {
    background-color: #161b26;
    border: none;
    border-bottom: 1px solid #232a38;
    color: #8b95a7;
    padding: 6px 8px;
    font-size: 11px;
}

QSplitter::handle {
    background-color: #0f1115;
    width: 8px;
}

QStatusBar {
    background-color: #10141d;
    border-top: 1px solid #232a38;
    color: #7d8798;
    padding: 2px 10px;
}

QStatusBar QLabel {
    color: #7d8798;
    font-size: 11px;
}

QScrollBar:vertical {
    background: transparent;
    width: 10px;
    margin: 2px;
}

QScrollBar::handle:vertical {
    background: #2c3546;
    border-radius: 4px;
    min-height: 24px;
}

QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {
    height: 0;
}

QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {
    background: transparent;
}

QScrollBar:horizontal {
    background: transparent;
    height: 10px;
    margin: 2px;
}

QScrollBar::handle:horizontal {
    background: #2c3546;
    border-radius: 4px;
    min-width: 24px;
}

QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal {
    width: 0;
}

QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal {
    background: transparent;
}

QToolTip {
    background-color: #1c2230;
    color: #e6e9ef;
    border: 1px solid #2c3546;
    padding: 4px;
}
)QSS");
}

}  // namespace rivadisk::ui

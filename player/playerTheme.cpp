#include "playerTheme.h"
#include <QtWidgets>

void applyPlayerTheme(QWidget *root, bool dark) {
    const QString ink = dark ? "#e9eff3" : "#192c36";
    const QString bg = dark ? "#131a1e" : "#f4f6f6";
    const QString surface = dark ? "#1b2429" : "#ffffff";
    const QString muted = dark ? "#acbbc3" : "#52656e";
    const QString line = dark ? "#35434a" : "#d9e1e4";
    const QString hover = dark ? "#293d44" : "#e7f1f1";
    root->setObjectName("player");
    root->setStyleSheet(QString(R"(
        QWidget {color:%1;font:14px "Microsoft YaHei UI";}
        QWidget#player {background:%2;}
        QWidget#header {background:%3;border-bottom:1px solid %5;}
        QToolButton#caption,QToolButton#captionClose {background:transparent;border:0;font:12px "Segoe MDL2 Assets";}
        QToolButton#caption:hover,QToolButton#caption:pressed {background:%6;}
        QToolButton#captionClose:hover,QToolButton#captionClose:pressed {background:#c42b1c;color:white;}
        QWidget#dock {background:%3;border-top:1px solid %5;}
        QDialog#playbackSettings {background:%2;}
        QGroupBox {background:%3;border:1px solid %5;border-radius:8px;margin-top:10px;padding:14px 8px 6px;}
        QGroupBox::title {subcontrol-origin:margin;left:12px;padding:0 4px;color:%1;}
        QLabel {background:transparent;}
        QLabel#brand {font-size:22px;font-weight:700;}
        QLabel#headline {font-size:30px;font-weight:700;color:white;}
        QLabel#section {font-size:18px;font-weight:600;}
        QLabel#status,QLabel#emptyHistory {color:%4;}
        QLabel#emptyHistory,QTreeWidget {background:%3;border:1px solid %5;border-radius:9px;}
        QTreeWidget {outline:0;padding:6px 10px;}
        QTreeWidget::item {height:34px;padding:0 6px;}
        QTreeWidget::item:hover,QTreeWidget::item:selected {background:%6;color:%1;}
        QHeaderView::section {background:%3;color:%4;padding:6px;text-align:left;border:0;border-bottom:1px solid %5;}
        QPushButton,QComboBox,QLineEdit {background:%3;border:1px solid %5;border-radius:6px;padding:6px 12px;}
        QPushButton:hover {background:%6;}
        QPushButton:disabled,QComboBox:disabled {color:%4;}
        QPushButton#primary,QPushButton#transport {background:#146969;color:white;border:none;padding:8px 16px;font-weight:600;}
        QPushButton#primary:hover,QPushButton#transport:hover {background:#197d7b;}
        QPushButton#lastFile {background:rgba(17,35,46,190);color:white;border:1px solid #8c9ba0;padding:7px 12px;}
        QPushButton#lastFile:hover {background:#274951;}
        QLineEdit:focus,QPushButton:focus {border:1px solid #338f8e;}
        QComboBox {padding-right:30px;}
        QComboBox:hover,QComboBox:focus,QComboBox:on {border-color:#338f8e;}
        QComboBox::drop-down {subcontrol-origin:padding;subcontrol-position:top right;width:26px;background:transparent;border:0;border-left:1px solid %5;}
        QComboBox::down-arrow {image:url(:/art/chevron-down);width:12px;height:8px;}
        QComboBox QAbstractItemView {background:%3;color:%1;border:1px solid #338f8e;padding:4px;outline:0;selection-background-color:%6;selection-color:%1;}
        QComboBox QAbstractItemView::item {min-height:26px;padding:3px 6px;}
        QMenu {background:%3;color:%1;border:1px solid %5;padding:4px;}
        QMenu::item {padding:6px 20px;}
        QMenu::item:selected {background:%6;}
        QSlider::groove:horizontal {height:4px;background:%5;border-radius:2px;}
        QSlider::sub-page:horizontal {background:#29918b;border-radius:2px;}
        QSlider::handle:horizontal {background:#268981;border:2px solid %3;width:12px;margin:-6px 0;border-radius:8px;}
    )")
                            .arg(ink, bg, surface, muted, line, hover));
}

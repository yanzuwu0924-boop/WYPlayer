#include "playerTheme.h"

#include <QDir>
#include <QFile>
#include <QHash>
#include <QIcon>
#include <QTemporaryDir>
#include <QWidget>

const playerPalette &playerThemePalette() {
    static const auto palette = [] {
        playerPalette colors;
        colors.window = QColor("#101010");
        colors.surface = QColor("#191919");
        colors.titleBar = QColor("#131313");
        colors.text = QColor("#ededed");
        colors.heading = QColor("#f4f4f4");
        colors.mutedText = QColor("#b3b3b3");
        colors.disabledText = QColor("#999999");
        colors.icon = QColor("#e2e2e2");
        colors.line = QColor("#353535");
        colors.titleLine = QColor("#292929");
        colors.focus = QColor("#8c8c8c");
        colors.actionLine = QColor("#5c5c5c");
        colors.hover = QColor("#2b2b2b");
        colors.closeHover = QColor("#bd4150");
        colors.shade = QColor("#000000");
        colors.overlayHover = QColor("#3e3e3e");
        colors.overlayPressed = QColor("#4f4f4f");
        colors.overlayHighlight = QColor("#e0e0e0");
        colors.overlayLine = QColor("#d3d3d3");
        colors.progress = QColor("#e6e6e6");
        colors.notice = QColor("#f0c199");
        colors.captionText = QColor("#ffffff");
        colors.captionOutline = QColor("#000000");
        return colors;
    }();
    return palette;
}

namespace {
QString rgbComponents(const QColor &color) {
    return QStringLiteral("%1,%2,%3").arg(color.red()).arg(color.green()).arg(color.blue());
}

// QIcon 和样式表共用已着色的 SVG，保留矢量格式供不同 DPI 渲染。
QString coloredSvgPath(const QString &resourcePath, const QColor &color) {
    static const QTemporaryDir directory(QDir::tempPath() + QStringLiteral("/NewWYPlayer-icons-XXXXXX"));
    static QHash<QPair<QString, QRgb>, QString> paths;
    const auto key = qMakePair(resourcePath, color.rgb());
    const auto cached = paths.constFind(key);
    if (cached != paths.cend()) return *cached;
    if (!directory.isValid()) return resourcePath;

    QFile source(resourcePath);
    if (!source.open(QIODevice::ReadOnly)) return resourcePath;
    auto svg = source.readAll();
    svg.replace("currentColor", color.name().toLatin1());

    const auto path = directory.filePath(QString::number(paths.size()) + QStringLiteral(".svg"));
    QFile output(path);
    if (!output.open(QIODevice::WriteOnly) || output.write(svg) != svg.size() || !output.flush())
        return resourcePath;
    paths.insert(key, path);
    return path;
}

QString themedStyle(QString style) {
    const auto &colors = playerThemePalette();
    static const QHash<QString, QString> values{
        {QStringLiteral("@window@"), colors.window.name()},
        {QStringLiteral("@surface@"), colors.surface.name()},
        {QStringLiteral("@titleBar@"), colors.titleBar.name()},
        {QStringLiteral("@text@"), colors.text.name()},
        {QStringLiteral("@heading@"), colors.heading.name()},
        {QStringLiteral("@mutedText@"), colors.mutedText.name()},
        {QStringLiteral("@disabledText@"), colors.disabledText.name()},
        {QStringLiteral("@icon@"), colors.icon.name()},
        {QStringLiteral("@line@"), colors.line.name()},
        {QStringLiteral("@titleLine@"), colors.titleLine.name()},
        {QStringLiteral("@focus@"), colors.focus.name()},
        {QStringLiteral("@actionLine@"), colors.actionLine.name()},
        {QStringLiteral("@hover@"), colors.hover.name()},
        {QStringLiteral("@closeHover@"), colors.closeHover.name()},
        {QStringLiteral("@windowRgb@"), rgbComponents(colors.window)},
        {QStringLiteral("@shadeRgb@"), rgbComponents(colors.shade)},
        {QStringLiteral("@overlayHoverRgb@"), rgbComponents(colors.overlayHover)},
        {QStringLiteral("@overlayPressedRgb@"), rgbComponents(colors.overlayPressed)},
        {QStringLiteral("@overlayHighlightRgb@"), rgbComponents(colors.overlayHighlight)},
        {QStringLiteral("@overlayLineRgb@"), rgbComponents(colors.overlayLine)},
        {QStringLiteral("@progress@"), colors.progress.name()},
        {QStringLiteral("@progressRgb@"), rgbComponents(colors.progress)},
        {QStringLiteral("@notice@"), colors.notice.name()},
        {QStringLiteral("@chevron@"), coloredSvgPath(QStringLiteral(":/home/chevron-down.svg"), colors.mutedText)},
    };
    for (auto it = values.cbegin(); it != values.cend(); ++it)
        style.replace(it.key(), it.value());
    return style;
}
}

void applyPlayerTheme(QWidget *window) {
    static const auto style = themedStyle(QStringLiteral(R"(
        QWidget#demoWindow, QWidget#playbackWindow, homePageWidget, QDialog#playbackSettingsDialog, QMessageBox {background:@window@;}
        QLabel, QPushButton, QCheckBox, QComboBox, QLineEdit, QTreeWidget, QGroupBox, QMenu {color:@text@;}
        QLabel {background:transparent;}
        QLabel#settingsTitle {color:@heading@;font-size:19px;font-weight:600;}
        QLabel#settingsHint, QLabel#probeHint, QLabel#schemeHeading, QLabel#avcHeading, QLabel#hevcHeading,
        QLabel#av1EightHeading, QLabel#av1TenHeading {color:@mutedText@;}
        QFrame#schemePanel {background:@surface@;border:1px solid @line@;border-radius:9px;}
        QFrame#schemePanel QLabel[probeError="true"] {color:@notice@;}
        QRadioButton {color:@text@;spacing:10px;padding:0 5px;border-radius:5px;}
        QRadioButton:hover, QRadioButton:focus {background:@hover@;}
        QRadioButton:checked {color:@heading@;font-weight:600;}
        QRadioButton:disabled, QPushButton#detect:disabled {color:@disabledText@;}
        QRadioButton::indicator {width:14px;height:14px;border:1px solid @focus@;border-radius:8px;background:@window@;}
        QRadioButton::indicator:checked {width:8px;height:8px;border:4px solid @heading@;background:@window@;}
        QPushButton#detect:enabled {background:@text@;color:@window@;border-color:@text@;font-weight:600;}
        QPushButton#detect:enabled:hover {background:@heading@;}
        QLabel#homeHeading {color:@heading@;font-size:30px;font-weight:700;}
        QLabel#recentHeading {font-size:18px;font-weight:600;}
        QLabel#homeNotice {color:@text@;background:@hover@;border:1px solid @line@;border-radius:6px;padding:8px;}
        QLabel#emptyHistory {color:@mutedText@;}
        QLabel#emptyHistory, QTreeWidget {background:@surface@;border:1px solid @line@;border-radius:8px;}
        QTreeWidget {outline:0;padding:5px 9px;}
        QTreeWidget::item {height:34px;padding:0 6px;}
        QTreeWidget::item:selected {background:@hover@;color:@text@;}
        QHeaderView::section {background:@surface@;color:@mutedText@;padding:7px;border:0;border-bottom:1px solid @line@;}
        QPushButton,QComboBox,QLineEdit {background:@surface@;border:1px solid @line@;border-radius:5px;padding:6px 10px;}
        QPushButton:hover,QComboBox:hover {background:@hover@;}
        QLineEdit:focus,QComboBox:focus {border-color:@focus@;}
        QComboBox {padding-right:28px;}
        QComboBox::drop-down {subcontrol-origin:padding;subcontrol-position:top right;width:24px;border:0;}
        QComboBox::down-arrow {image:url("@chevron@");width:12px;height:8px;}
        QComboBox QAbstractItemView {background:@surface@;color:@text@;border:1px solid @line@;selection-background-color:@hover@;selection-color:@text@;}
        QPushButton#openVideo {background:@text@;color:@window@;border:0;padding:9px 16px;font-weight:600;}
        QPushButton#openVideo:hover {background:@heading@;}
        QPushButton#lastVideo {background:@surface@;color:@text@;border-color:@actionLine@;padding:8px 12px;}
        QPushButton#lastVideo:hover {background:@hover@;}
        QGroupBox {background:@surface@;border:1px solid @line@;border-radius:7px;margin-top:10px;padding:12px 9px 7px;}
        QGroupBox::title {subcontrol-origin:margin;left:10px;padding:0 4px;}
        QMenu {background:@surface@;border:1px solid @line@;padding:4px;}
        QMenu::item {padding:6px 18px;}
        QMenu::item:selected {background:@hover@;}
    )"));
    window->setStyleSheet(style);
}

void applyTitleBarTheme(QWidget *titleBar) {
    static const auto style = themedStyle(QStringLiteral(R"(
        titleBarWidget {background:@titleBar@;border-bottom:1px solid @titleLine@;}
        QLabel#brand {color:@heading@;font-weight:700;}
        QLabel#currentFile {color:@mutedText@;padding-left:12px;}
        QToolButton {background:transparent;border:0;}
        QToolButton:hover {background:@hover@;}
        QToolButton#backButton {border-radius:5px;margin-right:6px;}
        QToolButton#closeButton:hover {background:@closeHover@;}
    )"));
    titleBar->setStyleSheet(style);
}

void applyPlaybackControlsTheme(QWidget *panel) {
    static const auto style = themedStyle(QStringLiteral(R"(
        QWidget#controlsPanel {background:qlineargradient(x1:0,y1:0,x2:0,y2:1,
            stop:0 rgba(@shadeRgb@,2),stop:0.44 rgba(@shadeRgb@,110),stop:1 rgba(@shadeRgb@,182));}
        QLabel {color:@text@;background:transparent;}
        QLabel#currentTime,QLabel#totalTime {font-weight:600;}
        QLabel#timeSeparator {color:@mutedText@;}
        QLabel#notice {color:@notice@;}
        QToolButton,QComboBox {color:@text@;background:rgba(@windowRgb@,120);border:1px solid transparent;border-radius:12px;min-height:34px;}
        QToolButton {min-width:34px;padding:0;}
        QToolButton:hover,QToolButton:checked,QComboBox:hover {background:rgba(@overlayHoverRgb@,148);}
        QToolButton:pressed {background:rgba(@overlayPressedRgb@,166);}
        QToolButton:disabled,QComboBox:disabled {background:rgba(@windowRgb@,78);color:@disabledText@;}
        QToolButton::menu-indicator {image:none;width:0;}
        /* 左侧留白与右侧箭头占用的宽度相同。 */
        QComboBox {padding:0 0 0 24px;min-width:42px;}
        QComboBox::drop-down {subcontrol-origin:padding;subcontrol-position:top right;width:24px;border:0;background:transparent;}
        QComboBox::down-arrow {image:url("@chevron@");width:11px;height:7px;}
        QWidget#rightActions {background:rgba(@windowRgb@,132);border:1px solid transparent;border-radius:18px;}
        QWidget#rightActions QToolButton,QWidget#rightActions QComboBox {background:transparent;border:0;border-radius:14px;}
        QWidget#rightActions QToolButton:hover,QWidget#rightActions QComboBox:hover {background:rgba(@overlayHighlightRgb@,37);}
        QWidget#rightActions QToolButton:checked,QWidget#rightActions QToolButton:pressed {background:rgba(@overlayHighlightRgb@,66);}
        QWidget#rightActions QToolButton:disabled,QWidget#rightActions QComboBox:disabled {background:transparent;color:@disabledText@;}
        QSlider#volume::groove:horizontal {height:3px;background:rgba(@progressRgb@,104);border-radius:1px;}
        QSlider#volume::sub-page:horizontal {background:@progress@;border-radius:1px;}
        QSlider#volume::handle:horizontal {width:9px;margin:-3px 0;background:@heading@;border-radius:4px;}
    )"));
    panel->setStyleSheet(style);
}

void applyTimelinePreviewTheme(QWidget *preview) {
    static const auto style = themedStyle(QStringLiteral(R"(
        timelinePreviewWidget {background:rgba(@windowRgb@,232);border:1px solid rgba(@overlayLineRgb@,65);
                               border-radius:8px;}
        QLabel#timestamp {color:@heading@;padding:0 5px;font-size:14px;font-weight:600;}
        QLabel#thumbnail {background:@window@;}
    )"));
    preview->setStyleSheet(style);
}

void applyPlaybackInfoTheme(QWidget *panel) {
    static const auto style = themedStyle(QStringLiteral(R"(
        QFrame#infoPanel {background:rgba(@windowRgb@,115);border:1px solid rgba(@overlayLineRgb@,85);border-radius:8px;}
        QLabel {background:transparent;color:@text@;}
        QLabel#heading {color:@heading@;font-weight:700;}
    )"));
    panel->setStyleSheet(style);
}

QIcon playerThemeIcon(const QString &normalPath, const QString &checkedPath) {
    static QHash<QPair<QString, QString>, QIcon> icons;
    const auto key = qMakePair(normalPath, checkedPath);
    const auto cached = icons.constFind(key);
    if (cached != icons.cend()) return *cached;

    const auto &color = playerThemePalette().icon;
    QIcon icon(coloredSvgPath(normalPath, color));
    if (!checkedPath.isEmpty())
        icon.addFile(coloredSvgPath(checkedPath, color), QSize(), QIcon::Normal, QIcon::On);
    icons.insert(key, icon);
    return icon;
}

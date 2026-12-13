#pragma once

#include <QColor>

class QIcon;
class QWidget;

/// NewWYPlayer 界面样式与自绘控件共用的颜色。
struct playerPalette {
    QColor window;
    QColor surface;
    QColor titleBar;
    QColor text;
    QColor heading;
    QColor mutedText;
    QColor disabledText;
    QColor icon;
    QColor line;
    QColor titleLine;
    QColor focus;
    QColor actionLine;
    QColor hover;
    QColor closeHover;
    QColor shade;
    QColor overlayHover;
    QColor overlayPressed;
    QColor overlayHighlight;
    QColor overlayLine;
    QColor progress;
    QColor notice;
    QColor captionText;
    QColor captionOutline;
};

/// 供首页封面、进度条和字幕绘制读取当前配色。
const playerPalette &playerThemePalette();

/// 将公共样式应用到主窗口及其对话框。
void applyPlayerTheme(QWidget *window);
/// 设置标题栏、标题文字和窗口按钮的样式。
void applyTitleBarTheme(QWidget *titleBar);
/// 设置透明控制栏及其按钮和滑块的样式。
void applyPlaybackControlsTheme(QWidget *panel);
/// 设置进度条悬停时间的圆角背景和文字。
void applyTimelinePreviewTheme(QWidget *preview);
/// 设置透明播放信息卡片的样式。
void applyPlaybackInfoTheme(QWidget *panel);
/// 从 SVG 轮廓生成主题图标，可另外指定选中时的轮廓。
QIcon playerThemeIcon(const QString &normalPath, const QString &checkedPath = {});

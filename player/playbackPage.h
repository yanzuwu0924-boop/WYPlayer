#pragma once
#include <QWidget>
class videoScreen;
class timelineSlider;
class QPushButton;
class QLabel;
class QSlider;
class QGridLayout;

/// 播放页面的控件引用；所有控件的所有权归页面及其子控件。
struct playbackWidgets {
    QPushButton *pause, *stop, *speed, *aspect, *settings, *fullscreen, *subtitles;
    timelineSlider *timeline;
    QLabel *time, *status;
    QSlider *volume;
    QWidget *panel, *transport;
};

/// 使用 Qt 布局管理视频区域和控制栏，不直接操作原生窗口。
class playbackPage final : public QWidget {
  public:
    /// 创建视频宿主和完整控制栏，播放行为由外部信号连接提供。
    explicit playbackPage(QWidget *parent = nullptr);
    /// 返回用于绑定播放操作的控件引用。
    const playbackWidgets &widgets() const;
    /// 返回独立管理渲染表面的宿主。
    videoScreen *screen() const;
    /// 在底部布局与覆盖布局之间切换，保持同一父控件和视频窗口。
    void setFullscreen(bool fullscreen);
    /// 通过 Qt 显示并提升控制栏。
    void revealControls();

  private:
    videoScreen *mScreen;
    playbackWidgets mWidgets;
    QGridLayout *mLayout;
};

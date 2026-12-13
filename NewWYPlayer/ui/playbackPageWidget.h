#pragma once

#include <QMenu>
#include <QSet>
#include <QTimer>
#include <QWidget>
#include <QScopedPointer>

class QSettings;
class playbackSession;
namespace Ui { class playbackPageWidget; }

/// 承载画面、右键菜单和叠加控件，并管理播放控制栏显隐。
class playbackPageWidget final : public QWidget {
    Q_OBJECT
public:
    /// 加载叠加布局，连接播放控制栏和画面手势。
    explicit playbackPageWidget(QWidget *parent = nullptr);
    /// 释放页面的界面描述。
    ~playbackPageWidget() override;
    /// 在播放页显示提示，空字符串会清除提示。
    void setNotice(const QString &message);
    /// 恢复控制栏与右键菜单的偏好。
    void restorePreferences(QSettings &settings);
    /// 同步全屏状态并重置控制栏的隐藏计时。
    void setFullscreen(bool fullscreen);
    /// 设置窗口打开时保持控制栏可见。
    void setSettingsVisible(bool visible);
    /// 关闭弹出菜单并停止全屏控制栏计时。
    void stopInteraction();
    /// 处理快捷键触发的暂停与继续。
    void togglePause();

    /// 将此页面的输入和显示绑定到所属会话。
    void bindSession(playbackSession &session);
    /// 使用核心采样值更新面板。
    void updateProgress(qint64 position, double fps, double mibPerSecond);

signals:
    /// 用户请求进出全屏。
    void fullscreenRequested();

protected:
    /// 在页面尺寸或布局变化后更新视频和字幕的可用区域。
    bool event(QEvent *event) override;
    /// 在窗口拖动时交付视频与字幕更新，并在播放区检测鼠标活动。
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    /// 根据媒体显示比例和铺满选项调整视频区域。
    void fitVideo();
    /// 为文字字幕留出控制区，显隐控制栏时保持字幕位置。
    void updateSubtitleInset(int pictureHeight);
    /// 文本沿用底部区域，PGS 轨使用整个视频画布定位图块。
    void setSubtitleBitmapMode(bool enabled);
    QSet<int> mBitmapSubtitleTracks;
    bool mBitmapSubtitleMode = false;
    int mSubtitleBottomMargin = 0;
    double mAspect = 0;
    bool mFill = false;
    /// 显示控制栏和指针，并按当前窗口状态重新计时。
    void revealControls();
    /// 播放中按窗口模式重启控制栏隐藏计时。
    void restartControlsTimer();
    /// 检查暂停、弹窗、拖动和鼠标位置后收起控制栏。
    void hideInactiveControls();

    QScopedPointer<Ui::playbackPageWidget> mUi;
    QTimer mControlsTimer;
    bool mPlaybackStarted = false;
    bool mHandlingGeometry = false;
    bool mFullscreen = false;
    bool mSettingsVisible = false;
    QMenu mPlaybackOptionsMenu;
};

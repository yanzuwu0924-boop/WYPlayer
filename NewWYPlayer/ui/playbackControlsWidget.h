#pragma once

#include "audioTrackInfo.h"
#include "subtitleTrackInfo.h"

#include <QWidget>
#include <QPointer>
#include <QScopedPointer>
#include <QList>

class timelinePreviewWidget;
class QSettings;
namespace Ui { class playbackControlsWidget; }

/// 管理播放控制栏，转发暂停和全屏操作。
class playbackControlsWidget final : public QWidget {
    Q_OBJECT
public:
    /// 加载进度条和控制栏。
    explicit playbackControlsWidget(QWidget *parent = nullptr);
    /// 释放界面描述。
    ~playbackControlsWidget() override;
    /// 根据全屏状态更新按钮图标和提示。
    void setFullscreen(bool fullscreen);
    /// 显示或收起控制栏上的提示。
    void setNotice(const QString &message);
    /// 恢复并保存控制栏偏好。
    void restorePreferences(QSettings &settings);
    /// 全速播放时关闭倍速选择。
    void setFullSpeed(bool enabled);
    /// 切换暂停状态，供按钮及键盘快捷键共用。
    void togglePause();
    /// 返回控件当前是否显示暂停状态。
    bool isPaused() const;
    /// 返回当前是否在拖动进度或音量滑块。
    bool isAdjusting() const;
    /// 判断鼠标是否位于可见的控制栏区域内。
    bool isPointerOver() const;

    /// 绑定播放页上的时间浮层，使提示可以显示在控制栏上方。
    void setTimelinePreview(timelinePreviewWidget *preview);
    /// 应用本次媒体的时长和定位能力。
    void setTimeline(qint64 duration, bool seekable);
    /// 根据已呈现帧更新进度，拖动时由用户控制。
    void setPosition(qint64 position);
    /// 将毫秒位置格式化为播放界面使用的时间文本。
    static QString timeText(qint64 milliseconds);
    /// 列出内封字幕的格式和支持状态，并显示当前选择。
    void setSubtitleTracks(const QList<subtitleTrackInfo> &tracks, int selectedTrack);
    /// 显示内封音轨、格式和当前选择。
    void setAudioTracks(const QList<audioTrackInfo> &tracks, int selectedTrack);
    /// 让选轨菜单反映会话实际采用的音轨，包括切换失败后的状态。
    void setSelectedAudioTrack(int streamIndex);
    /// 关闭打开的音轨或字幕菜单。
    void closeTrackMenus();

signals:
    /// 以毫秒为单位提交用户选定的位置。
    void seekRequested(qint64 position);
    /// 通知核心进度拖动开始或结束。
    void scrubbingChanged(bool active);
    /// 输出音量发生变化。
    void volumeChanged(int percent);
    /// 常速播放倍率发生变化。
    void rateChanged(double rate);
    /// 用户切换画面铺满选项。
    void fillChanged(bool fill);
    /// 用户点击全屏按钮。
    void fullscreenRequested();
    /// 暂停状态改变，需要刷新全屏控制栏。
    void pauseToggled(bool paused);
    /// 鼠标离开透明控制层，可重新开始隐藏计时。
    void pointerLeft();
    /// 用户选择内封字幕轨，负数代表关闭。
    void subtitleTrackSelected(int streamIndex);
    /// 提交用户选中的音轨流索引。
    void audioTrackSelected(int streamIndex);

protected:
    /// 离开整个控制栏后重新开始自动隐藏计时。
    void leaveEvent(QEvent *event) override;
    /// 为进度条提供时间提示。
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    /// 更新播放与暂停按钮的图标和说明。
    void updatePauseButton(bool paused);
    /// 将预览时间居中放在鼠标上方，并限制在控制栏左右边界内。
    void showTimelinePreview(qreal x);

    QScopedPointer<Ui::playbackControlsWidget> mUi;
    QPointer<timelinePreviewWidget> mPreview;
    qint64 mDuration = 0;
    int mVolumeBeforeMute = 70;
};

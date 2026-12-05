#pragma once

#include <QWidget>
#include <memory>

namespace Ui { class playbackControlsWidget; }

/// 显示固定的播放控件样例，并对外报告布局选项和全屏操作。
class playbackControlsWidget final : public QWidget {
    Q_OBJECT
public:
    /// 加载进度条和控制栏。
    explicit playbackControlsWidget(QWidget *parent = nullptr);
    /// 释放界面描述。
    ~playbackControlsWidget() override;
    /// 根据全屏状态更新按钮文字。
    void setFullscreen(bool fullscreen);

signals:
    /// 用户打开或关闭布局选项。
    void settingsToggled(bool visible);
    /// 用户点击全屏按钮。
    void fullscreenRequested();

private:
    std::unique_ptr<Ui::playbackControlsWidget> mUi;
};

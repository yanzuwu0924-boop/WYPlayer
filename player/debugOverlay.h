#pragma once
#include <QLabel>

/// 在原生视频窗口上方显示可穿透鼠标的半透明播放统计，不参与视频布局。
class debugOverlay final : public QLabel {
public:
    /// 创建由播放器拥有的无焦点浮层，并配置文字和透明窗口属性。
    explicit debugOverlay(QWidget *owner);
protected:
    /// 先绘制半透明圆角背景，再绘制统计文字。
    void paintEvent(QPaintEvent *event) override;
};

#pragma once

#include <QSlider>

/// 支持点击跳转和连续拖动的播放进度滑块。
class timelineSlider final : public QSlider {
public:
    /// 创建水平进度滑块并初始化时间映射范围。
    timelineSlider();

protected:
    /// 接受左键并从点击位置开始定位。
    void mousePressEvent(QMouseEvent *e) override;
    /// 拖动过程中连续更新滑块位置。
    void mouseMoveEvent(QMouseEvent *e) override;
    /// 提交松开位置并结束拖动。
    void mouseReleaseEvent(QMouseEvent *e) override;

private:
    /// 根据鼠标横坐标和抓取偏移更新滑块位置。
    void moveTo(int mouseX);
    int mGrabOffset = 0;
};

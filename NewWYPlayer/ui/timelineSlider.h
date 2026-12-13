#pragma once

#include <QSlider>

/// 支持点击跳转和连续拖动的播放进度滑块。
class timelineSlider final : public QSlider {
public:
    /// 创建水平进度滑块并初始化时间映射范围。
    explicit timelineSlider(QWidget *parent = nullptr);
    /// 返回给定横坐标所对应的进度，供时间提示使用。
    int valueAt(qreal x) const;

protected:
    /// 在视频上绘制细轨道、已播放部分和悬停滑块。
    void paintEvent(QPaintEvent *event) override;
    /// 进入或离开轨道时更新悬停外观。
    bool event(QEvent *event) override;
    /// 接受左键并从点击位置开始定位。
    void mousePressEvent(QMouseEvent *e) override;
    /// 拖动过程中连续更新滑块位置。
    void mouseMoveEvent(QMouseEvent *e) override;
    /// 提交松开位置并结束拖动。
    void mouseReleaseEvent(QMouseEvent *e) override;

private:
    /// 根据鼠标横坐标和抓取偏移更新滑块位置。
    void moveTo(qreal mouseX);
    /// 计算给定进度的滑块中心横坐标。
    qreal handleX(int position) const;
    qreal mGrabOffset = 0;
    bool mHover = false;
};

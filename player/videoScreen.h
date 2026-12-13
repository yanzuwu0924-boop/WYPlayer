#pragma once

#include <QPointer>
#include <QWidget>

class QWindow;

/// 承载原生渲染窗口，并按视频显示比例调整画面区域。
class videoScreen final : public QWidget {
public:
    /// 初始化视频区域的背景和最小尺寸。
    videoScreen();
    /// 创建原生渲染窗口，按需配置 OpenGL 表面。
    QWindow *open(bool useOpenGl);
    /// 设置视频显示比例并立即重新布局。
    void setAspect(double value);
    /// 切换全屏视频布局，使屏幕大小的 OpenGL 表面可以与控制栏合成。
    void setFullscreenVideo(bool fullscreen);
    /// 设置是否拉伸画面以铺满当前播放区域，关闭时保持视频显示比例。
    void setFillVideoArea(bool enabled);
    /// 同步设置容器与原生视频窗口的鼠标可见性。
    void hidePointer(bool hidden);
    /// 销毁当前视频容器及其原生渲染窗口。
    void clear();
    /// 返回原生视频画面在屏幕上的逻辑矩形，供独立字幕层定位。
    QRect videoRect() const;

protected:
    /// 随容器尺寸变化重新布局视频窗口。
    void resizeEvent(QResizeEvent *) override;

private:
    /// 在可用区域内按显示比例缩放并居中画面。
    void fit();
    QWidget *mContainer = nullptr;
    QPointer<QWindow> mSurface;
    double mAspect = 16.0 / 9.0;
    bool mFullscreen = false;
    bool mFillVideoArea = false;
};

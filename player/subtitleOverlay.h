#pragma once
#include "subtitleChannel.h"
#include <QWindow>
#include <thread>

class QWidget;

/// GUI 线程管理透明原生字幕窗口，独立工作线程拥有排版器及专属 OpenGL 上下文。
class subtitleOverlay final : public QWindow {
    Q_OBJECT
public:
    /// 创建与视频上下文无共享关系的透明窗口和字幕工作线程。
    subtitleOverlay(QWidget *owner, std::shared_ptr<subtitleChannel> channel);
    /// 先停止并等待工作线程，再销毁原生窗口，防止访问失效的绘制表面。
    ~subtitleOverlay() override;
    /// 在 GUI 线程同步实际视频区域、DPI 和可见性；不占视频布局空间。
    void synchronize(QRect videoRect, bool visible);
    /// 返回最近一次提交是否包含可见字形，供诊断和测试使用。
    bool hasContent() const;
signals:
    /// 通知字幕独立模块失败；视频播放不受影响。
    void unavailable(QString reason);
protected:
    /// 暴露或屏幕变化后请求重绘，避免系统清除初次提交的窗口内容。
    bool event(QEvent *event) override;
private:
    /// 在同一工作线程内创建、使用和释放字体、解码器及 OpenGL 资源。
    void run();
    std::shared_ptr<subtitleChannel> mChannel;
    QSize mPixelSize;
    bool mDrawable = false;
    quint64 mRepaintSerial = 0;
    std::atomic<bool> mHasContent{false};
    std::thread mThread;
};

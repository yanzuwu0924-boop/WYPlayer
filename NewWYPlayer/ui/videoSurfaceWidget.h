#pragma once
#include "videoFrameAdapter.h"
#include <QPointer>
#include <QRhiWidget>

class playbackSession;
class d3d11VideoProcessor;

/// 由 Qt 合成视频和上层 QWidget，保留已提交帧供暂停和缩放重绘。
class videoSurfaceWidget final : public QRhiWidget {
    Q_OBJECT
public:
    /// 指定 D3D11 后端，在 Qt 提交成功后通知调度线程。
    explicit videoSurfaceWidget(QWidget *parent = nullptr);
    /// 释放视频处理器持有的目标视图。
    ~videoSurfaceWidget() override;
    /// 在窗口显示前绑定本次播放，按需请求一次刷新。
    void bindSession(playbackSession &session);
signals:
    /// 用户双击视频区域，请求切换全屏。
    void fullscreenRequested();
protected:
    /// 获取 Qt 图形设备，初始化处理器并启动调度。
    void initialize(QRhiCommandBuffer *cb) override;
    /// 将硬件帧直接写入 Qt 离屏目标。
    void render(QRhiCommandBuffer *cb) override;
    /// 释放 Qt 绘制目标的引用。
    void releaseResources() override;
    /// 隐藏时解除提交等待，保持音频可继续播放。
    void hideEvent(QHideEvent *event) override;
    /// 恢复窗口后显示最新画面。
    void showEvent(QShowEvent *event) override;
    /// 将左键双击转换成全屏请求。
    void mouseDoubleClickEvent(QMouseEvent *event) override;
private:
    /// 按新帧位深切换离屏格式，合并请求。
    void scheduleFrame();
    /// 向会话报告错误并停止提交。
    void fail(const QString &message);
    QPointer<playbackSession> mSession;
    QScopedPointer<d3d11VideoProcessor> mProcessor;
    void *mDevice = nullptr;
    videoFrame mCurrent;
    quint64 mDrawnTicket = 0;
    bool mNewTarget = true;
    bool mFailed = false;
};

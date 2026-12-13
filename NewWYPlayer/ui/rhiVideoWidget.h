#pragma once
#include "videoFrameAdapter.h"
#include <QPointer>
#include <QRhiWidget>

class playbackSession;
class videoRenderer;

/// 由 Qt 合成视频和上层 QWidget，保留已提交帧供暂停和缩放重绘。
class rhiVideoWidget final : public QRhiWidget {
    Q_OBJECT
public:
    /// 在 Qt 提交成功后通知调度线程。
    explicit rhiVideoWidget(QWidget *parent = nullptr);
    /// 释放视频处理器持有的目标视图。
    ~rhiVideoWidget() override;
    /// 在窗口显示前绑定本次播放，按需请求一次刷新。
    void bindSession(playbackSession &session);
    /// 取出本次刷新对应的视频帧并请求 Qt 合成。
    void scheduleFrame();
protected:
    /// 获取 Qt 图形设备，初始化处理器并启动调度。
    void initialize(QRhiCommandBuffer *cb) override;
    /// 将视频帧绘制到 Qt 离屏目标。
    void render(QRhiCommandBuffer *cb) override;
    /// 释放 Qt 绘制目标的引用。
    void releaseResources() override;
    /// 恢复窗口后显示最新画面。
    void showEvent(QShowEvent *event) override;
private:
    /// 向会话报告错误并停止提交。
    void fail(const QString &message);
    QPointer<playbackSession> mSession;
    QScopedPointer<videoRenderer> mProcessor;
    bool mD3d12 = false;
    void *mDevice = nullptr;
    videoFrame mCurrent;
    quint64 mDrawnTicket = 0;
    bool mNewTarget = true;
    bool mFailed = false;
};

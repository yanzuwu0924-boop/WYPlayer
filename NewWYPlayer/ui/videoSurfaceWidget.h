#pragma once
#include <QPointer>
#include <QWidget>

class playbackSession;

/// 视频显示容器，每个会话只加载一种显示表单，统一处理窗口可见性和鼠标交互。
class videoSurfaceWidget final : public QWidget {
    Q_OBJECT
public:
    /// 创建尚未选择显示方式的容器。
    explicit videoSurfaceWidget(QWidget *parent = nullptr);
    /// 在播放窗口首次显示前加载对应表单并连接帧刷新。
    void bindSession(playbackSession &session);
signals:
    /// 用户双击画面，请求切换全屏。
    void fullscreenRequested();
protected:
    /// 隐藏时解除提交等待，保持音频可继续播放。
    void hideEvent(QHideEvent *event) override;
    /// 恢复时显示最新帧，纯软件播放首次显示即可启动。
    void showEvent(QShowEvent *event) override;
    /// 将左键双击转换成全屏请求。
    void mouseDoubleClickEvent(QMouseEvent *event) override;
private:
    QPointer<playbackSession> mSession;
};

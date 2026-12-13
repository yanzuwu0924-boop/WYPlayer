#pragma once
#include "videoFrameAdapter.h"
#include <QPointer>
#include <QWidget>

class playbackSession;

/// 将调度线程准备的 RGB 画面绘制到普通 QWidget，暂停时保留当前画面。
class painterVideoWidget final : public QWidget {
    Q_OBJECT
public:
    /// 创建不需要图形设备的绘制区域。
    explicit painterVideoWidget(QWidget *parent = nullptr);
    /// 记录本次播放会话，供取帧和确认绘制使用。
    void bindSession(playbackSession &session);
    /// 接收共享图像并请求一次界面刷新。
    void scheduleFrame();
protected:
    /// 在尺寸或屏幕缩放比例变化时同步实际绘制尺寸。
    bool event(QEvent *event) override;
    /// 绘制当前图像，仅对本次新帧发送一次绘制回执。
    void paintEvent(QPaintEvent *event) override;
private:
    QPointer<playbackSession> mSession;
    videoFrame mCurrent;
};

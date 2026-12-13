#pragma once
#include "videoFrameAdapter.h"
#include <QObject>
#include <QMutex>
#include <QWaitCondition>

/// 单个待提交帧的交接点。调度线程等待提交，界面线程始终不等待帧。
class videoFrameExchange final : public QObject {
    Q_OBJECT
public:
    enum class result { submitted, hidden, cancelled };
    /// 发布已适配的帧，直至 Qt 确认、窗口最小化、定位或停止。
    result publish(videoFrame frame);
    /// 在界面线程取得待绘制资源，合并同一时刻的刷新请求。
    videoFrame pending();
    /// 仅确认本次实际绘制对应的帧，忽略普通控件重绘。
    void acknowledge(quint64 ticket);
    /// 绘制前排除定位或停止之前的待提交帧。
    bool isCurrent(quint64 generation);
    /// 定位后拒绝旧代次的资源和提交回执。
    void invalidate(quint64 generation);
    /// 最小化期间不阻塞音频时钟，仅保留最后一帧供恢复。
    void setHidden(bool hidden);
    /// 取消等待并拒绝新帧。
    void stop();
signals:
    /// 仅在尚无排队通知时请求界面更新，不跨线程传递帧。
    void refreshRequested();
private:
    /// 在锁内合并刷新请求，连接必须使用队列方式。
    void notify();
    QMutex mMutex;
    QWaitCondition mChanged;
    videoFrame mPending;
    quint64 mNextTicket = 0;
    quint64 mSubmitted = 0;
    quint64 mGeneration = 0;
    bool mQueued = false;
    bool mHidden = false;
    bool mStopped = false;
};

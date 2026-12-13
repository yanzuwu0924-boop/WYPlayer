#pragma once
#include "mediaResources.h"
#include <QQueue>
#include <QPair>
#include <QSharedPointer>
#include <QString>
#include <cstdint>
#include <QAtomicInteger>
#include <QDeadlineTimer>
#include <QMutex>
#include <QWaitCondition>
#include <QtGlobal>

/// 在生产者和消费者共用的会话锁下保存最多三个待显示的帧引用。
class videoFrameQueue {
public:
    static constexpr int capacity = 3;
    /// 绑定会话控制信号，生产者和消费者在同一把锁上被唤醒。
    videoFrameQueue(QMutex &mutex, QWaitCondition &wake, const QAtomicInt &stopped,
                    const QAtomicInteger<qint64> &pendingSeek, const QAtomicInteger<uint64_t> &generation);
    /// 等待下一帧、会话命令或截止时间，返回 FFmpeg 的 EOF 或 EAGAIN 状态。
    int receive(AVFrame &target, const QAtomicInt &refreshRequested,
                QDeadlineTimer deadline);
    /// 生产者在持锁时发布流末尾或定位后的恢复状态。
    void setEnded(bool ended);
    /// 在持锁时判断解码器是否已排空。
    bool ended() const;
    /// 将生产线程的异常交付给消费者和等待定位的会话。
    void setError(const QString &error);
    /// 在持锁时判断是否有待报告的错误。
    bool hasError() const;
    /// 在持锁时检查生产者是否已失败。
    void checkError() const;
    /// 在持锁时判断生产者是否需要等待空位。
    bool full() const;
    /// 判断是否有可消费的帧。
    bool empty() const;
    /// 持锁查看下一帧的显示时间戳，无帧或时间未知时返回 AV_NOPTS_VALUE。
    int64_t nextTimestamp() const;
    /// 将带定位序号的帧交给消费者。
    void push(const QSharedPointer<AVFrame> &frame, uint64_t generation);
    /// 丢弃过期帧，将下一帧引用转入空目标。
    bool take(AVFrame &target, uint64_t generation);
    /// 释放所有待消费帧。
    void clear();
private:
    QMutex &mMutex;
    QWaitCondition &mWake;
    const QAtomicInt &mStopped;
    const QAtomicInteger<qint64> &mPendingSeek;
    const QAtomicInteger<uint64_t> &mGeneration;
    bool mEnded = false;
    QString mError;
    QQueue<QPair<QSharedPointer<AVFrame>, uint64_t>> mFrames;
};

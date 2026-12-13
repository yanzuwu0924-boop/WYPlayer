#pragma once
#include "mediaResources.h"
#include <QtGlobal>
#include <QAtomicInteger>
#include <QWaitCondition>
#include "videoFrameQueue.h"
#include <QMutex>
#include <QThread>
#include <QScopedPointer>

/// 在独立生产线程解码视频，用最多三帧的引用队列交付软件帧或硬件帧。
class videoDecoder final {
public:
    /// 接管已打开解码器的后续调用，使用会话控制信号唤醒队列等待。
    videoDecoder(AVFormatContext &input, AVCodecContext &codec, int streamIndex,
                      QMutex &mutex, QWaitCondition &wake,
                      const QAtomicInt &stopped, const QAtomicInteger<qint64> &pendingSeek,
                      videoFrameQueue &frames);
    /// 取消生产、唤醒队列并等待线程退出，释放队列中的帧引用。
    ~videoDecoder();
    /// 清空旧队列并在生产线程执行定位，等待结果或更新的控制请求。
    int seek(int64_t timestamp, uint64_t generation);

private:
    /// 执行解码循环并将异常传递给消费者。
    void run();
    /// 处理定位命令、数据包读取和解码器末尾排空。
    void decode();
    /// 接收当前可用输出帧并等待队列空位。
    void receiveDecoded();
    /// 检查停止、析构取消或新定位命令。
    bool interrupted() const;
    /// 执行并确认一次定位命令。
    void performSeek();

    AVFormatContext &mInput;
    AVCodecContext &mCodec;
    int mStreamIndex;
    QMutex &mMutex;
    QWaitCondition &mWake;
    const QAtomicInt &mStopped;
    const QAtomicInteger<qint64> &mPendingSeek;
    videoFrameQueue &mFrames;
    mediaResources mBuffers;
    QAtomicInt mAbort{false};
    AVIOInterruptCB mOriginalInterrupt{};
    bool mSeekRequested{};
    int64_t mSeekTimestamp{};
    uint64_t mRequestedGeneration{}, mActiveGeneration{}, mCompletedGeneration{};
    int mSeekResult{};
    QScopedPointer<QThread> mThread;
};

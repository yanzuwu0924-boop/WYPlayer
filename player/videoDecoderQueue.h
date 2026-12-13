#pragma once
#include "mediaResources.h"
#include <QtGlobal>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>

/// 在独立生产线程解码视频，用最多三帧的引用队列交付软件帧或硬件帧。
class videoDecoderQueue final {
public:
    /// 待消费帧的最大数量，解码器内部参考帧和在途渲染引用另行管理。
    static constexpr int maxQueuedFrames = 3;
    /// 接管已打开解码器的后续调用，使用会话控制信号唤醒队列等待。
    videoDecoderQueue(AVFormatContext &input, AVCodecContext &codec, int streamIndex,
                      std::mutex &mutex, std::condition_variable &wake,
                      const std::atomic<bool> &stopped, const std::atomic<qint64> &pendingSeek,
                      const std::atomic<uint64_t> &generation, std::function<void(AVFrame &)> prepare,
                      std::function<void(const AVPacket &)> dispatch = {});
    /// 取消生产、唤醒队列并等待线程退出，释放队列中的帧引用。
    ~videoDecoderQueue();
    /// 将下一帧的引用转入空目标，返回 EAGAIN、EOF 或解码异常。
    int receive(AVFrame &target);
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
    std::mutex &mMutex;
    std::condition_variable &mWake;
    const std::atomic<bool> &mStopped;
    const std::atomic<qint64> &mPendingSeek;
    const std::atomic<uint64_t> &mGeneration;
    std::function<void(AVFrame &)> mPrepare;
    std::function<void(const AVPacket &)> mDispatch;
    mediaResources mBuffers;
    std::deque<std::pair<std::shared_ptr<AVFrame>, uint64_t>> mFrames;
    std::exception_ptr mError;
    std::atomic<bool> mAbort{false};
    AVIOInterruptCB mOriginalInterrupt{};
    bool mEnded{}, mSeekRequested{};
    int64_t mSeekTimestamp{};
    uint64_t mRequestedGeneration{}, mActiveGeneration{}, mCompletedGeneration{};
    int mSeekResult{};
    std::thread mThread;
};

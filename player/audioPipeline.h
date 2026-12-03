#pragma once
#include "audio.h"
#include <condition_variable>
#include <exception>
#include <mutex>
#include <thread>

/// 为独立音频生产线程传递控制命令和时钟快照，供所有原生播放后端共用。
class audioPipeline final {
public:
    /// 指定独立音频生产线程共用的读取计数器。
    explicit audioPipeline(std::atomic<quint64> &bytesRead);
    /// 中断输入并等待音频线程释放解码器和 SDL 设备。
    ~audioPipeline();
    /// 在所属线程打开音轨，提交后立即返回。
    void open(const QString &path, int streamIndex, int videoIndex, AVIOInterruptCB interrupt);
    /// 提交新的定位和倍速，旧时钟立即失效。
    void seek(qint64 absoluteMs, double speed = 1.0);
    /// 提交暂停状态，不在调用线程操作音频解码器。
    void pause(bool paused);
    /// 更新目标音量。
    void setVolume(int percent);
    /// 检查生产线程异常；PCM 由生产线程自主补充。
    void fill();
    /// 返回最近发布的音频媒体时钟。
    qint64 clockMs() const;
    /// 返回音频是否已排空，初始化或定位期间返回否。
    bool finished() const;
    /// 返回当前定位和倍速对应的 PCM 是否已经准备好。
    bool ready() const;
private:
    /// 独占音轨资源，处理命令、补充 PCM 并发布时钟。
    void run();
    /// 响应会话停止及本对象析构时的输入中断。
    static int interrupt(void *self);
    std::atomic<quint64> &mBytesRead;
    QString mPath;
    int mStreamIndex{}, mVideoIndex{};
    AVIOInterruptCB mInterrupt{};
    std::atomic<bool> mAbort{false}, mReady{false}, mDone{false};
    std::atomic<qint64> mClock{0};
    std::mutex mMutex;
    std::condition_variable mWake;
    bool mPaused{true};
    int mVolume{100};
    qint64 mTarget{};
    double mSpeed{1.0};
    uint64_t mSerial{};
    std::exception_ptr mError;
    std::thread mThread;
};

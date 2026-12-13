#pragma once
#include "renderer.h"
#include <QThread>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <memory>
class subtitleChannel;

/// 管理播放会话，由本线程消费解码帧，独立生产线程处理视频与音频。
class playbackSession final : public QThread {
    Q_OBJECT
public:
    /// 保存媒体路径、解码后端、输出窗口、播放模式及可选续播位置。
    playbackSession(QString path, decoderBackend backend, QWindow *window, bool fullSpeed, qint64 startPositionMs = 0);
    /// 切换按时钟播放与解码后立即呈现的模式。
    void setFullSpeed(bool enabled);
    /// 设置常速模式下的播放倍速，范围为 0.5 至 2.0。
    void setPlaybackRate(double rate);
    /// 切换暂停状态并唤醒播放线程。
    void setPaused(bool paused);
    /// 设置输出音量百分比。
    void setVolume(int percent);
    /// 通知播放线程进度滑块是否正在拖动。
    void setScrubbing(bool active);
    /// 提交以毫秒为单位的目标位置并唤醒播放线程。
    void seekTo(qint64 milliseconds);
    /// 返回当前播放位置，单位为毫秒。
    qint64 positionMs() const;
    /// 返回本次会话已呈现的帧数。
    quint64 presentedFrames() const;
    /// 返回本次会话音视频输入累计读取的字节数。
    quint64 bytesRead() const;
    /// 判断是否已自然播完视频及音频尾部，用于清除断点记录。
    bool reachedEnd() const;
    /// 请求结束播放并唤醒等待中的线程。
    void stop();
    /// 在启动前接入独立字幕通道；字幕模块不参与视频纹理处理。
    void setSubtitleChannel(std::shared_ptr<subtitleChannel> channel);
signals:
    /// 内封字幕元数据已复制到字幕通道，可在界面建立选轨菜单。
    void subtitlesReady();
    /// 字幕元数据无法准备时单独报告，视频会话继续运行。
    void subtitlesUnavailable(QString reason);
    /// 报告音频无法播放的原因。
    void audioUnavailable(QString reason);
    /// 通知界面媒体时长及是否支持定位。
    void timelineReady(qint64 durationMs, bool seekable);
    /// 通知界面定位失败的原因。
    void seekFailed(QString message);
    /// 通知界面视频尺寸、显示比例和源色彩信息。
    void picture(int width, int height, double aspect, QString sourceColor);
    /// 报告本次播放的结束状态或错误。
    void result(QString message);
protected:
    /// 执行播放并将结束状态或异常发送给界面。
    void run() override;
private:
    /// 打开媒体和硬件设备，驱动音视频解码、定位和呈现。
    void play();
    QString mPath;
    decoderBackend mBackend;
    QWindow *mWindow;
    HWND mHandle;
    qint64 mStartPositionMs;
    std::atomic<bool> mReachedEnd{false};
    std::atomic<bool> mStopped{false};
    std::atomic<bool> mFullSpeed;
    std::atomic<double> mPlaybackRate{1.0};
    std::atomic<quint64> mPresented{0};
    std::atomic<quint64> mBytesRead{0};
    std::atomic<qint64> mPendingSeek{-1};
    std::atomic<uint64_t> mGeneration{0};
    std::atomic<qint64> mPositionMs{0};
    std::atomic<bool> mScrubbing{false};
    std::atomic<bool> mPaused{false};
    std::atomic<int> mVolume{100};
    std::mutex mMutex;
    std::condition_variable mWake;
    std::shared_ptr<subtitleChannel> mSubtitles;
};

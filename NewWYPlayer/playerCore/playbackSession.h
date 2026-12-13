#pragma once
#include "audioTrackInfo.h"
#include "subtitlePipeline.h"
#include "thumbnailReader.h"
#include "videoFrameExchange.h"
#include <QThread>
#include <QAtomicInteger>
#include <QWaitCondition>
#include <QMutex>

/// 管理播放会话，由本线程消费解码帧，独立生产线程处理视频与音频。
class playbackSession final : public QThread {
    Q_OBJECT
public:
    /// 保存媒体路径、解码后端、播放模式及可选续播位置。
    playbackSession(const QString &path, decoderBackend backend, bool fullSpeed, qint64 startPositionMs = 0);
    /// 非正常退出路径也须在释放会话成员前等工作线程结束。
    ~playbackSession() override;
    /// 切换按时钟播放与解码后立即呈现的模式。
    void setFullSpeed(bool enabled);
    /// 设置常速模式下的播放倍速，范围为 0.5 至 2.0。
    void setPlaybackRate(double rate);
    /// 显示控件就绪后启动调度，QPainter 路径无需图形设备。
    void startPlayback(void *device = nullptr, int framesInFlight = 0);
    /// 提供界面和调度线程之间的单帧交接点。
    videoFrameExchange &exchange();
    /// 返回仅服务于当前文件的进度条预览读取器。
    thumbnailReader &thumbnails();
    /// 报告界面渲染失败并中断后台等待。
    void renderFailed(const QString &error);
    /// 返回当前选择的解码后端。
    decoderBackend backend() const;
    /// 切换暂停状态并唤醒播放线程。
    void setPaused(bool paused);
    /// 设置输出音量百分比。
    void setVolume(int percent);
    /// 通知播放线程进度滑块是否正在拖动。
    void setScrubbing(bool active);
    /// 提交以毫秒为单位的目标位置并唤醒播放线程。
    void seekTo(qint64 milliseconds);
    /// 提交 QPainter 视频区域的物理像素尺寸，连续调整时仅保留最新值。
    void setPainterSize(QSize size);
    /// 请求在当前播放位置切换内封音轨，同时保留暂停和倍速状态。
    void selectAudioTrack(int streamIndex);
    /// 立即清除旧字幕，并请求后台读取新轨道。
    void selectSubtitleTrack(int streamIndex);
    /// 返回当前播放位置，单位为毫秒。
    qint64 positionMs() const;
    /// 返回本次会话已呈现的帧数。
    quint64 presentedFrames() const;
    /// 返回本次会话各个媒体输入累计读取的字节数。
    quint64 bytesRead() const;
    /// 判断是否已自然播完视频及音频尾部，用于清除断点记录。
    bool reachedEnd() const;
    /// 请求结束播放并唤醒等待中的线程。
    void stop();
signals:
    /// 提供可选音轨及初始选中的流索引。
    void audioTracksReady(QList<audioTrackInfo> tracks, int selectedTrack);
    /// 同步本会话选中的音轨，负数表示当前没有可用的音频输出。
    void audioTrackChanged(int streamIndex);
    /// 报告音频无法播放的原因。
    void audioUnavailable(QString reason);
    /// 通知界面媒体时长及是否支持定位。
    void timelineReady(qint64 durationMs, bool seekable);
    /// 通知界面定位失败的原因。
    void seekFailed(QString message);
    /// 提供内封字幕轨、支持状态和默认选中的轨道。
    void subtitleTracksReady(QList<subtitleTrackInfo> tracks, int selectedTrack);
    /// 在界面线程显示或清除当前台词。
    void subtitleTextChanged(QString text);
    /// 在界面线程显示或清除带透明度的 PGS 图块。
    void subtitleBitmapChanged(subtitleBitmapPtr bitmap);
    /// 报告字幕读取问题，视频继续播放。
    void subtitleUnavailable(QString message);
    /// 通知界面视频尺寸、显示比例和源色彩信息。
    void picture(int width, int height, double aspect, QString sourceColor);
    /// 第一帧已成功呈现，可以记录本次播放。
    void startedPlayback();
    /// 区分异常与正常结束，让界面仅针对失败弹窗。
    void result(QString message, bool failed);
protected:
    /// 执行播放并将结束状态或异常发送给界面。
    void run() override;
private:
    /// 线程安全地读取当前倍速。
    double playbackRate() const;
    /// 打开媒体和硬件设备，驱动音视频解码、定位和呈现。
    void play();
    /// 合并界面未处理的字幕更新，只交付最近一次呈现的状态。
    void queueSubtitle(subtitlePresentation subtitle, quint64 revision, uint64_t generation);
    /// 在界面线程更新发生变化的字幕内容。
    void publishSubtitle(const subtitlePresentation &subtitle);
    struct subtitleDelivery {
        subtitlePresentation content;
        quint64 revision = 0;
        uint64_t generation = 0;
    };
    QString mPath;
    decoderBackend mBackend;
    QSharedPointer<IUnknown> mDevice;
    bool mStarted = false;
    int mRetainedSurfaces = 0;
    videoFrameExchange mExchange;
    QString mRenderError;
    qint64 mStartPositionMs;
    QAtomicInt mReachedEnd{false};
    QAtomicInt mStopped{false};
    QAtomicInt mFullSpeed;
    double mPlaybackRate = 1.0;
    QAtomicInteger<quint64> mPresented{0};
    QAtomicInteger<quint64> mBytesRead{0};
    subtitlePipeline mSubtitles;
    thumbnailReader mThumbnails;
    QAtomicInteger<qint64> mPendingSeek{-1};
    QAtomicInteger<uint64_t> mGeneration{0};
    QAtomicInteger<qint64> mPositionMs{0};
    QAtomicInt mScrubbing{false};
    QAtomicInt mPresentationPending{0};
    QSize mPainterSize;
    int mRequestedAudioTrack = -1;
    QAtomicInt mPaused{false};
    QAtomicInteger<int> mVolume{100};
    mutable QMutex mMutex;
    QWaitCondition mWake;
    subtitleDelivery mPendingSubtitle;
    bool mSubtitleDeliveryQueued = false;
    subtitlePresentation mDisplayedSubtitle;
};

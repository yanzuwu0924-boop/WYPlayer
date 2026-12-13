#pragma once
#include <QByteArray>
#include <QList>
#include <QSize>
#include <QString>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <chrono>
extern "C" {
#include <libavformat/avformat.h>
}

/// 保存一条内封字幕的显示名称和独立解码参数，不持有解复用器。
struct subtitleTrack {
    int index = -1;
    QString label;
    bool supported = false, preferred = false;
    AVRational timeBase{1, 1000};
    std::shared_ptr<AVCodecParameters> parameters;
};

/// 保存媒体中的字幕轨和字体附件，跨线程只读。
struct subtitleSource {
    QList<subtitleTrack> tracks;
    QList<std::pair<QByteArray, QByteArray>> fonts;
    QSize videoSize;
};

/// 在播放内核和独立字幕层之间传递字幕包及已呈现的媒体时间，不传递视频帧。
class subtitleChannel final {
public:
    /// 从已打开的媒体复制字幕参数和字体，限制附件总大小。
    static std::shared_ptr<const subtitleSource> describe(const AVFormatContext &input, int videoIndex);
    /// 设置当前媒体及自动/手动选轨；-2 自动选择，-1 关闭。
    void configure(std::shared_ptr<const subtitleSource> source);
    /// 返回当前媒体的不可变轨道信息。
    std::shared_ptr<const subtitleSource> source() const;
    /// 设置选中的流索引，关闭时立即清除旧画面。
    void select(int index);
    /// 返回选中的流索引，-1 表示关闭。
    int selected() const;
    /// 引用一个字幕包交给字幕线程；队列超限时只禁用字幕，不阻塞视频。
    void submit(const AVPacket &packet);
    /// 发布已经呈现的绝对媒体时间及视频原始尺寸。
    void present(qint64 absoluteMs, QSize videoSize, qint64 frameDurationMs);
    /// 同步暂停、倍速及全速状态，画面帧内的字幕时间沿用播放器时钟锚点。
    void setPlaybackState(bool paused, double rate, bool fullSpeed);
    /// 定位期间禁止显示旧时间的字幕，下一次呈现后恢复。
    void invalidate();
    /// 唤醒字幕线程以停止，并丢弃尚未处理的数据包。
    void stop();

private:
    friend class subtitleOverlay;
    /// 在持锁状态下读取时钟，帧内插值不超过当前帧的结束时间。
    qint64 clockMs() const;
    std::shared_ptr<const subtitleSource> mSource;
    std::deque<std::shared_ptr<AVPacket>> mPackets;
    mutable std::mutex mMutex;
    std::condition_variable mWake;
    qsizetype mQueuedBytes = 0;
    int mSelected = -2;
    qint64 mPositionMs = 0;
    qint64 mFrameEndMs = 0;
    std::chrono::steady_clock::time_point mClockAnchor;
    bool mPaused = false, mFullSpeed = false;
    double mRate = 1.0;
    QSize mVideoSize;
    quint64 mRevision = 0;
    quint64 mDiscontinuity = 0;
    bool mValid = false, mStopped = false;
    QString mError;
};

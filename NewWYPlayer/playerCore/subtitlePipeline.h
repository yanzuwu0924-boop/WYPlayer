#pragma once

#include "subtitlePresentation.h"
#include "subtitleTrackInfo.h"

#include <QAtomicInteger>
#include <QList>
#include <QMutex>
#include <QThread>
#include <QWaitCondition>

struct AVFormatContext;

/// 独立读取当前内封字幕轨，保留有限的显示状态和预读数据。
class subtitlePipeline final : public QThread {
    Q_OBJECT
public:
    /// 绑定媒体路径及实际读盘计数，选轨后才启动工作线程。
    subtitlePipeline(const QString &path, QAtomicInteger<quint64> &bytesRead);
    /// 等待后台读取退出后释放字幕数据。
    ~subtitlePipeline() override;
    /// 列出所有内封字幕轨，并选出优先显示的受支持轨道。
    static QList<subtitleTrackInfo> availableTracks(const AVFormatContext &input, int &defaultTrack);
    /// 从当前播放位置切换轨道，负数关闭字幕。
    bool selectTrack(int streamIndex);
    /// 更新已呈现的媒体时间，移除过期字幕并允许继续预读。
    void advanceTo(qint64 absoluteMs);
    /// 清空当前窗口，重新定位到目标媒体时间附近。
    void seekTo(qint64 absoluteMs);
    /// 返回本次定位及轨道的版本号，用于丢弃过时结果。
    quint64 revision() const;
    /// 取走可见字幕更新标志，连续写入合并为一次查询。
    bool takeOutputChanged();
    /// 判断读取是否可能更新当前字幕，供暂停时按需查询。
    bool needsOutputPolling() const;
    /// 查询对应媒体时间内的文字或位图，仅传递显示所需的数据。
    subtitlePresentation presentationAt(qint64 absoluteMs, quint64 revision) const;
    /// 取消正在读取的字幕并唤醒等待命令的线程。
    void cancel();
signals:
    /// 报告当前读取失败，携带版本以便丢弃过期错误。
    void failed(QString message, quint64 revision);
protected:
    /// 等待选轨或定位命令，并读取当前字幕轨。
    void run() override;
private:
    struct cue {
        qint64 start;
        qint64 end;
        subtitlePresentation presentation;
        qsizetype bytes;
    };
    /// 在持锁状态下清空字幕，安排一次新的读取。
    void restartRead();
    /// 从指定时间附近打开字幕轨，跟随播放进度顺序读取。
    void readTrack(int streamIndex, quint64 revision, qint64 positionMs);
    /// 判断后台任务是否已被定位、切轨或退出命令取消。
    bool canceled(quint64 revision) const;
    /// 记录参考视频包的进度，在预读边界等待播放赶上。
    void waitForPlayhead(qint64 packetMs, quint64 revision, bool pgsReference = false);
    /// 在持锁状态下推进 PGS 已确认的显示时间，并标记当前画面的更新。
    void confirmBitmapThrough(qint64 absoluteMs);
    /// 持锁移除已过期的台词或位图，并回收队列容量。
    qsizetype discardExpired();
    /// 加入一个显示事件，PGS 事件同时结束前一个位图状态。
    void enqueueCue(cue item, bool replacesPrevious, quint64 revision);

    const QString mPath;
    QAtomicInteger<quint64> &mBytesRead;
    mutable QMutex mMutex;
    QWaitCondition mWake;
    QAtomicInteger<quint64> mRevision{0};
    QAtomicInt mStopping{false};
    QAtomicInt mReading{false};
    QAtomicInt mOutputChanged{false};
    int mStreamIndex = -1;
    qint64 mPositionMs = 0;
    qint64 mReadFromMs = 0;
    qint64 mBitmapReadThrough = INT64_MIN;
    qint64 mResumeAtMs = INT64_MAX;
    bool mWaitingForSpace = false;
    QList<cue> mCues;
    qsizetype mQueuedBytes = 0;
};

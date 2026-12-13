#pragma once

#include <QAtomicInteger>
#include <QImage>
#include <QMutex>
#include <QThread>
#include <QWaitCondition>

/// 为一个播放会话按需读取缩略图，独占文件、解码器和定位状态。
class thumbnailReader final : public QThread {
    Q_OBJECT
public:
    /// 绑定媒体路径和会话的读取量计数器，首次预览时才启动线程。
    thumbnailReader(const QString &path, QAtomicInteger<quint64> &bytesRead);
    /// 等待独立输入关闭，保证计数器在读取结束前有效。
    ~thumbnailReader() override;
    /// 在进度条启用前记录主视频流与相对时间轴的原点。
    void configure(int streamIndex, qint64 originMs, qint64 durationMs);
    /// 仅保留最新的毫秒位置，负值取消当前预览。
    void request(qint64 positionMs);
    /// 中断读取并唤醒空闲线程，等待工作由会话线程负责。
    void stop();
signals:
    /// 交付一张关键帧及其可复用的时间范围，结束时间不包含在范围内。
    void ready(qint64 positionMs, qint64 keyMs, qint64 endMs, QImage image);
protected:
    /// 在独立线程复用解码资源，空闲一段时间后释放。
    void run() override;
private:
    QString mPath;
    QAtomicInteger<quint64> &mBytesRead;
    int mStreamIndex = -1;
    qint64 mOriginMs = 0;
    qint64 mDurationMs = 0;
    QMutex mMutex;
    QWaitCondition mWake;
    QAtomicInteger<qint64> mTarget{-1};
    QAtomicInt mStopped{false};
};

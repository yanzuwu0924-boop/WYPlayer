#pragma once
#include "fileinput.h"
#include "audioTrackInfo.h"
#include <QList>
#include <QString>
#include <QByteArray>
#include <SDL_audio.h>
#include <QAtomicInteger>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswresample/swresample.h>
#include <libavfilter/avfilter.h>
}

/// 在音频生产线程中解码并缓存立体声 PCM，由 SDL 设备线程消费。
class audioTrack {
public:
    /// 将音轨的文件输入绑定到会话读取计数器。
    explicit audioTrack(QAtomicInteger<quint64> &bytesRead);
    /// 关闭音频设备并释放滤镜、解码器和输入资源。
    ~audioTrack();
    /// 枚举内封音轨的语言、标题、编码、声道数和解码支持状态。
    static QList<audioTrackInfo> availableTracks(const AVFormatContext &input);
    /// 打开选定音轨、配置解码器并启动 SDL 设备初始化。
    void open(const QString &path, int streamIndex, int videoIndex, AVIOInterruptCB interrupt);
    /// 在音频线程切换解码器，沿用文件和输出设备，随后由 seek 对齐媒体时间。
    void selectStream(int streamIndex);
    /// 跳到媒体绝对时间并为指定倍速重置音频缓冲和时钟。
    void seek(qint64 absoluteMs, double speed = 1.0);
    /// 暂停或恢复 SDL 设备输出。
    void pause(bool paused);
    /// 设置输出音量百分比。
    void setVolume(int percent);
    /// 解码并补充设备缓冲所需的 PCM，按需进行变速处理。
    void fill();
    /// 根据已消费的采样帧计算媒体时钟，单位为毫秒。
    qint64 clockMs() const;
    /// 判断解码或变速输出及设备缓冲是否均已耗尽。
    bool finished() const;
private:
    fileInput mFile;
    /// 解码并重采样下一块音频，返回是否取得数据。
    bool decodeBlock();
    /// 按时间戳补静音或跳过重叠采样，返回写入的帧数。
    int readAligned(char *output, int frames);
    /// 按指定倍速重建音频变速滤镜。
    void resetTempo(double speed);
    /// 将指定帧数的 PCM 写入设备的环形缓冲。
    void queue(const void *bytes, int frames);
    /// SDL 回调，从环形缓冲读取样本并应用音量。
    static void SDLCALL consume(void *user, Uint8 *stream, int size);
    AVFormatContext *mInput = nullptr;
    AVCodecContext *mCodec = nullptr;
    AVPacket *mPacket = nullptr;
    AVFrame *mFrame = nullptr;
    SwrContext *mSwr = nullptr;
    AVFilterGraph *mTempo = nullptr;
    AVFilterContext *mSource = nullptr, *mSink = nullptr;
    AVFrame *mTempoFrame = nullptr;
    bool mTempoDrained = false, mTempoFlushed = false;
    double mSpeed = 1.0;
    qint64 mOriginMs = 0, mQueuedFrames = 0;
    SDL_AudioDeviceID mDevice = 0;
    bool mInitialized = false, mDraining = false, mEof = false, mPaused = true;
    int mIndex = -1;
    int mSeekIndex = -1;
    int mRate = 0, mInputRate = 0;
    AVChannelLayout mLayout{};
    AVSampleFormat mFormat = AV_SAMPLE_FMT_NONE;
    qint64 mEnd = 0, mBlockStart = 0;
    qint64 mNextBlockStart = AV_NOPTS_VALUE;
    int mOffset = 0, mCount = 0;
    QByteArray mPcm;
    QByteArray mRing;
    int mRead = 0, mWrite = 0;
    QAtomicInteger<int> mBuffered{0}, mVolume{100};
};

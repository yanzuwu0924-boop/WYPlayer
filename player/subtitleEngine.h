#pragma once
#include "subtitleChannel.h"
#include <QRect>
#include <vector>

/// 一块 libass 输出的字形遮罩及其颜色，坐标属于字幕画布，不含视频像素。
struct subtitleBitmap {
    QRect rect;
    quint32 color = 0;
    QByteArray mask;
};

/// 在字幕工作线程解码内封文本并用 libass 排版，独立于全部视频渲染器。
class subtitleEngine final {
public:
    /// 创建独立字体库和排版器，所有后续方法必须在同一工作线程调用。
    explicit subtitleEngine(std::shared_ptr<const subtitleSource> source);
    /// 释放字幕解码器、文本缓存、字体和排版器。
    ~subtitleEngine();
    /// 解码一个内封字幕包，按内容与时间去重，保留已读事件以便回退和切轨。
    void submit(const AVPacket &packet);
    /// 按媒体绝对时间生成字形遮罩；画面无变化时返回 false。
    bool render(int streamIndex, qint64 milliseconds, QSize canvas, QSize videoSize,
                bool force, std::vector<subtitleBitmap> &bitmaps);
private:
    struct state;
    std::unique_ptr<state> mState;
};

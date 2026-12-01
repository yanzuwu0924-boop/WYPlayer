#pragma once

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
}

/// 持有一次播放的视频解封装和解码资源，并在作用域结束时释放。
struct mediaResources {
    AVFormatContext *input = nullptr;
    AVCodecContext *codec = nullptr;
    AVPacket *packet = nullptr;
    AVFrame *frame = nullptr;
    /// 按依赖顺序释放帧、数据包、解码器和输入上下文。
    ~mediaResources();
};

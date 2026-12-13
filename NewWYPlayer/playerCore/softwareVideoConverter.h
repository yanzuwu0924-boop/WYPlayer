#pragma once
#include <QImage>

struct AVFrame;
struct SwsContext;

/// 在调度线程将 SDR 软件帧转换成 QPainter 可读取的 RGB 图像。
class softwareVideoConverter final {
public:
    /// 延迟到首帧到达时再分配转换资源。
    softwareVideoConverter();
    /// 释放当前会话的色彩转换上下文。
    ~softwareVideoConverter();
    /// 在颜色转换时直接缩放到目标像素尺寸，未指定尺寸时沿用源分辨率。
    QImage convert(const AVFrame &frame, QSize size = {});

private:
    Q_DISABLE_COPY(softwareVideoConverter)
    SwsContext *mScaler = nullptr;
    QImage mBuffer;
    QImage mPrevious;
};

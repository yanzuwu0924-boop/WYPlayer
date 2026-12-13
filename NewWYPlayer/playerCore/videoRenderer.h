#pragma once

#include "videoFrameAdapter.h"
class QRhi;
class QRhiCommandBuffer;
class QRhiRenderTarget;
class QRhiTexture;

/// Qt 每次绘制所借出的目标纹理和 D3D12 命令列表，不能跨帧保存。
struct videoRenderTarget {
    quint64 texture;
    void *commands;
    int frameSlot;
};

/// 统一帧绘制入口，设备、同步及像素处理由各图形后端封装。
class videoRenderer {
public:
    /// 创建与解码器和 Qt 设备匹配的渲染器。
    static videoRenderer *create(decoderBackend backend, void *device, void *queue, int frameCount);
    /// 在图形设备释放前回收后端资源。
    virtual ~videoRenderer();
    /// 播放和环境检测共用的 Qt 离屏绘制入口，保证图形命令成对结束。
    void render(const videoFrame &frame, QRhi &rhi, QRhiCommandBuffer &cb,
                QRhiRenderTarget *target, QRhiTexture *color);
    /// 将准备好的帧绘制到 Qt 提供的离屏纹理。
    virtual void draw(const videoFrame &frame, const videoRenderTarget &target) = 0;
};

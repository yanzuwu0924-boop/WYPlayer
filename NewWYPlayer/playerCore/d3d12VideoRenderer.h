#pragma once
#include "videoRenderer.h"
#include <QScopedPointer>

/// 复用 Qt D3D12 命令队列，直接采样 FFmpeg 的两平面解码纹理。
class d3d12VideoRenderer final : public videoRenderer {
public:
    /// 为 Qt 各在途帧槽分配独立的纹理描述符。
    d3d12VideoRenderer(void *device, void *queue, int frameCount);
    /// 确认已提交的 GPU 访问完成后释放解码帧和描述符。
    ~d3d12VideoRenderer() override;
    /// 向 Qt 当前渲染通道记录一次全屏三角形绘制。
    void draw(const videoFrame &frame, const videoRenderTarget &target) override;
private:
    /// 按目标位深创建图形管线。
    void createPipeline(bool tenBit);
    struct resources;
    QScopedPointer<resources> mData;
};

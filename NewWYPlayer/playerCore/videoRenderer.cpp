#include "videoRenderer.h"
#include "d3d11VideoProcessor.h"
#include "d3d11PlaneRenderer.h"
#include "d3d12VideoRenderer.h"
#include <QScopeGuard>
#include <rhi/qrhi.h>
#include <rhi/qrhi_platform.h>

videoRenderer::~videoRenderer() = default;

void videoRenderer::render(const videoFrame &frame, QRhi &rhi, QRhiCommandBuffer &cb,
                           QRhiRenderTarget *target, QRhiTexture *color) {
    const bool d3d12 = rhi.backend() == QRhi::D3D12;
    if (!color || !color->nativeTexture().object || !target)
        throw QStringLiteral("无法获取视频绘制目标");
    if (d3d12)
        cb.beginPass(target, Qt::black, {1, 0}, nullptr, QRhiCommandBuffer::ExternalContent);
    cb.beginExternal();
    const auto finish = qScopeGuard([&] {
        cb.endExternal();
        if (d3d12) cb.endPass();
    });
    void *commands = nullptr;
    if (d3d12 && cb.nativeHandles())
        commands = static_cast<const QRhiD3D12CommandBufferNativeHandles *>(cb.nativeHandles())->commandList;
    draw(frame, {color->nativeTexture().object, commands, rhi.currentFrameSlot()});
}

videoRenderer *videoRenderer::create(decoderBackend backend, void *device, void *queue, int frameCount) {
    if (usesD3d12(backend))
        return new d3d12VideoRenderer(device, queue, frameCount);
    if (backend == decoderBackend::software || backend == decoderBackend::cuda)
        return new d3d11PlaneRenderer(device);
    return new d3d11VideoProcessor(device);
}

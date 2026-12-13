#include "d3d12VideoRenderer.h"
#include "videoShader.h"
#include <QList>
#include <QScopeGuard>
#include <QString>
#include <d3d12.h>
extern "C" {
#include <libavutil/hwcontext_d3d12va.h>
#include <libavutil/frame.h>
}

struct d3d12VideoRenderer::resources {
    QSharedPointer<ID3D12Device> device;
    QSharedPointer<ID3D12CommandQueue> queue;
    QSharedPointer<ID3D12Fence> drained;
    QSharedPointer<ID3D12DescriptorHeap> heap;
    QSharedPointer<ID3D12RootSignature> root;
    QSharedPointer<ID3D12PipelineState> pipelines[2];
    QList<QSharedPointer<AVFrame>> retained;
    UINT stride = 0;
};

d3d12VideoRenderer::d3d12VideoRenderer(void *device, void *queue, int frameCount)
    : mData(new resources) {
    auto &r = *mData;
    if (!queue || frameCount < 1) throw QStringLiteral("Qt D3D12 命令队列不可用");
    auto *dev = static_cast<ID3D12Device *>(device);
    auto *commands = static_cast<ID3D12CommandQueue *>(queue);
    dev->AddRef();
    r.device.reset(dev, releaseGraphics);
    commands->AddRef();
    r.queue.reset(commands, releaseGraphics);
    r.retained.resize(frameCount);
    ID3D12Fence *fence = nullptr;
    checkGraphics(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)), "D3D12 fence");
    r.drained.reset(fence, releaseGraphics);
    D3D12_DESCRIPTOR_HEAP_DESC desc{};
    desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    desc.NumDescriptors = frameCount * 2;
    desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    ID3D12DescriptorHeap *heap = nullptr;
    checkGraphics(dev->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&heap)), "D3D12 SRV heap");
    r.heap.reset(heap, releaseGraphics);
    r.stride = dev->GetDescriptorHandleIncrementSize(desc.Type);

    D3D12_DESCRIPTOR_RANGE range{};
    range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    range.NumDescriptors = 2;
    D3D12_ROOT_PARAMETER parameters[2]{};
    parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameters[0].DescriptorTable = {1, &range};
    parameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    parameters[1].Constants = {0, 0, sizeof(videoLevels) / sizeof(float)};
    parameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_STATIC_SAMPLER_DESC sampler{};
    sampler.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    sampler.MaxLOD = D3D12_FLOAT32_MAX;
    sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_ROOT_SIGNATURE_DESC root{};
    root.NumParameters = 2;
    root.pParameters = parameters;
    root.NumStaticSamplers = 1;
    root.pStaticSamplers = &sampler;
    root.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
    ID3DBlob *signature = nullptr;
    checkGraphics(D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1, &signature, nullptr),
                  "D3D12 root signature");
    const auto release = qScopeGuard([&] { signature->Release(); });
    ID3D12RootSignature *object = nullptr;
    checkGraphics(dev->CreateRootSignature(0, signature->GetBufferPointer(), signature->GetBufferSize(),
                                           IID_PPV_ARGS(&object)), "D3D12 CreateRootSignature");
    r.root.reset(object, releaseGraphics);
}

d3d12VideoRenderer::~d3d12VideoRenderer() {
    auto &r = *mData;
    if (SUCCEEDED(r.queue->Signal(r.drained.data(), 1)) && r.drained->GetCompletedValue() < 1)
        r.drained->SetEventOnCompletion(1, nullptr);
}

void d3d12VideoRenderer::createPipeline(bool tenBit) {
    auto &r = *mData;
    const auto vertex = videoShader(true);
    const auto pixel = videoShader(false);
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
    desc.pRootSignature = r.root.data();
    desc.VS = {vertex.constData(), SIZE_T(vertex.size())};
    desc.PS = {pixel.constData(), SIZE_T(pixel.size())};
    desc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    desc.RasterizerState.DepthClipEnable = TRUE;
    desc.SampleMask = UINT_MAX;
    desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    desc.NumRenderTargets = 1;
    desc.RTVFormats[0] = tenBit ? DXGI_FORMAT_R10G10B10A2_UNORM : DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.DSVFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;
    desc.SampleDesc.Count = 1;
    ID3D12PipelineState *pipeline = nullptr;
    checkGraphics(r.device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pipeline)), "D3D12 SDR pipeline");
    r.pipelines[tenBit].reset(pipeline, releaseGraphics);
}

void d3d12VideoRenderer::draw(const videoFrame &frame, const videoRenderTarget &target) {
    auto &r = *mData;
    const auto &f = *frame.surface;
    auto *decoded = reinterpret_cast<AVD3D12VAFrame *>(f.data[0]);
    auto *list = static_cast<ID3D12GraphicsCommandList *>(target.commands);
    auto *color = reinterpret_cast<ID3D12Resource *>(target.texture);
    if (!list || !color || !decoded || !decoded->texture || !decoded->sync_ctx.fence ||
        target.frameSlot < 0 || target.frameSlot >= r.retained.size())
        throw QStringLiteral("D3D12 纹理、命令列表或帧同步对象不可用");
    auto *source = decoded->texture;
    const auto desc = source->GetDesc();
    const auto out = color->GetDesc();
    const bool wide = frame.tenBit;
    if (desc.Format != (wide ? DXGI_FORMAT_P010 : DXGI_FORMAT_NV12) ||
        !(desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS) ||
        (desc.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE) ||
        out.Format != (wide ? DXGI_FORMAT_R10G10B10A2_UNORM : DXGI_FORMAT_R8G8B8A8_UNORM))
        throw QStringLiteral("D3D12 解码纹理或 Qt 目标格式不兼容");
    if (!r.pipelines[wide]) createPipeline(wide);

    // Qt 复用帧槽前会等待上一次提交完成，槽内保留解码帧防止池提前复用。
    r.retained[target.frameSlot] = frame.surface;
    auto srv = r.heap->GetCPUDescriptorHandleForHeapStart();
    auto gpu = r.heap->GetGPUDescriptorHandleForHeapStart();
    srv.ptr += target.frameSlot * 2 * r.stride;
    gpu.ptr += target.frameSlot * 2 * r.stride;
    for (UINT i = 0; i < 2; ++i) {
        D3D12_SHADER_RESOURCE_VIEW_DESC view{};
        view.Format = i ? (wide ? DXGI_FORMAT_R16G16_UNORM : DXGI_FORMAT_R8G8_UNORM)
                        : (wide ? DXGI_FORMAT_R16_UNORM : DXGI_FORMAT_R8_UNORM);
        view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        view.Texture2D.MipLevels = 1;
        view.Texture2D.PlaneSlice = i;
        r.device->CreateShaderResourceView(source, &view, srv);
        srv.ptr += r.stride;
    }
    checkGraphics(r.queue->Wait(decoded->sync_ctx.fence, decoded->sync_ctx.fence_value), "D3D12 decode wait");
    // 源允许并发读取，按需从 COMMON 隐式提升。目标屏障和 RTV 由 Qt 的渲染通道管理。
    list->SetPipelineState(r.pipelines[wide].data());
    list->SetGraphicsRootSignature(r.root.data());
    ID3D12DescriptorHeap *heap = r.heap.data();
    list->SetDescriptorHeaps(1, &heap);
    list->SetGraphicsRootDescriptorTable(0, gpu);
    const auto levels = yuvLevels(f, wide, int(desc.Width), int(desc.Height));
    list->SetGraphicsRoot32BitConstants(1, sizeof(levels)/sizeof(float), &levels, 0);
    D3D12_VIEWPORT viewport{0, 0, float(out.Width), float(out.Height), 0, 1};
    D3D12_RECT scissor{0, 0, LONG(out.Width), LONG(out.Height)};
    list->RSSetViewports(1, &viewport);
    list->RSSetScissorRects(1, &scissor);
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    list->DrawInstanced(3, 1, 0, 0);
}

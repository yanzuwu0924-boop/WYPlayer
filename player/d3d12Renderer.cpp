#include "d3d12Renderer.h"
#include <d3dcompiler.h>
#include <algorithm>
extern "C" {
#include <libavutil/hwcontext_d3d12va.h>
}

using Microsoft::WRL::ComPtr;

namespace {
void check(HRESULT hr, const char *operation) {
    if (FAILED(hr)) throw std::runtime_error(QStringLiteral("%1 (0x%2)")
        .arg(QString::fromLatin1(operation)).arg(quint32(hr), 8, 16, QChar('0')).toStdString());
}

D3D12_RESOURCE_BARRIER transition(ID3D12Resource *resource,
                                  D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, before, after};
    return barrier;
}

const char shader[] = R"(
Texture2D<float> yPlane : register(t0);
Texture2D<float2> uvPlane : register(t1);
SamplerState linearClamp : register(s0);
cbuffer Parameters : register(b0) {
    float4 levels;
    float4 conversion;
};
struct Vertex { float4 position : SV_Position; float2 uv : TEXCOORD0; };
Vertex vertexMain(uint id : SV_VertexID) {
    Vertex result;
    float2 p = float2((id << 1) & 2, id & 2);
    result.position = float4(p.x * 2 - 1, 1 - p.y * 2, 0, 1);
    result.uv = p;
    return result;
}
float4 pixelMain(Vertex input) : SV_Target {
    uint width, height;
    yPlane.GetDimensions(width, height);
    float2 halfTexel = 0.5 / float2(width, height);
    float2 uv = input.uv * conversion.zw;
    float2 yUv = clamp(uv, halfTexel, conversion.zw - halfTexel);
    uvPlane.GetDimensions(width, height);
    halfTexel = 0.5 / float2(width, height);
    float2 cUv = clamp(uv, halfTexel, conversion.zw - halfTexel);
    float y = (yPlane.Sample(linearClamp, yUv) - levels.x) * levels.y;
    float2 c = (uvPlane.Sample(linearClamp, cUv) - levels.z) * levels.w;
    float kr = conversion.x, kb = conversion.y;
    float r = y + 2 * (1 - kr) * c.y;
    float b = y + 2 * (1 - kb) * c.x;
    float g = (y - kr * r - kb * b) / (1 - kr - kb);
    return float4(r, g, b, 1);
}
)";

ComPtr<ID3DBlob> compile(const char *entry, const char *target) {
    ComPtr<ID3DBlob> code, errors;
    HRESULT hr = D3DCompile(shader, sizeof(shader) - 1, "d3d12Sdr", nullptr, nullptr,
                           entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
    if (FAILED(hr) && errors)
        throw std::runtime_error(std::string(static_cast<const char *>(errors->GetBufferPointer()),
                                            errors->GetBufferSize()));
    check(hr, "D3D12 编译着色器失败");
    return code;
}
}

d3d12Renderer::d3d12Renderer(HWND window) : mWindow(window) {
    mEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!mEvent) throw std::runtime_error("D3D12 创建同步事件失败");
}

d3d12Renderer::~d3d12Renderer() {
    try { drain(); } catch (...) {}
    for (auto *&frame : mFrames) av_frame_free(&frame);
    if (mEvent) CloseHandle(mEvent);
}

void d3d12Renderer::waitForGpu(UINT64 value) {
    if (!value) return;
    const UINT64 completed = mFence->GetCompletedValue();
    if (completed == UINT64_MAX) check(mDevice->GetDeviceRemovedReason(), "D3D12 设备丢失");
    if (completed >= value) return;
    check(mFence->SetEventOnCompletion(value, mEvent), "D3D12 SetEventOnCompletion");
    if (WaitForSingleObject(mEvent, 5000) != WAIT_OBJECT_0) {
        check(mDevice->GetDeviceRemovedReason(), "D3D12 设备丢失");
        throw std::runtime_error("D3D12 等待渲染完成超时");
    }
    check(mDevice->GetDeviceRemovedReason(), "D3D12 设备丢失");
}

void d3d12Renderer::drain() {
    if (!mQueue || !mFence) return;
    check(mQueue->Signal(mFence.Get(), ++mNextFence), "D3D12 Signal");
    waitForGpu(mNextFence);
}

void d3d12Renderer::initialize(ID3D12Resource *source) {
    check(source->GetDevice(IID_PPV_ARGS(&mDevice)), "D3D12 获取解码设备");
    check(CreateDXGIFactory2(0, IID_PPV_ARGS(&mFactory)), "D3D12 CreateDXGIFactory2");
    ComPtr<IDXGIFactory5> factory5;
    BOOL tearing = FALSE;
    if (SUCCEEDED(mFactory.As(&factory5)) &&
        SUCCEEDED(factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &tearing, sizeof(tearing))))
        mAllowTearing = tearing;
    D3D12_COMMAND_QUEUE_DESC queue{};
    queue.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    check(mDevice->CreateCommandQueue(&queue, IID_PPV_ARGS(&mQueue)), "D3D12 CreateCommandQueue");
    check(mDevice->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&mFence)), "D3D12 CreateFence");
    for (auto &allocator : mAllocators)
        check(mDevice->CreateCommandAllocator(queue.Type, IID_PPV_ARGS(&allocator)), "D3D12 CreateCommandAllocator");
    check(mDevice->CreateCommandList(0, queue.Type, mAllocators[0].Get(), nullptr,
                                     IID_PPV_ARGS(&mCommands)), "D3D12 CreateCommandList");
    check(mCommands->Close(), "D3D12 Close");
    D3D12_DESCRIPTOR_HEAP_DESC heap{};
    heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    heap.NumDescriptors = bufferCount;
    check(mDevice->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&mRtvHeap)), "D3D12 创建 RTV 描述符堆");
    heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    heap.NumDescriptors = bufferCount * 2;
    heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    check(mDevice->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&mSrvHeap)), "D3D12 创建 SRV 描述符堆");
    mRtvStride = mDevice->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    mSrvStride = mDevice->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    createPipeline();
}

void d3d12Renderer::createPipeline() {
    D3D12_DESCRIPTOR_RANGE range{};
    range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    range.NumDescriptors = 2;
    D3D12_ROOT_PARAMETER parameters[2]{};
    parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameters[0].DescriptorTable = {1, &range};
    parameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    parameters[1].Constants = {0, 0, 8};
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
    ComPtr<ID3DBlob> signature, errors;
    check(D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1, &signature, &errors),
          "D3D12SerializeRootSignature");
    check(mDevice->CreateRootSignature(0, signature->GetBufferPointer(), signature->GetBufferSize(),
                                       IID_PPV_ARGS(&mRoot)), "D3D12 CreateRootSignature");
    auto vertex = compile("vertexMain", "vs_5_0");
    auto pixel = compile("pixelMain", "ps_5_0");
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
    desc.pRootSignature = mRoot.Get();
    desc.VS = {vertex->GetBufferPointer(), vertex->GetBufferSize()};
    desc.PS = {pixel->GetBufferPointer(), pixel->GetBufferSize()};
    desc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    desc.RasterizerState.DepthClipEnable = TRUE;
    desc.SampleMask = UINT_MAX;
    desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    desc.NumRenderTargets = 1;
    desc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    check(mDevice->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&mPipeline)),
          "D3D12 CreateGraphicsPipelineState");
}

void d3d12Renderer::resize(const QSize &size) {
    if (mSwap && size == mSize) return;
    const UINT flags = mAllowTearing ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;
    if (mSwap) {
        drain();
        for (auto &buffer : mBackBuffers) buffer.Reset();
        check(mSwap->ResizeBuffers(bufferCount, size.width(), size.height(), DXGI_FORMAT_UNKNOWN, flags),
              "D3D12 ResizeBuffers");
    } else {
        DXGI_SWAP_CHAIN_DESC1 desc{};
        desc.Width = size.width();
        desc.Height = size.height();
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = bufferCount;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        desc.Flags = flags;
        ComPtr<IDXGISwapChain1> swap;
        check(mFactory->CreateSwapChainForHwnd(mQueue.Get(), mWindow, &desc, nullptr, nullptr, &swap),
              "D3D12 CreateSwapChainForHwnd");
        check(swap.As(&mSwap), "D3D12 IDXGISwapChain3");
        check(mFactory->MakeWindowAssociation(mWindow, DXGI_MWA_NO_ALT_ENTER), "D3D12 MakeWindowAssociation");
        check(mSwap->SetColorSpace1(DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709), "D3D12 设置 SDR 输出色彩空间");
    }
    auto rtv = mRtvHeap->GetCPUDescriptorHandleForHeapStart();
    for (UINT i = 0; i < bufferCount; ++i) {
        check(mSwap->GetBuffer(i, IID_PPV_ARGS(&mBackBuffers[i])), "D3D12 GetBuffer");
        mDevice->CreateRenderTargetView(mBackBuffers[i].Get(), nullptr, rtv);
        rtv.ptr += mRtvStride;
    }
    mSize = size;
}

void d3d12Renderer::present(const AVFrame &frame) {
    if (frame.format != AV_PIX_FMT_D3D12 || !frame.data[0])
        throw std::runtime_error("缺少 D3D12 硬件解码帧");
    auto *decoded = reinterpret_cast<AVD3D12VAFrame *>(frame.data[0]);
    auto *source = decoded->texture;
    if (!source || !decoded->sync_ctx.fence) throw std::runtime_error("D3D12 解码纹理或同步对象无效");
    const auto desc = source->GetDesc();
    const bool wide = desc.Format == DXGI_FORMAT_P010;
    if ((!wide && desc.Format != DXGI_FORMAT_NV12) ||
        !(desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS) ||
        (desc.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE))
        throw std::runtime_error("D3D12 渲染需要可并行读取的 NV12/P010 硬解纹理");
    if (!mDevice) initialize(source);
    RECT rect{};
    if (!GetClientRect(mWindow, &rect) || rect.right <= 0 || rect.bottom <= 0) return;
    resize(QSize(rect.right, rect.bottom));
    const UINT index = mSwap->GetCurrentBackBufferIndex();
    waitForGpu(mSubmitted[index]);
    av_frame_free(&mFrames[index]);
    mFrames[index] = av_frame_clone(&frame);
    if (!mFrames[index]) throw std::bad_alloc();

    auto srv = mSrvHeap->GetCPUDescriptorHandleForHeapStart();
    srv.ptr += index * 2 * mSrvStride;
    for (UINT plane = 0; plane < 2; ++plane) {
        D3D12_SHADER_RESOURCE_VIEW_DESC view{};
        view.Format = plane ? (wide ? DXGI_FORMAT_R16G16_UNORM : DXGI_FORMAT_R8G8_UNORM)
                            : (wide ? DXGI_FORMAT_R16_UNORM : DXGI_FORMAT_R8_UNORM);
        view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        view.Texture2D.MipLevels = 1;
        view.Texture2D.PlaneSlice = plane;
        mDevice->CreateShaderResourceView(source, &view, srv);
        srv.ptr += mSrvStride;
    }
    check(mAllocators[index]->Reset(), "D3D12 Reset allocator");
    check(mCommands->Reset(mAllocators[index].Get(), mPipeline.Get()), "D3D12 Reset command list");
    // Simultaneous-access textures promote COMMON -> shader read and decay after execution.
    // This permits the decoder to read the same DPB texture on its video queue.
    auto barrier = transition(mBackBuffers[index].Get(), D3D12_RESOURCE_STATE_PRESENT,
                              D3D12_RESOURCE_STATE_RENDER_TARGET);
    mCommands->ResourceBarrier(1, &barrier);
    mCommands->SetGraphicsRootSignature(mRoot.Get());
    ID3D12DescriptorHeap *heaps[] = {mSrvHeap.Get()};
    mCommands->SetDescriptorHeaps(1, heaps);
    auto gpuSrv = mSrvHeap->GetGPUDescriptorHandleForHeapStart();
    gpuSrv.ptr += index * 2 * mSrvStride;
    mCommands->SetGraphicsRootDescriptorTable(0, gpuSrv);
    const bool full = frame.color_range == AVCOL_RANGE_JPEG;
    const float unit = wide ? 256.f / 65535.f : 1.f / 255.f;
    const float span = wide ? 1023.f / 4.f : 255.f;
    float kr = .299f, kb = .114f;
    if (frame.colorspace == AVCOL_SPC_BT709) { kr = .2126f; kb = .0722f; }
    if (frame.colorspace == AVCOL_SPC_BT2020_NCL) { kr = .2627f; kb = .0593f; }
    const float constants[] = {full ? 0.f : 16 * unit, 1.f / ((full ? span : 219) * unit),
        128 * unit, 1.f / ((full ? span : 224) * unit), kr, kb,
        float(frame.width) / float(desc.Width), float(frame.height) / desc.Height};
    mCommands->SetGraphicsRoot32BitConstants(1, 8, constants, 0);
    D3D12_VIEWPORT viewport{0, 0, float(mSize.width()), float(mSize.height()), 0, 1};
    D3D12_RECT scissor{0, 0, mSize.width(), mSize.height()};
    mCommands->RSSetViewports(1, &viewport);
    mCommands->RSSetScissorRects(1, &scissor);
    auto rtv = mRtvHeap->GetCPUDescriptorHandleForHeapStart();
    rtv.ptr += index * mRtvStride;
    mCommands->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
    mCommands->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    mCommands->DrawInstanced(3, 1, 0, 0);
    barrier = transition(mBackBuffers[index].Get(), D3D12_RESOURCE_STATE_RENDER_TARGET,
                         D3D12_RESOURCE_STATE_PRESENT);
    mCommands->ResourceBarrier(1, &barrier);
    check(mCommands->Close(), "D3D12 Close");
    check(mQueue->Wait(decoded->sync_ctx.fence, decoded->sync_ctx.fence_value), "D3D12 等待解码");
    ID3D12CommandList *lists[] = {mCommands.Get()};
    mQueue->ExecuteCommandLists(1, lists);
    mSubmitted[index] = ++mNextFence;
    check(mQueue->Signal(mFence.Get(), mNextFence), "D3D12 提交渲染完成信号");
    check(mSwap->Present(0, mAllowTearing ? DXGI_PRESENT_ALLOW_TEARING : 0), "D3D12 Present");
}

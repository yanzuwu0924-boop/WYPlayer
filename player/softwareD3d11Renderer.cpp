#include "softwareD3d11Renderer.h"
#include <d3dcompiler.h>
#include <cstring>

using Microsoft::WRL::ComPtr;
namespace {
void check(HRESULT result, const char *operation) {
    if (FAILED(result)) throw std::runtime_error(QStringLiteral("%1 (0x%2)")
        .arg(QString::fromLatin1(operation)).arg(quint32(result), 8, 16, QChar('0')).toStdString());
}
const char shader[] = R"(
Texture2D<float4> planeY : register(t0);
Texture2D<float4> planeU : register(t1);
Texture2D<float4> planeV : register(t2);
SamplerState linearClamp : register(s0);
cbuffer Parameters : register(b0) { float4 levels; float4 conversion; };
struct Vertex { float4 position : SV_Position; float2 uv : TEXCOORD0; };
Vertex vertexMain(uint id : SV_VertexID) {
    Vertex result;
    float2 p = float2((id << 1) & 2, id & 2);
    result.position = float4(p.x * 2 - 1, 1 - p.y * 2, 0, 1);
    result.uv = p;
    return result;
}
float4 pixelMain(Vertex input) : SV_Target {
    float y = (planeY.Sample(linearClamp, input.uv).r - levels.x) * levels.y;
    float4 chroma = planeU.Sample(linearClamp, input.uv);
    float2 c = float2(chroma.r, conversion.z > 0.5 ? chroma.g : planeV.Sample(linearClamp, input.uv).r);
    c = (c - levels.z) * levels.w;
    float kr = conversion.x, kb = conversion.y;
    float r = y + 2 * (1 - kr) * c.y;
    float b = y + 2 * (1 - kb) * c.x;
    float g = (y - kr * r - kb * b) / (1 - kr - kb);
    return float4(r, g, b, 1);
}
)";
ComPtr<ID3DBlob> compile(const char *entry, const char *target) {
    ComPtr<ID3DBlob> code, errors;
    const HRESULT result = D3DCompile(shader, sizeof(shader) - 1, "softwareD3d11Sdr", nullptr, nullptr,
        entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
    if (FAILED(result) && errors) throw std::runtime_error(std::string(
        static_cast<const char *>(errors->GetBufferPointer()), errors->GetBufferSize()));
    check(result, "编译软件帧 D3D11 着色器");
    return code;
}
}

softwareD3d11Renderer::softwareD3d11Renderer(HWND window) : mWindow(window) {}

softwareD3d11Renderer::~softwareD3d11Renderer() {
    if (mContext) { mContext->ClearState(); mContext->Flush(); }
}

void softwareD3d11Renderer::initialize() {
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0};
    check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
        levels, 1, D3D11_SDK_VERSION, &mDevice, nullptr, &mContext), "创建软件帧 D3D11 硬件渲染设备");
    ComPtr<IDXGIDevice> dxgi;
    ComPtr<IDXGIAdapter> adapter;
    check(mDevice.As(&dxgi), "软件帧 IDXGIDevice");
    check(dxgi->GetAdapter(&adapter), "软件帧 GetAdapter");
    check(adapter->GetParent(IID_PPV_ARGS(&mFactory)), "软件帧 IDXGIFactory2");
    ComPtr<IDXGIFactory5> modern;
    BOOL tearing = FALSE;
    if (SUCCEEDED(mFactory.As(&modern)) && SUCCEEDED(modern->CheckFeatureSupport(
            DXGI_FEATURE_PRESENT_ALLOW_TEARING, &tearing, sizeof(tearing)))) mAllowTearing = tearing;
    auto vertex = compile("vertexMain", "vs_5_0"), pixel = compile("pixelMain", "ps_5_0");
    check(mDevice->CreateVertexShader(vertex->GetBufferPointer(), vertex->GetBufferSize(), nullptr, &mVertex), "创建软件帧顶点着色器");
    check(mDevice->CreatePixelShader(pixel->GetBufferPointer(), pixel->GetBufferSize(), nullptr, &mPixel), "创建软件帧像素着色器");
    D3D11_SAMPLER_DESC sampler{};
    sampler.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampler.ComparisonFunc = D3D11_COMPARISON_NEVER;
    sampler.MaxLOD = D3D11_FLOAT32_MAX;
    check(mDevice->CreateSamplerState(&sampler, &mSampler), "创建软件帧采样器");
    D3D11_RASTERIZER_DESC raster{};
    raster.FillMode = D3D11_FILL_SOLID; raster.CullMode = D3D11_CULL_NONE; raster.DepthClipEnable = TRUE;
    check(mDevice->CreateRasterizerState(&raster, &mRasterizer), "创建软件帧光栅状态");
    D3D11_DEPTH_STENCIL_DESC depth{};
    depth.DepthFunc = D3D11_COMPARISON_ALWAYS;
    depth.FrontFace = {D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_COMPARISON_ALWAYS};
    depth.BackFace = depth.FrontFace;
    check(mDevice->CreateDepthStencilState(&depth, &mDepth), "创建软件帧深度状态");
    D3D11_BUFFER_DESC buffer{};
    buffer.ByteWidth = 32; buffer.Usage = D3D11_USAGE_DYNAMIC;
    buffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER; buffer.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    check(mDevice->CreateBuffer(&buffer, nullptr, &mParameters), "创建软件帧颜色常量");
}

bool softwareD3d11Renderer::resize() {
    RECT rect{};
    if (!GetClientRect(mWindow, &rect) || rect.right <= 0 || rect.bottom <= 0 || IsIconic(GetAncestor(mWindow, GA_ROOT))) return false;
    const QSize size(rect.right, rect.bottom);
    if (mSwap && size == mOutputSize) return true;
    const UINT flags = mAllowTearing ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;
    if (mSwap) {
        mContext->OMSetRenderTargets(0, nullptr, nullptr);
        mTarget.Reset();
        check(mSwap->ResizeBuffers(0, size.width(), size.height(), DXGI_FORMAT_UNKNOWN, flags), "调整软件帧交换链");
    } else {
        DXGI_SWAP_CHAIN_DESC1 desc{};
        desc.Width = size.width(); desc.Height = size.height(); desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1; desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 2; desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD; desc.Flags = flags;
        check(mFactory->CreateSwapChainForHwnd(mDevice.Get(), mWindow, &desc, nullptr, nullptr, &mSwap), "创建软件帧交换链");
        check(mFactory->MakeWindowAssociation(mWindow, DXGI_MWA_NO_ALT_ENTER), "软件帧窗口关联");
    }
    ComPtr<ID3D11Texture2D> back;
    check(mSwap->GetBuffer(0, IID_PPV_ARGS(&back)), "获取软件帧后缓冲");
    check(mDevice->CreateRenderTargetView(back.Get(), nullptr, &mTarget), "创建软件帧输出视图");
    mOutputSize = size;
    return true;
}

void softwareD3d11Renderer::configure(const AVFrame &frame) {
    const auto format = static_cast<AVPixelFormat>(frame.format);
    const bool semi = format == AV_PIX_FMT_NV12 || format == AV_PIX_FMT_P010LE;
    if (!semi && format != AV_PIX_FMT_YUV420P && format != AV_PIX_FMT_YUVJ420P && format != AV_PIX_FMT_YUV420P10LE)
        throw std::runtime_error("软件 D3D11 当前支持 YUV420P/YUVJ420P/YUV420P10LE/NV12/P010 SDR");
    if (frame.hw_frames_ctx || frame.width <= 0 || frame.height <= 0 ||
        frame.width > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION || frame.height > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION)
        throw std::runtime_error("软件 D3D11 输入帧类型或尺寸无效");
    const bool wide = format == AV_PIX_FMT_YUV420P10LE || format == AV_PIX_FMT_P010LE;
    const int count = semi ? 2 : 3;
    for (int i = 0; i < count; ++i) {
        const int width = i ? (frame.width + 1) / 2 : frame.width;
        const int row = width * (wide ? 2 : 1) * (semi && i ? 2 : 1);
        if (!frame.data[i] || std::abs(int64_t(frame.linesize[i])) < row)
            throw std::runtime_error("软件帧平面或行跨度无效");
    }
    if (mFormat == format && mFrameSize == QSize(frame.width, frame.height)) return;
    ID3D11ShaderResourceView *empty[3]{};
    mContext->PSSetShaderResources(0, 3, empty);
    for (auto &view : mViews) view.Reset();
    for (auto &plane : mPlanes) plane.Reset();
    for (int i = 0; i < count; ++i) {
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = i ? (frame.width + 1) / 2 : frame.width;
        desc.Height = i ? (frame.height + 1) / 2 : frame.height;
        desc.Format = semi && i ? (wide ? DXGI_FORMAT_R16G16_UNORM : DXGI_FORMAT_R8G8_UNORM) :
                                  (wide ? DXGI_FORMAT_R16_UNORM : DXGI_FORMAT_R8_UNORM);
        desc.MipLevels = desc.ArraySize = 1; desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DYNAMIC; desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        UINT support{};
        check(mDevice->CheckFormatSupport(desc.Format, &support), "查询软件平面格式");
        if ((support & (D3D11_FORMAT_SUPPORT_TEXTURE2D | D3D11_FORMAT_SUPPORT_SHADER_SAMPLE)) !=
                       (D3D11_FORMAT_SUPPORT_TEXTURE2D | D3D11_FORMAT_SUPPORT_SHADER_SAMPLE))
            throw std::runtime_error("显卡不支持软件帧平面采样");
        check(mDevice->CreateTexture2D(&desc, nullptr, &mPlanes[i]), "创建软件帧上传纹理");
        check(mDevice->CreateShaderResourceView(mPlanes[i].Get(), nullptr, &mViews[i]), "创建软件帧平面视图");
        mRows[i] = int(desc.Height); mRowBytes[i] = int(desc.Width) * (wide ? 2 : 1) * (semi && i ? 2 : 1);
    }
    if (semi) mViews[2] = mViews[1];
    mFormat = format; mFrameSize = QSize(frame.width, frame.height);
    mPlaneCount = count; mWide = wide; mSemiPlanar = semi; mHighBits = format == AV_PIX_FMT_P010LE;
}

void softwareD3d11Renderer::upload(const AVFrame &frame) {
    for (int i = 0; i < mPlaneCount; ++i) {
        D3D11_MAPPED_SUBRESOURCE mapped{};
        check(mContext->Map(mPlanes[i].Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped), "映射软件帧上传纹理");
        for (int row = 0; row < mRows[i]; ++row)
            std::memcpy(static_cast<uint8_t *>(mapped.pData) + size_t(row) * mapped.RowPitch,
                        frame.data[i] + ptrdiff_t(row) * frame.linesize[i], size_t(mRowBytes[i]));
        mContext->Unmap(mPlanes[i].Get(), 0);
    }
}

void softwareD3d11Renderer::present(const AVFrame &frame) {
    if (frame.color_trc == AVCOL_TRC_SMPTE2084 || frame.color_trc == AVCOL_TRC_ARIB_STD_B67)
        throw std::runtime_error("软件 D3D11 当前仅支持 SDR 视频");
    if (!mDevice) initialize();
    configure(frame);
    if (!resize()) return;
    upload(frame);
    const bool full = frame.color_range == AVCOL_RANGE_JPEG;
    const float unit = mWide ? (mHighBits ? 256.f : 4.f) / 65535.f : 1.f / 255.f;
    const float span = mWide ? 1023.f / 4.f : 255.f;
    const auto matrix = frame.colorspace == AVCOL_SPC_UNSPECIFIED ?
        (frame.height > 576 ? AVCOL_SPC_BT709 : AVCOL_SPC_SMPTE170M) : frame.colorspace;
    float kr = .299f, kb = .114f;
    if (matrix == AVCOL_SPC_BT709) { kr = .2126f; kb = .0722f; }
    else if (matrix == AVCOL_SPC_BT2020_NCL) { kr = .2627f; kb = .0593f; }
    else if (matrix != AVCOL_SPC_SMPTE170M && matrix != AVCOL_SPC_BT470BG)
        throw std::runtime_error("软件 D3D11 当前支持 BT.601/BT.709/BT.2020 NCL 色彩矩阵");
    const float parameters[] = {full ? 0.f : 16 * unit, 1.f / ((full ? span : 219) * unit),
        128 * unit, 1.f / ((full ? span : 224) * unit), kr, kb, mSemiPlanar ? 1.f : 0.f, 0.f};
    D3D11_MAPPED_SUBRESOURCE mapped{};
    check(mContext->Map(mParameters.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped), "更新软件帧色彩参数");
    std::memcpy(mapped.pData, parameters, sizeof(parameters)); mContext->Unmap(mParameters.Get(), 0);
    auto *target = mTarget.Get(); mContext->OMSetRenderTargets(1, &target, nullptr);
    mContext->OMSetDepthStencilState(mDepth.Get(), 0);
    D3D11_VIEWPORT viewport{0, 0, float(mOutputSize.width()), float(mOutputSize.height()), 0, 1};
    mContext->RSSetViewports(1, &viewport); mContext->RSSetState(mRasterizer.Get());
    mContext->IASetInputLayout(nullptr); mContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    mContext->VSSetShader(mVertex.Get(), nullptr, 0); mContext->PSSetShader(mPixel.Get(), nullptr, 0);
    auto *sampler = mSampler.Get(); auto *constants = mParameters.Get();
    mContext->PSSetSamplers(0, 1, &sampler); mContext->PSSetConstantBuffers(0, 1, &constants);
    ID3D11ShaderResourceView *views[] = {mViews[0].Get(), mViews[1].Get(), mViews[2].Get()};
    mContext->PSSetShaderResources(0, 3, views); mContext->Draw(3, 0);
    check(mSwap->Present(0, mAllowTearing ? DXGI_PRESENT_ALLOW_TEARING : 0), "呈现软件 D3D11 画面");
}

#include <d3d11.h>
#include <d3d9.h>
#include <initguid.h>
#include "direct3d.h"
#include "d3d12Renderer.h"
extern "C" {
#include <libavutil/hwcontext_d3d11va.h>
}

using Microsoft::WRL::ComPtr;
namespace {
void check(HRESULT hr, const char *operation) {
    if (FAILED(hr)) throw std::runtime_error(QStringLiteral("%1 (0x%2)")
        .arg(QString::fromLatin1(operation)).arg(quint32(hr), 8, 16, QChar('0')).toStdString());
}
}

deviceLock::deviceLock(AVD3D11VADeviceContext *d) : hw(d) {
    hw->lock(hw->lock_ctx);
}

deviceLock::~deviceLock() {
    hw->unlock(hw->lock_ctx);
}

void dxvaRenderer::drawSurface(IDirect3DSurface9 *source, const AVFrame &f, const RECT &rect) {
    if (!mService)
        check(DXVA2CreateVideoService(mDevice.Get(), IID_PPV_ARGS(&mService)), "DXVA2CreateVideoService");
    DXVA2_ExtendedFormat color{};
    color.SampleFormat = DXVA2_SampleProgressiveFrame;
    color.NominalRange = DXVA2_NominalRange_16_235;
    color.VideoTransferMatrix = f.colorspace == AVCOL_SPC_BT709 ? DXVA2_VideoTransferMatrix_BT709 : DXVA2_VideoTransferMatrix_BT601;
    D3DSURFACE_DESC surface{};
    check(source->GetDesc(&surface), "GetDesc");
    if (!mProcessor || mInputColor.value != color.value || mInputFormat != surface.Format) {
        DXVA2_VideoDesc desc{};
        desc.SampleWidth = f.width;
        desc.SampleHeight = f.height;
        desc.SampleFormat = color;
        desc.Format = surface.Format;
        desc.InputSampleFreq = desc.OutputFrameFreq = {60, 1};
        check(mService->CreateVideoProcessor(DXVA2_VideoProcProgressiveDevice, &desc,
              D3DFMT_X8R8G8B8, 0, mProcessor.ReleaseAndGetAddressOf()), "DXVA2 CreateVideoProcessor");
        mInputColor = color;
        mInputFormat = surface.Format;
    }
    DXVA2_VideoSample sample{};
    sample.End = 166667;
    sample.SampleFormat = color;
    sample.SrcSurface = source;
    sample.SrcRect = sample.DstRect = rect;
    sample.PlanarAlpha = DXVA2_Fixed32OpaqueAlpha();
    DXVA2_VideoProcessBltParams blt{};
    blt.TargetRect = rect;
    blt.BackgroundColor.Alpha = 0xffff;
    blt.BackgroundColor.Y = 0x1000;
    blt.BackgroundColor.Cb = blt.BackgroundColor.Cr = 0x8000;
    blt.DestFormat.SampleFormat = DXVA2_SampleProgressiveFrame;
    blt.DestFormat.NominalRange = DXVA2_NominalRange_0_255;
    blt.Alpha = blt.ProcAmpValues.Contrast = blt.ProcAmpValues.Saturation = DXVA2_Fixed32OpaqueAlpha();
    if (f.color_range == AVCOL_RANGE_JPEG) {
        // Matching the processor's input and output ranges preserves full-range
        // luma codes while still applying the selected YUV matrix.
        blt.DestFormat.NominalRange = DXVA2_NominalRange_16_235;
    }
    check(mProcessor->VideoProcessBlt(mBack.Get(), &blt, &sample, 1, nullptr), "DXVA2 VideoProcessBlt");
}

dxvaRenderer::dxvaRenderer(HWND window) : mWindow(window) {}

void dxvaRenderer::present(const AVFrame &f) {
    auto *source = reinterpret_cast<IDirect3DSurface9 *>(f.data[3]);
    if (!source) throw std::runtime_error("缺少 DXVA2 解码表面");
    if (!mDevice) {
        check(source->GetDevice(&mDevice), "GetDevice");
        D3DDEVICE_CREATION_PARAMETERS parameters{};
        check(mDevice->GetCreationParameters(&parameters), "D3D9 GetCreationParameters");
        if (!(parameters.BehaviorFlags & D3DCREATE_MULTITHREADED))
            throw std::runtime_error("DXVA2 生产消费模型需要多线程 D3D9 设备");
    }
    if (mSize != QSize(f.width, f.height)) {
        mProcessor.Reset();
        mBack.Reset();
        mSwap.Reset();
        D3DPRESENT_PARAMETERS p{};
        p.Windowed = TRUE;
        p.hDeviceWindow = mWindow;
        p.BackBufferFormat = D3DFMT_X8R8G8B8;
        p.BackBufferWidth = f.width;
        p.BackBufferHeight = f.height;
        p.BackBufferCount = 1;
        p.SwapEffect = D3DSWAPEFFECT_DISCARD;
        p.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
        check(mDevice->CreateAdditionalSwapChain(&p, &mSwap), "CreateAdditionalSwapChain");
        check(mSwap->GetBackBuffer(0, D3DBACKBUFFER_TYPE_MONO, &mBack), "GetBackBuffer");
        mSize = QSize(f.width, f.height);
    }
    RECT rect{0, 0, f.width, f.height};
    drawSurface(source, f, rect);
    check(mSwap->Present(nullptr, nullptr, mWindow, nullptr, 0), "D3D9 Present");
}

void d3d11Renderer::configure(ID3D11Texture2D *source, const AVFrame &f, DXGI_FORMAT format) {
    mInputs.clear();
    mOutput.Reset();
    mProcessor.Reset();
    mFormats.Reset();
    ComPtr<ID3D11Device> device;
    source->GetDevice(&device);
    if (!mSwap) {
        ComPtr<ID3D11DeviceContext> immediate;
        device->GetImmediateContext(&immediate);
        check(device.As(&mVideo), "ID3D11VideoDevice");
        check(immediate.As(&mContext), "ID3D11VideoContext");
        ComPtr<IDXGIDevice> dxgi;
        ComPtr<IDXGIAdapter> adapter;
        ComPtr<IDXGIFactory> factory;
        check(device.As(&dxgi), "IDXGIDevice");
        check(dxgi->GetAdapter(&adapter), "GetAdapter");
        check(adapter->GetParent(IID_PPV_ARGS(&factory)), "GetParent");
        DXGI_SWAP_CHAIN_DESC desc{};
        desc.BufferDesc.Width = f.width;
        desc.BufferDesc.Height = f.height;
        desc.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 2;
        desc.SampleDesc.Count = 1;
        desc.OutputWindow = mWindow;
        desc.Windowed = TRUE;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        check(factory->CreateSwapChain(device.Get(), &desc, &mSwap), "CreateSwapChain");
        factory->MakeWindowAssociation(mWindow, DXGI_MWA_NO_ALT_ENTER);
    } else {
        check(mSwap->ResizeBuffers(0, f.width, f.height, DXGI_FORMAT_UNKNOWN, 0), "ResizeBuffers");
    }
    D3D11_VIDEO_PROCESSOR_CONTENT_DESC desc{};
    desc.InputFrameFormat = D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE;
    desc.InputWidth = desc.OutputWidth = f.width;
    desc.InputHeight = desc.OutputHeight = f.height;
    desc.InputFrameRate = desc.OutputFrameRate = {30, 1};
    desc.Usage = D3D11_VIDEO_USAGE_PLAYBACK_NORMAL;
    check(mVideo->CreateVideoProcessorEnumerator(&desc, &mFormats), "CreateVideoProcessorEnumerator");
    check(mVideo->CreateVideoProcessor(mFormats.Get(), 0, &mProcessor), "CreateVideoProcessor");
    ComPtr<ID3D11Texture2D> back;
    check(mSwap->GetBuffer(0, IID_PPV_ARGS(&back)), "GetBuffer");
    D3D11_VIDEO_PROCESSOR_OUTPUT_VIEW_DESC out{};
    out.ViewDimension = D3D11_VPOV_DIMENSION_TEXTURE2D;
    check(mVideo->CreateVideoProcessorOutputView(back.Get(), mFormats.Get(), &out, &mOutput),
          "CreateVideoProcessorOutputView");
    RECT rect{0, 0, f.width, f.height};
    mContext->VideoProcessorSetStreamSourceRect(mProcessor.Get(), 0, TRUE, &rect);
    mContext->VideoProcessorSetStreamAutoProcessingMode(mProcessor.Get(), 0, FALSE);
    mSize = QSize(f.width, f.height);
    mSourceFormat = format;
}

d3d11Renderer::d3d11Renderer(HWND window) : mWindow(window) {}

void d3d11Renderer::present(const AVFrame &f) {
    auto *source = reinterpret_cast<ID3D11Texture2D *>(f.data[0]);
    if (!source) throw std::runtime_error("缺少 D3D11 解码纹理");
    auto *frames = reinterpret_cast<AVHWFramesContext *>(f.hw_frames_ctx->data);
    auto *hw = static_cast<AVD3D11VADeviceContext *>(frames->device_ctx->hwctx);
    deviceLock guard(hw);
    D3D11_TEXTURE2D_DESC desc;
    source->GetDesc(&desc);
    if (mSize != QSize(f.width, f.height) || desc.Format != mSourceFormat)
        configure(source, f, desc.Format);
    UINT slice = static_cast<UINT>(reinterpret_cast<uintptr_t>(f.data[1]));
    auto &input = mInputs[{source, slice}];
    if (!input) {
        D3D11_VIDEO_PROCESSOR_INPUT_VIEW_DESC view{};
        view.ViewDimension = D3D11_VPIV_DIMENSION_TEXTURE2D;
        view.Texture2D.ArraySlice = slice;
        check(mVideo->CreateVideoProcessorInputView(source, mFormats.Get(), &view, &input),
              "CreateVideoProcessorInputView");
    }
    D3D11_VIDEO_PROCESSOR_COLOR_SPACE color{};
    color.YCbCr_Matrix = f.colorspace == AVCOL_SPC_BT709;
    color.Nominal_Range = f.color_range == AVCOL_RANGE_JPEG ? 2 : 1;
    mContext->VideoProcessorSetStreamColorSpace(mProcessor.Get(), 0, &color);
    D3D11_VIDEO_PROCESSOR_STREAM stream{};
    stream.Enable = TRUE;
    stream.pInputSurface = input.Get();
    check(mContext->VideoProcessorBlt(mProcessor.Get(), mOutput.Get(), 0, 1, &stream), "VideoProcessorBlt");
    check(mSwap->Present(0, 0), "D3D11 Present");
}

std::unique_ptr<videoRenderer> directRenderer(decoderBackend backend, HWND window) {
    if (backend == decoderBackend::dxva2) return std::make_unique<dxvaRenderer>(window);
    if (backend == decoderBackend::d3d12) return std::make_unique<d3d12Renderer>(window);
    return std::make_unique<d3d11Renderer>(window);
}

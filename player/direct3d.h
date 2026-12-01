#pragma once

#include "renderer.h"
#include <d3d11.h>
#include <d3d9.h>
#include <dxva2api.h>
#include <wrl/client.h>
#include <map>

struct AVD3D11VADeviceContext;

/// 在作用域内持有 FFmpeg 的 D3D11 设备锁。
struct deviceLock {
    AVD3D11VADeviceContext *hw;
    /// 获取指定解码设备的锁。
    explicit deviceLock(AVD3D11VADeviceContext *d);
    /// 释放当前持有的设备锁。
    ~deviceLock();
};

/// 通过 DXVA2 视频处理器将解码表面呈现到 Direct3D 9 交换链。
class dxvaRenderer final : public videoRenderer {
public:
    /// 指定 Direct3D 9 交换链的目标窗口。
    explicit dxvaRenderer(HWND window);
    /// 将指定的硬件解码帧呈现到目标窗口。
    void present(const AVFrame &f) override;

private:
    /// 按源色彩矩阵和范围将 DXVA2 表面转换到后缓冲。
    void drawSurface(IDirect3DSurface9 *source, const AVFrame &f, const RECT &rect);
    HWND mWindow;
    Microsoft::WRL::ComPtr<IDirect3DDevice9> mDevice;
    Microsoft::WRL::ComPtr<IDirect3DSwapChain9> mSwap;
    Microsoft::WRL::ComPtr<IDirect3DSurface9> mBack;
    Microsoft::WRL::ComPtr<IDirectXVideoProcessorService> mService;
    Microsoft::WRL::ComPtr<IDirectXVideoProcessor> mProcessor;
    DXVA2_ExtendedFormat mInputColor{};
    D3DFORMAT mInputFormat = D3DFMT_UNKNOWN;
    QSize mSize;
};

/// 使用解码设备的视频处理器将 D3D11 纹理呈现到交换链。
class d3d11Renderer final : public videoRenderer {
public:
    /// 指定 D3D11 交换链的目标窗口。
    explicit d3d11Renderer(HWND window);
    /// 将指定的硬件解码帧呈现到目标窗口。
    void present(const AVFrame &f) override;

private:
    /// 按输入纹理尺寸和格式配置交换链及 D3D11 视频处理器。
    void configure(ID3D11Texture2D *source, const AVFrame &f, DXGI_FORMAT format);
    HWND mWindow;
    Microsoft::WRL::ComPtr<ID3D11VideoDevice> mVideo;
    Microsoft::WRL::ComPtr<ID3D11VideoContext> mContext;
    Microsoft::WRL::ComPtr<IDXGISwapChain> mSwap;
    Microsoft::WRL::ComPtr<ID3D11VideoProcessorEnumerator> mFormats;
    Microsoft::WRL::ComPtr<ID3D11VideoProcessor> mProcessor;
    Microsoft::WRL::ComPtr<ID3D11VideoProcessorOutputView> mOutput;
    std::map<std::pair<ID3D11Texture2D *, UINT>, Microsoft::WRL::ComPtr<ID3D11VideoProcessorInputView>> mInputs;
    QSize mSize;
    DXGI_FORMAT mSourceFormat = DXGI_FORMAT_UNKNOWN;
};

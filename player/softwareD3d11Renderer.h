#pragma once
#include "renderer.h"
#include <d3d11.h>
#include <dxgi1_5.h>
#include <wrl/client.h>
#include <array>

/// 专用于软件帧的 D3D11 渲染器；独立持有设备、上传纹理、着色器和交换链。
class softwareD3d11Renderer final : public videoRenderer {
public:
    /// 保存输出窗口，在收到首个支持的软件帧时初始化硬件设备。
    explicit softwareD3d11Renderer(HWND window);
    /// 解除管线资源绑定并释放本次播放的 D3D11 资源。
    ~softwareD3d11Renderer() override;
    /// 上传原始 YUV 平面，由 GPU 转换色彩、缩放并呈现 SDR 画面。
    void present(const AVFrame &frame) override;
private:
    /// 创建独立硬件设备、色彩转换管线和上传常量缓冲。
    void initialize();
    /// 根据客户区尺寸创建或重建交换链输出，最小化时返回否。
    bool resize();
    /// 校验软件帧布局，按实际平面尺寸分配可复用的动态纹理。
    void configure(const AVFrame &frame);
    /// 按源行跨度和驱动 RowPitch 原样上传每个平面。
    void upload(const AVFrame &frame);
    HWND mWindow;
    Microsoft::WRL::ComPtr<ID3D11Device> mDevice;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> mContext;
    Microsoft::WRL::ComPtr<IDXGIFactory2> mFactory;
    Microsoft::WRL::ComPtr<IDXGISwapChain1> mSwap;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> mTarget;
    Microsoft::WRL::ComPtr<ID3D11VertexShader> mVertex;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> mPixel;
    Microsoft::WRL::ComPtr<ID3D11SamplerState> mSampler;
    Microsoft::WRL::ComPtr<ID3D11RasterizerState> mRasterizer;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> mDepth;
    Microsoft::WRL::ComPtr<ID3D11Buffer> mParameters;
    std::array<Microsoft::WRL::ComPtr<ID3D11Texture2D>, 3> mPlanes;
    std::array<Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>, 3> mViews;
    std::array<int, 3> mRows{}, mRowBytes{};
    QSize mOutputSize, mFrameSize;
    AVPixelFormat mFormat = AV_PIX_FMT_NONE;
    int mPlaneCount{};
    bool mWide{}, mSemiPlanar{}, mHighBits{}, mAllowTearing{};
};

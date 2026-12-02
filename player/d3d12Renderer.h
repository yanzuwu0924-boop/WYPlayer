#pragma once

#include "renderer.h"
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <array>

/// 共用 FFmpeg 的 D3D12 设备，直接采样硬解纹理并呈现 SDR 画面。
class d3d12Renderer final : public videoRenderer {
public:
    /// 保存输出窗口并创建用于等待 GPU 的事件。
    explicit d3d12Renderer(HWND window);
    /// 等待已提交的渲染结束，再释放持有的硬件帧及系统事件。
    ~d3d12Renderer() override;
    /// 在 GPU 上等待解码、转换 NV12/P010 色彩并提交到交换链。
    void present(const AVFrame &frame) override;

private:
    /// 从解码纹理取得同一设备，创建命令队列、描述符和着色器管线。
    void initialize(ID3D12Resource *source);
    /// 编译全屏三角形着色器并配置根签名和图形管线。
    void createPipeline();
    /// 按窗口实际像素尺寸创建或调整交换链和后缓冲。
    void resize(const QSize &size);
    /// 等待指定渲染序号完成，检测设备丢失和等待超时。
    void waitForGpu(UINT64 value);
    /// 等待本渲染队列中所有已提交的命令完成。
    void drain();
    static constexpr UINT bufferCount = 3;
    HWND mWindow;
    HANDLE mEvent = nullptr;
    Microsoft::WRL::ComPtr<ID3D12Device> mDevice;
    Microsoft::WRL::ComPtr<IDXGIFactory4> mFactory;
    Microsoft::WRL::ComPtr<ID3D12CommandQueue> mQueue;
    Microsoft::WRL::ComPtr<IDXGISwapChain3> mSwap;
    Microsoft::WRL::ComPtr<ID3D12Fence> mFence;
    Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> mCommands;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> mRoot;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> mPipeline;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> mRtvHeap;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> mSrvHeap;
    std::array<Microsoft::WRL::ComPtr<ID3D12CommandAllocator>, bufferCount> mAllocators;
    std::array<Microsoft::WRL::ComPtr<ID3D12Resource>, bufferCount> mBackBuffers;
    std::array<AVFrame *, bufferCount> mFrames{};
    std::array<UINT64, bufferCount> mSubmitted{};
    UINT64 mNextFence = 0;
    UINT mRtvStride = 0;
    UINT mSrvStride = 0;
    bool mAllowTearing = false;
    QSize mSize;
};

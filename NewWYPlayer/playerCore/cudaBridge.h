#pragma once
#include <QScopedPointer>

struct ID3D11Device;
struct videoFrame;
struct videoPlanes;

/// 在 Qt 渲染回调中管理 CUDA 互操作纹理，与 D3D11 送显串行执行。
class cudaBridge final {
public:
    /// 绑定当前渲染器使用的 D3D11 设备。
    explicit cudaBridge(ID3D11Device *device);
    /// 释放 CUDA 注册资源和设备引用。
    ~cudaBridge();
    /// 返回供 FFmpeg 创建 CUDA 上下文的设备序号。
    static int adapterIndex(ID3D11Device *device);
    /// 在显存内复制两个平面，同一帧重绘时直接复用上次的纹理。
    const videoPlanes &prepare(const videoFrame &frame);
private:
    struct resources;
    QScopedPointer<resources> mData;
};

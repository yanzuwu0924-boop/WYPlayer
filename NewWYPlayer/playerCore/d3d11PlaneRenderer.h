#pragma once
#include "videoRenderer.h"
#include <QSize>

struct ID3D11Device;
struct ID3D11Texture2D;
struct ID3D11ShaderResourceView;

/// D3D11 平面纹理集合，软件上传与 CUDA 互操作共用采样格式。
struct videoPlanes {
    QSize size;
    bool wide = false;
    bool planar = false;
    QSharedPointer<ID3D11Texture2D> textures[3];
    QSharedPointer<ID3D11ShaderResourceView> views[3];
    /// 按帧尺寸和位深分配纹理及视图，动态纹理供 CPU 写入。
    void create(ID3D11Device *device, const videoFrame &frame, bool dynamic);
    /// 返回平面对应的有效像素尺寸。
    QSize planeSize(int plane) const;
};

/// 在渲染线程准备软件帧或 CUDA 纹理，直接采样到 Qt 输出。
class d3d11PlaneRenderer final : public videoRenderer {
public:
    /// 在 Qt 的 D3D11 设备上建立平面转色管线。
    explicit d3d11PlaneRenderer(void *device);
    /// 释放平面及着色器资源。
    ~d3d11PlaneRenderer() override;
    /// 上传软件帧或在显存内复制 CUDA 平面，执行 GPU 转色和缩放。
    void draw(const videoFrame &frame, const videoRenderTarget &target) override;
private:
    /// 逐行上传软件帧的原始 YUV 数据，保留位深和行跨度。
    void upload(const videoFrame &frame);
    struct resources;
    QScopedPointer<resources> mData;
};

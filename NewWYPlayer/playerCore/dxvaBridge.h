#pragma once
#include <QScopedPointer>
#include <QSharedPointer>

struct videoFrame;
struct sharedSurface;

/// 在调度线程把 DXVA2 表面转换到 D3D9Ex 和 D3D11 共用的 RGB 纹理。
class dxvaBridge final {
public:
    /// 按 Qt 设备的适配器 LUID 寻找相同的 D3D9Ex 适配器。
    explicit dxvaBridge(void *qtDevice);
    /// 释放调度线程的处理器，仍被显示的表面由帧持有。
    ~dxvaBridge();
    /// 返回供 FFmpeg 选择设备的 D3D9 适配器序号。
    int adapterIndex() const;
    /// 转换一帧并在 D3D9 完成写入后交付共享纹理。
    QSharedPointer<sharedSurface> convert(const videoFrame &frame);
    /// 取得 D3D11 打开的同一块显存，不回读系统内存。
    static void *texture(const sharedSurface &surface);
    /// 在 D3D11 读取命令之后插入完成标记，防止跨设备覆盖。
    static void markRead(sharedSurface &surface);
private:
    struct resources;
    QScopedPointer<resources> mData;
};

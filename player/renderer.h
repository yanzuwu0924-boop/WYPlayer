#pragma once
#include <QWindow>
#include <windows.h>
#include <memory>
#include <stdexcept>
extern "C" {
#include <libavutil/hwcontext.h>
}

/// 播放器支持的软硬件解码后端，每个后端对应独立的渲染路径。
enum class decoderBackend { d3d11, dxva2, cuda, d3d12, software };

/// 播放线程使用的帧渲染接口，具体渲染器分别接收硬件帧或软件帧。
class videoRenderer {
public:
    /// 允许通过渲染接口释放具体后端的资源。
    virtual ~videoRenderer();
    /// 返回传给 FFmpeg 的硬件设备标识，空值表示使用默认设备。
    virtual QByteArray deviceName() const;
    /// 将指定的解码帧呈现到目标窗口，由具体渲染器校验帧类型。
    virtual void present(const AVFrame &frame) = 0;
};

/// 为指定窗口创建匹配解码后端的 Direct3D 渲染器。
std::unique_ptr<videoRenderer> directRenderer(decoderBackend backend, HWND window);
/// 为指定 OpenGL 窗口创建 CUDA 互操作渲染器。
std::unique_ptr<videoRenderer> cudaRenderer(QWindow *window);

#pragma once

#include "renderer.h"
#include <cuda.h>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QOpenGLShaderProgram>
#include <QOpenGLVertexArrayObject>

/// 在当前线程临时切换 CUDA 上下文，并在离开作用域时恢复。
struct cudaContextScope {
    /// 将指定 CUDA 上下文压入当前线程的上下文栈。
    explicit cudaContextScope(CUcontext context);
    /// 弹出本次压入的上下文并恢复先前上下文。
    ~cudaContextScope();
};

/// 使用 CUDA 与 OpenGL 互操作纹理，在显卡上转换和显示解码帧。
class cudaGlRenderer final : public videoRenderer {
public:
    /// 为目标窗口创建 OpenGL 上下文和着色程序，并选取匹配的 CUDA 设备。
    explicit cudaGlRenderer(QWindow *window);
    /// 释放互操作资源及当前 OpenGL 上下文的绑定。
    ~cudaGlRenderer() override;
    /// 返回传给 FFmpeg 的硬件设备标识，空值表示使用默认设备。
    QByteArray deviceName() const override;
    /// 将指定的硬件解码帧呈现到目标窗口。
    void present(const AVFrame &f) override;

private:
    /// 注销 CUDA 图形资源并释放输入平面纹理。
    void releasePlanes();
    /// 按解码帧尺寸和像素格式分配并注册平面纹理。
    void allocate(const AVFrame &f, AVPixelFormat format);
    QWindow *mWindow;
    QOpenGLContext mGl;
    QOpenGLFunctions *mApi = nullptr;
    QOpenGLShaderProgram mProgram;
    QOpenGLVertexArrayObject mVao;
    CUdevice mDevice = 0;
    CUcontext mCuda = nullptr;
    CUevent mCopyDone = nullptr;
    AVBufferRef *mDeviceRef = nullptr;
    GLuint mTextures[2]{};
    CUgraphicsResource mResources[2]{};
    QSize mSize;
    AVPixelFormat mFormat = AV_PIX_FMT_NONE;
};

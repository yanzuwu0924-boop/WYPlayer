#include "cudaGlRenderer.h"
#include <cudaGL.h>
#include <QLibrary>
extern "C" {
#include <libavutil/hwcontext_cuda.h>
}

namespace {
void check(CUresult result, const char *operation) {
    if (result == CUDA_SUCCESS) return;
    const char *detail = nullptr;
    cuGetErrorString(result, &detail);
    throw std::runtime_error(std::string(operation) + " · " + (detail ? detail : "CUDA error"));
}

const char *vertex = R"(#version 330 core
out vec2 uv;
void main() {
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    uv = vec2(p.x, 1.0 - p.y);
    gl_Position = vec4(2.0 * p - 1.0, 0.0, 1.0);
})";
const char *fragment = R"(#version 330 core
in vec2 uv;
out vec4 color;
uniform sampler2D yPlane, uvPlane;
uniform vec4 levels;
uniform vec2 weights;
void main() {
    float y = (texture(yPlane, uv).r - levels.x) * levels.y;
    vec2 c = (texture(uvPlane, uv).rg - levels.z) * levels.w;
    float r = y + 2.0 * (1.0 - weights.x) * c.y;
    float b = y + 2.0 * (1.0 - weights.y) * c.x;
    float g = (y - weights.x * r - weights.y * b) / (1.0 - weights.x - weights.y);
    color = vec4(r, g, b, 1.0);
})";
}

cudaContextScope::cudaContextScope(CUcontext context) {
    check(cuCtxPushCurrent(context), "cuCtxPushCurrent");
}

cudaContextScope::~cudaContextScope() {
    CUcontext previous; cuCtxPopCurrent(&previous);
}

void cudaGlRenderer::releasePlanes() {
    for (auto &resource : mResources) {
        if (resource) cuGraphicsUnregisterResource(resource);
        resource = nullptr;
    }
    mApi->glDeleteTextures(2, mTextures);
    mTextures[0] = mTextures[1] = 0;
}

void cudaGlRenderer::allocate(const AVFrame &f, AVPixelFormat format) {
    releasePlanes();
    bool wide = format == AV_PIX_FMT_P010LE;
    mApi->glGenTextures(2, mTextures);
    for (int i = 0; i < 2; ++i) {
        mApi->glBindTexture(GL_TEXTURE_2D, mTextures[i]);
        mApi->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        mApi->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        mApi->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        mApi->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        mApi->glTexImage2D(GL_TEXTURE_2D, 0, i ? (wide ? GL_RG16 : GL_RG8) : (wide ? GL_R16 : GL_R8),
            i ? (f.width + 1) / 2 : f.width, i ? (f.height + 1) / 2 : f.height, 0,
            i ? GL_RG : GL_RED, wide ? GL_UNSIGNED_SHORT : GL_UNSIGNED_BYTE, nullptr);
        check(cuGraphicsGLRegisterImage(&mResources[i], mTextures[i], GL_TEXTURE_2D,
                CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD), "cuGraphicsGLRegisterImage");
    }
    mSize = QSize(f.width, f.height);
    mFormat = format;
}

cudaGlRenderer::cudaGlRenderer(QWindow *window) : mWindow(window) {
    mGl.setFormat(window->format());
    if (!mGl.create() || !mGl.makeCurrent(window) || mGl.isOpenGLES())
        throw std::runtime_error("无法创建桌面 OpenGL 上下文");
    mApi = mGl.functions();
    if (!mProgram.addShaderFromSourceCode(QOpenGLShader::Vertex, vertex) ||
        !mProgram.addShaderFromSourceCode(QOpenGLShader::Fragment, fragment) ||
        !mProgram.link() || !mProgram.bind())
        throw std::runtime_error(mProgram.log().toStdString());
    if (!mVao.create()) throw std::runtime_error("创建 OpenGL 顶点数组失败");
    mVao.bind();
    mProgram.setUniformValue("yPlane", 0);
    mProgram.setUniformValue("uvPlane", 1);
    QLibrary driver(QStringLiteral("nvcuda"));
    if (!driver.load()) throw std::runtime_error("无法载入 NVIDIA CUDA 驱动");
    check(cuInit(0), "cuInit");
    unsigned count = 0;
    check(cuGLGetDevices(&count, &mDevice, 1, CU_GL_DEVICE_LIST_CURRENT_FRAME), "cuGLGetDevices");
    if (!count) throw std::runtime_error("OpenGL 窗口没有可互操作的 NVIDIA 设备");
}

cudaGlRenderer::~cudaGlRenderer() {
    if (mCuda && cuCtxPushCurrent(mCuda) == CUDA_SUCCESS) {
        if (mCopyDone) { cuEventSynchronize(mCopyDone); cuEventDestroy(mCopyDone); }
        releasePlanes();
        CUcontext previous;
        cuCtxPopCurrent(&previous);
    }
    av_buffer_unref(&mDeviceRef);
}

QByteArray cudaGlRenderer::deviceName() const {
    return QByteArray::number(mDevice);
}

void cudaGlRenderer::present(const AVFrame &f) {
    auto *frames = reinterpret_cast<AVHWFramesContext *>(f.hw_frames_ctx->data);
    auto *hw = static_cast<AVCUDADeviceContext *>(frames->device_ctx->hwctx);
    auto format = frames->sw_format;
    if (format != AV_PIX_FMT_NV12 && format != AV_PIX_FMT_P010LE)
        throw std::runtime_error("CUDA 渲染当前支持 NV12 和 P010");
    cudaContextScope active(hw->cuda_ctx);
    mCuda = hw->cuda_ctx;
    if (!mDeviceRef) {
        mDeviceRef = av_buffer_ref(frames->device_ref);
        if (!mDeviceRef) throw std::bad_alloc();
    }
    if (!mCopyDone) check(cuEventCreate(&mCopyDone, CU_EVENT_DISABLE_TIMING), "cuEventCreate");
    if (mSize != QSize(f.width, f.height) || format != mFormat) allocate(f, format);
    check(cuGraphicsMapResources(2, mResources, hw->stream), "cuGraphicsMapResources");
    CUresult status = CUDA_SUCCESS;
    for (int i = 0; i < 2 && status == CUDA_SUCCESS; ++i) {
        CUDA_MEMCPY2D copy{};
        copy.srcMemoryType = CU_MEMORYTYPE_DEVICE;
        copy.srcDevice = reinterpret_cast<CUdeviceptr>(f.data[i]);
        copy.srcPitch = f.linesize[i];
        copy.dstMemoryType = CU_MEMORYTYPE_ARRAY;
        copy.WidthInBytes = (i ? 2 * ((f.width + 1) / 2) : f.width) * (format == AV_PIX_FMT_P010LE ? 2 : 1);
        copy.Height = i ? (f.height + 1) / 2 : f.height;
        status = cuGraphicsSubResourceGetMappedArray(&copy.dstArray, mResources[i], 0, 0);
        if (status == CUDA_SUCCESS) status = cuMemcpy2DAsync(&copy, hw->stream);
    }
    auto unmapped = cuGraphicsUnmapResources(2, mResources, hw->stream);
    // Decode may recycle the source as soon as present returns; finish its GPU reads first.
    auto recorded = cuEventRecord(mCopyDone, hw->stream);
    auto copied = recorded == CUDA_SUCCESS ? cuEventSynchronize(mCopyDone) : cuStreamSynchronize(hw->stream);
    check(recorded, "cuEventRecord");
    check(copied, "CUDA 等待源帧复制完成");
    check(status, "CUDA 纹理更新");
    check(unmapped, "cuGraphicsUnmapResources");
    for (int i = 0; i < 2; ++i) {
        mApi->glActiveTexture(GL_TEXTURE0 + i);
        mApi->glBindTexture(GL_TEXTURE_2D, mTextures[i]);
    }
    bool full = f.color_range == AVCOL_RANGE_JPEG;
    float unit = format == AV_PIX_FMT_P010LE ? 256.f / 65535.f : 1.f / 255.f;
    float span = format == AV_PIX_FMT_P010LE ? 1023.f / 4.f : 255.f;
    mProgram.setUniformValue("levels", QVector4D(full ? 0.f : 16 * unit, 1.f / ((full ? span : 219) * unit),
                              128 * unit, 1.f / ((full ? span : 224) * unit)));
    auto weights = f.colorspace == AVCOL_SPC_BT709 ? QVector2D(.2126f, .0722f) : QVector2D(.299f, .114f);
    if (f.colorspace == AVCOL_SPC_BT2020_NCL) weights = QVector2D(.2627f, .0593f);
    mProgram.setUniformValue("weights", weights);
    RECT rect{};
    GetClientRect(reinterpret_cast<HWND>(mWindow->winId()), &rect);
    mApi->glViewport(0, 0, rect.right, rect.bottom);
    mApi->glDrawArrays(GL_TRIANGLES, 0, 3);
    mGl.swapBuffers(mWindow);
}

std::unique_ptr<videoRenderer> cudaRenderer(QWindow *window) { return std::make_unique<cudaGlRenderer>(window); }

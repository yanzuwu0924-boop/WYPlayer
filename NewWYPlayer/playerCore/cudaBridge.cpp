#include "cudaBridge.h"
#include "d3d11PlaneRenderer.h"
#include "videoShader.h"
#include <QString>
#ifdef WY_HAS_CUDA
#include <QLibrary>
#include <QScopeGuard>
#include <d3d11.h>
#include <cuda.h>
#include <cudaD3D11.h>
extern "C" {
#include <libavutil/frame.h>
#include <libavutil/hwcontext.h>
#include <libavutil/hwcontext_cuda.h>
}

namespace {
void checkCuda(CUresult result, const char *step) {
    if (result == CUDA_SUCCESS) return;
    const char *error = nullptr;
    cuGetErrorString(result, &error);
    throw QStringLiteral("CUDA %1 · %2").arg(QString::fromLatin1(step),
        error ? QString::fromLatin1(error) : QString::number(int(result)));
}

// 每个槽独立保留设备上下文，换片和关闭后最后一帧仍可安全释放。
struct registeredPlanes {
    videoPlanes planes;
    AVBufferRef *device = nullptr;
    CUcontext context = nullptr;
    CUgraphicsResource handles[2]{};
    ~registeredPlanes();
};

registeredPlanes::~registeredPlanes() {
    if (context && cuCtxPushCurrent(context) == CUDA_SUCCESS) {
        for (auto handle : handles) if (handle) cuGraphicsUnregisterResource(handle);
        CUcontext previous;
        cuCtxPopCurrent(&previous);
    }
    av_buffer_unref(&device);
}
}

struct cudaBridge::resources {
    ID3D11Device *device = nullptr;
    QSharedPointer<registeredPlanes> pool[3];
    QWeakPointer<AVFrame> uploaded;
    int current = -1;
};

cudaBridge::cudaBridge(ID3D11Device *device) : mData(new resources) {
    mData->device = device;
}

int cudaBridge::adapterIndex(ID3D11Device *device) {
    QLibrary driver(QStringLiteral("nvcuda"));
    if (!driver.load()) throw QStringLiteral("无法加载 NVIDIA CUDA 驱动");
    checkCuda(cuInit(0), "cuInit");
    IDXGIDevice *dxgi = nullptr;
    checkGraphics(device->QueryInterface(IID_PPV_ARGS(&dxgi)), "CUDA DXGI device");
    const auto releaseDevice = qScopeGuard([&] { dxgi->Release(); });
    IDXGIAdapter *adapter = nullptr;
    checkGraphics(dxgi->GetAdapter(&adapter), "CUDA DXGI adapter");
    const auto releaseAdapter = qScopeGuard([&] { adapter->Release(); });
    CUdevice index = -1;
    checkCuda(cuD3D11GetDevice(&index, adapter), "Qt D3D11 adapter");
    return index;
}

const videoPlanes &cudaBridge::prepare(const videoFrame &frame) {
    auto &r = *mData;
    if (r.current >= 0 && r.uploaded.toStrongRef() == frame.surface) return r.pool[r.current]->planes;
    const auto &f = *frame.surface;
    const auto *hw = reinterpret_cast<AVHWFramesContext *>(f.hw_frames_ctx->data);
    auto *cuda = static_cast<AVCUDADeviceContext *>(hw->device_ctx->hwctx);
    checkCuda(cuCtxPushCurrent(cuda->cuda_ctx), "push");
    const auto pop = qScopeGuard([] { CUcontext previous; cuCtxPopCurrent(&previous); });
    // 注册和映射都会进入 D3D11 驱动，不能与 Qt 的 Present 并发执行。
    const int next = (r.current + 1) % 3;
    auto &item = r.pool[next];
    if (!item || item->context != cuda->cuda_ctx ||
        item->planes.size != QSize(f.width, f.height) || item->planes.wide != frame.tenBit) {
        auto fresh = QSharedPointer<registeredPlanes>::create();
        fresh->device = av_buffer_ref(hw->device_ref);
        if (!fresh->device) throw QStringLiteral("无法保留 CUDA 设备");
        fresh->context = cuda->cuda_ctx;
        fresh->planes.create(r.device, frame, false);
        for (int i = 0; i < 2; ++i)
            checkCuda(cuGraphicsD3D11RegisterResource(&fresh->handles[i], fresh->planes.textures[i].data(),
                                                       CU_GRAPHICS_REGISTER_FLAGS_NONE), "register plane");
        item = fresh;
    }
    checkCuda(cuGraphicsMapResources(2, item->handles, cuda->stream), "map");
    auto unmap = qScopeGuard([&] { cuGraphicsUnmapResources(2, item->handles, cuda->stream); });
    for (int i = 0; i < 2; ++i) {
        const QSize size = item->planes.planeSize(i);
        CUDA_MEMCPY2D transfer{};
        transfer.srcMemoryType = CU_MEMORYTYPE_DEVICE;
        transfer.srcDevice = reinterpret_cast<CUdeviceptr>(f.data[i]);
        transfer.srcPitch = f.linesize[i];
        transfer.dstMemoryType = CU_MEMORYTYPE_ARRAY;
        transfer.WidthInBytes = size.width() * (i ? 2 : 1) * (frame.tenBit ? 2 : 1);
        transfer.Height = size.height();
        checkCuda(cuGraphicsSubResourceGetMappedArray(&transfer.dstArray, item->handles[i], 0, 0), "plane");
        checkCuda(cuMemcpy2DAsync(&transfer, cuda->stream), "copy plane");
    }
    unmap.dismiss();
    checkCuda(cuGraphicsUnmapResources(2, item->handles, cuda->stream), "unmap");
    checkCuda(cuStreamSynchronize(cuda->stream), "copy completion");
    r.current = next;
    r.uploaded = frame.surface;
    return item->planes;
}
#else
struct cudaBridge::resources {};
cudaBridge::cudaBridge(ID3D11Device *) { throw QStringLiteral("构建时未找到 CUDA Toolkit"); }
int cudaBridge::adapterIndex(ID3D11Device *) { throw QStringLiteral("构建时未找到 CUDA Toolkit"); }
const videoPlanes &cudaBridge::prepare(const videoFrame &) { throw QStringLiteral("构建时未找到 CUDA Toolkit"); }
#endif

cudaBridge::~cudaBridge() = default;

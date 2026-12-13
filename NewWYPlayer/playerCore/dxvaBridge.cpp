#include "dxvaBridge.h"
#include "videoFrameAdapter.h"
#include <QThread>
#include <QElapsedTimer>
#include <QSemaphore>
#include <QSize>
#include <d3d11.h>
#include <d3d9.h>
#include <initguid.h>
#include <dxva2api.h>
extern "C" {
#include <libavutil/frame.h>
}

namespace {
void check(HRESULT result, const char *step) {
    if (FAILED(result)) throw QStringLiteral("%1 · 0x%2").arg(QString::fromLatin1(step))
        .arg(quint32(result), 8, 16, QChar('0'));
}

template<class T> QSharedPointer<T> own(T *value) {
    return QSharedPointer<T>(value, [](T *p) { if (p) p->Release(); });
}

template<class F> void waitForGpu(F poll, const char *step) {
    QElapsedTimer elapsed;
    elapsed.start();
    for (;;) {
        const auto hr = poll();
        if (hr == S_OK) return;
        check(hr, step);
        if (elapsed.elapsed() > 2000 || QThread::currentThread()->isInterruptionRequested())
            throw QString::fromLatin1(step) + " 超时或中断";
        QThread::yieldCurrentThread();
    }
}
}

struct sharedTexture {
    QSharedPointer<IDirect3DTexture9> texture9;
    QSharedPointer<IDirect3DSurface9> target;
    QSharedPointer<ID3D11Texture2D> texture11;
    QSharedPointer<ID3D11DeviceContext> context;
    QSharedPointer<ID3D11Query> readDone;
    QSemaphore available{1};
    bool wasRead = false;
};

/// 在整帧及其引用离开 UI 和队列后归还共享纹理。
struct sharedSurface {
    QSharedPointer<sharedTexture> slot;
    ~sharedSurface();
};

sharedSurface::~sharedSurface() {
    if (slot) slot->available.release();
}

struct dxvaBridge::resources {
    int index = -1;
    ID3D11Device *device = nullptr;
    QSharedPointer<ID3D11DeviceContext> context;
    QSharedPointer<IDirect3DDevice9> device9;
    QSharedPointer<IDirectXVideoProcessor> processor;
    QSharedPointer<IDirect3DQuery9> written;
    QList<QSharedPointer<sharedTexture>> pool;
    int nextSlot = 0;
    QSize size;
    DXVA2_ExtendedFormat color{};
    D3DFORMAT input = D3DFMT_UNKNOWN;
};

dxvaBridge::dxvaBridge(void *qtDevice) : mData(new resources) {
    auto &r = *mData;
    r.device = static_cast<ID3D11Device *>(qtDevice);
    IDXGIDevice *dxgi = nullptr;
    check(r.device->QueryInterface(IID_PPV_ARGS(&dxgi)), "Query DXGI device");
    IDXGIAdapter *adapter = nullptr;
    check(own(dxgi)->GetAdapter(&adapter), "GetAdapter");
    DXGI_ADAPTER_DESC desc{};
    check(own(adapter)->GetDesc(&desc), "DXGI adapter description");
    IDirect3D9Ex *api = nullptr;
    check(Direct3DCreate9Ex(D3D_SDK_VERSION, &api), "Direct3DCreate9Ex");
    auto d3d = own(api);
    for (UINT i = 0; i < d3d->GetAdapterCount(); ++i) {
        LUID id{};
        if (SUCCEEDED(d3d->GetAdapterLUID(i, &id)) && id.LowPart == desc.AdapterLuid.LowPart &&
            id.HighPart == desc.AdapterLuid.HighPart) {
            r.index = int(i);
            break;
        }
    }
    if (r.index < 0) throw QStringLiteral("Qt 所在显卡没有对应的 D3D9Ex 设备");
    ID3D11DeviceContext *context = nullptr;
    r.device->GetImmediateContext(&context);
    r.context = own(context);
}

dxvaBridge::~dxvaBridge() = default;
int dxvaBridge::adapterIndex() const { return mData->index; }

QSharedPointer<sharedSurface> dxvaBridge::convert(const videoFrame &frame) {
    auto &r = *mData;
    const auto &f = *frame.surface;
    auto *source = reinterpret_cast<IDirect3DSurface9 *>(f.data[3]);
    if (!source) throw QStringLiteral("缺少 DXVA2 表面");
    D3DSURFACE_DESC surface{};
    check(source->GetDesc(&surface), "DXVA2 surface");
    const auto expected = frame.tenBit ? MAKEFOURCC('P','0','1','0') : MAKEFOURCC('N','V','1','2');
    if (DWORD(surface.Format) != expected) throw QStringLiteral("DXVA2 解码表面格式不符");
    if (!r.device9) {
        IDirect3DDevice9 *device = nullptr;
        check(source->GetDevice(&device), "DXVA2 device");
        r.device9 = own(device);
        D3DDEVICE_CREATION_PARAMETERS parameters{};
        check(device->GetCreationParameters(&parameters), "D3D9 GetCreationParameters");
        if (!(parameters.BehaviorFlags & D3DCREATE_MULTITHREADED))
            throw QStringLiteral("DXVA2 跨线程解码需要多线程 D3D9 设备");
        IDirect3DQuery9 *event = nullptr;
        check(device->CreateQuery(D3DQUERYTYPE_EVENT, &event), "D3D9 event");
        r.written = own(event);
    }
    DXVA2_ExtendedFormat color{};
    color.SampleFormat = DXVA2_SampleProgressiveFrame;
    color.NominalRange = f.color_range == AVCOL_RANGE_JPEG ? DXVA2_NominalRange_0_255 : DXVA2_NominalRange_16_235;
    color.VideoTransferMatrix = (f.colorspace == AVCOL_SPC_BT709 ||
        (f.colorspace == AVCOL_SPC_UNSPECIFIED && f.height >= 720))
        ? DXVA2_VideoTransferMatrix_BT709 : DXVA2_VideoTransferMatrix_BT601;
    const QSize size(f.width, f.height);
    const auto output = frame.tenBit ? D3DFMT_A2B10G10R10 : D3DFMT_X8R8G8B8;
    if (r.size != size || r.color.value != color.value || r.input != surface.Format) {
        r.pool.clear();
        r.nextSlot = 0;
        IDirectXVideoProcessorService *service = nullptr;
        check(DXVA2CreateVideoService(r.device9.data(), IID_PPV_ARGS(&service)), "DXVA2 processor service");
        auto owner = own(service);
        DXVA2_VideoDesc desc{};
        desc.SampleWidth = f.width;
        desc.SampleHeight = f.height;
        desc.SampleFormat = color;
        desc.Format = surface.Format;
        desc.InputSampleFreq = desc.OutputFrameFreq = {UINT(qRound(frame.fps * 1000)), 1000};
        IDirectXVideoProcessor *proc = nullptr;
        check(service->CreateVideoProcessor(DXVA2_VideoProcProgressiveDevice, &desc, output, 0, &proc),
              "DXVA2 processor");
        r.processor = own(proc);
        r.size = size;
        r.color = color;
        r.input = surface.Format;
    }
    // 跳转或最小化时当前帧可能被长期保留，轮询池中所有空闲槽。
    constexpr int poolSize = 3;
    if (r.pool.size() < poolSize) {
        auto slot = QSharedPointer<sharedTexture>::create();
        slot->context = r.context;
        HANDLE handle = nullptr;
        IDirect3DTexture9 *tex = nullptr;
        check(r.device9->CreateTexture(f.width, f.height, 1, D3DUSAGE_RENDERTARGET, output,
                                      D3DPOOL_DEFAULT, &tex, &handle), "D3D9 shared texture");
        slot->texture9 = own(tex);
        IDirect3DSurface9 *target = nullptr;
        check(tex->GetSurfaceLevel(0, &target), "D3D9 texture surface");
        slot->target = own(target);
        ID3D11Texture2D *imported = nullptr;
        check(r.device->OpenSharedResource(handle, IID_PPV_ARGS(&imported)), "D3D11 OpenSharedResource");
        slot->texture11 = own(imported);
        D3D11_QUERY_DESC query{D3D11_QUERY_EVENT, 0};
        ID3D11Query *event = nullptr;
        check(r.device->CreateQuery(&query, &event), "D3D11 read fence");
        slot->readDone = own(event);
        r.nextSlot = r.pool.size();
        r.pool.append(slot);
    }
    auto lease = QSharedPointer<sharedSurface>::create();
    for (int i = 0; i < r.pool.size(); ++i) {
        const auto &candidate = r.pool.at(r.nextSlot);
        r.nextSlot = (r.nextSlot + 1) % r.pool.size();
        if (candidate->available.tryAcquire()) {
            lease->slot = candidate;
            break;
        }
    }
    const auto &slot = lease->slot;
    if (!slot) throw QStringLiteral("共享纹理引用未释放");
    if (slot->wasRead) {
        waitForGpu([&]{ return r.context->GetData(slot->readDone.data(), nullptr, 0, 0); }, "D3D11 read");
        slot->wasRead = false;
    }
    DXVA2_VideoSample sample{};
    sample.End = qRound64(10000000 / frame.fps);
    sample.SampleFormat = color;
    sample.SrcSurface = source;
    sample.SrcRect = sample.DstRect = {0, 0, f.width, f.height};
    sample.PlanarAlpha = DXVA2_Fixed32OpaqueAlpha();
    DXVA2_VideoProcessBltParams blt{};
    blt.TargetRect = sample.DstRect;
    blt.BackgroundColor.Alpha = 0xffff;
    blt.BackgroundColor.Y = 0x1000;
    blt.BackgroundColor.Cb = blt.BackgroundColor.Cr = 0x8000;
    blt.DestFormat.SampleFormat = DXVA2_SampleProgressiveFrame;
    blt.DestFormat.NominalRange = DXVA2_NominalRange_0_255;
    blt.Alpha = blt.ProcAmpValues.Contrast = blt.ProcAmpValues.Saturation = DXVA2_Fixed32OpaqueAlpha();
    check(r.processor->VideoProcessBlt(slot->target.data(), &blt, &sample, 1, nullptr), "DXVA2 VideoProcessBlt");
    check(r.written->Issue(D3DISSUE_END), "D3D9 signal");
    waitForGpu([&]{ return r.written->GetData(nullptr, 0, D3DGETDATA_FLUSH); }, "D3D9 write");
    return lease;
}

void *dxvaBridge::texture(const sharedSurface &surface) { return surface.slot->texture11.data(); }

void dxvaBridge::markRead(sharedSurface &surface) {
    surface.slot->context->End(surface.slot->readDone.data());
    surface.slot->wasRead = true;
}

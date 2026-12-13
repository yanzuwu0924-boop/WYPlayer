#include "videoFrameAdapter.h"
#include "dxvaBridge.h"
#include "playerError.h"
#include <d3d11.h>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/hwcontext_d3d11va.h>
}

QSharedPointer<ID3D11Device> videoFrameAdapter::retainDevice(void *device) {
    auto *dev = static_cast<ID3D11Device *>(device);
    dev->AddRef();
    return QSharedPointer<ID3D11Device>(dev, [](ID3D11Device *p) { p->Release(); });
}

videoFrameAdapter::videoFrameAdapter(decoderBackend backend, ID3D11Device *device, AVCodecContext &codec) {
    const auto type = backend == decoderBackend::dxva2 ? AV_HWDEVICE_TYPE_DXVA2 : AV_HWDEVICE_TYPE_D3D11VA;
    bool supported = false;
    for (int i = 0; const auto *config = avcodec_get_hw_config(codec.codec, i); ++i) {
        if (config->device_type == type && (config->methods & AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX)) {
            supported = true;
            break;
        }
    }
    if (!supported) throw playerError(QStringLiteral("所选后端不支持此视频编码"));
    codec.get_format = [](AVCodecContext *context, const AVPixelFormat *formats) {
        const auto *hw = reinterpret_cast<const AVHWDeviceContext *>(context->hw_device_ctx->data);
        const auto wanted = hw->type == AV_HWDEVICE_TYPE_DXVA2 ? AV_PIX_FMT_DXVA2_VLD : AV_PIX_FMT_D3D11;
        for (; *formats != AV_PIX_FMT_NONE; ++formats)
            if (*formats == wanted) return wanted;
        return AV_PIX_FMT_NONE;
    };
    if (backend == decoderBackend::dxva2) {
        mBridge.reset(new dxvaBridge(device));
        const auto index = QByteArray::number(mBridge->adapterIndex());
        if (av_hwdevice_ctx_create(&codec.hw_device_ctx, AV_HWDEVICE_TYPE_DXVA2, index.constData(), nullptr, 0) < 0)
            throw playerError(QStringLiteral("无法在 Qt 所用显卡上创建 DXVA2 设备"));
    } else {
        codec.hw_device_ctx = av_hwdevice_ctx_alloc(AV_HWDEVICE_TYPE_D3D11VA);
        if (!codec.hw_device_ctx) throw playerError(QStringLiteral("无法分配 D3D11VA 设备"));
        auto *hw = reinterpret_cast<AVHWDeviceContext *>(codec.hw_device_ctx->data);
        auto *native = static_cast<AVD3D11VADeviceContext *>(hw->hwctx);
        device->AddRef();
        native->device = device;
        if (av_hwdevice_ctx_init(codec.hw_device_ctx) < 0)
            throw playerError(QStringLiteral("无法在 Qt 设备上初始化 D3D11VA"));
    }
}

videoFrameAdapter::~videoFrameAdapter() = default;

bool videoFrameAdapter::accepts(const AVFrame &frame) const {
    return frame.hw_frames_ctx && frame.format == (mBridge ? AV_PIX_FMT_DXVA2_VLD : AV_PIX_FMT_D3D11);
}

videoFrame videoFrameAdapter::prepare(AVFrame &source, double fps, quint64 generation) {
    const auto format = reinterpret_cast<AVHWFramesContext *>(source.hw_frames_ctx->data)->sw_format;
    if (format != AV_PIX_FMT_NV12 && format != AV_PIX_FMT_P010LE)
        throw playerError(QStringLiteral("仅支持 NV12 和 P010 硬件表面"));
    videoFrame frame;
    AVFrame *ref = av_frame_alloc();
    if (!ref) throw playerError(QStringLiteral("无法保留硬件帧"));
    av_frame_move_ref(ref, &source);
    frame.surface.reset(ref, [](AVFrame *f) { av_frame_free(&f); });
    frame.tenBit = format == AV_PIX_FMT_P010LE;
    frame.fps = fps;
    frame.generation = generation;
    if (mBridge) frame.shared = mBridge->convert(frame);
    return frame;
}

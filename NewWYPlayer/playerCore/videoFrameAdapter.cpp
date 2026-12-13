#include "videoFrameAdapter.h"
#include "cudaBridge.h"
#include "dxvaBridge.h"
#include "playerError.h"
#include "softwareVideoConverter.h"
#include <d3d11.h>
#include <d3d12.h>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/hwcontext_d3d11va.h>
#include <libavutil/hwcontext_d3d12va.h>
#include <libavutil/pixdesc.h>
}

decoderBackend savedBackend(int index) {
#ifndef WY_HAS_CUDA
    if (index == int(decoderBackend::cuda)) return decoderBackend::dxva2;
#endif
    return index >= 0 && index <= int(decoderBackend::painter)
        ? decoderBackend(index) : decoderBackend::dxva2;
}

bool usesSoftwareDecoder(decoderBackend backend) {
    return backend == decoderBackend::software || backend == decoderBackend::painter;
}

bool usesD3d12(decoderBackend backend) {
    return backend == decoderBackend::d3d12va;
}

QString backendLabel(decoderBackend backend) {
    switch (backend) {
    case decoderBackend::d3d11va: return QStringLiteral("D3D11VA / D3D11");
    case decoderBackend::dxva2: return QStringLiteral("DXVA2 / D3D9 / D3D11");
    case decoderBackend::cuda: return QStringLiteral("CUDA / D3D11");
    case decoderBackend::d3d12va: return QStringLiteral("D3D12VA / D3D12");
    case decoderBackend::software: return QStringLiteral("软件解码 / D3D11");
    case decoderBackend::painter: return QStringLiteral("软件解码 / QPainter");
    }
    return {};
}

namespace {
AVPixelFormat hardwareFormat(AVHWDeviceType type) {
    switch (type) {
    case AV_HWDEVICE_TYPE_D3D11VA: return AV_PIX_FMT_D3D11;
    case AV_HWDEVICE_TYPE_DXVA2: return AV_PIX_FMT_DXVA2_VLD;
    case AV_HWDEVICE_TYPE_CUDA: return AV_PIX_FMT_CUDA;
    case AV_HWDEVICE_TYPE_D3D12VA: return AV_PIX_FMT_D3D12;
    default: return AV_PIX_FMT_NONE;
    }
}

AVPixelFormat chooseFormat(AVCodecContext *codec, const AVPixelFormat *formats) {
    if (!codec->hw_device_ctx) {
        for (; *formats != AV_PIX_FMT_NONE; ++formats) {
            const auto *desc = av_pix_fmt_desc_get(*formats);
            if (desc && !(desc->flags & AV_PIX_FMT_FLAG_HWACCEL)) return *formats;
        }
        return AV_PIX_FMT_NONE;
    }
    const auto *hw = reinterpret_cast<const AVHWDeviceContext *>(codec->hw_device_ctx->data);
    const auto wanted = hardwareFormat(hw->type);
    while (*formats != AV_PIX_FMT_NONE && *formats != wanted) ++formats;
    if (*formats != AV_PIX_FMT_D3D12) return *formats;

    AVBufferRef *frames = nullptr;
    if (avcodec_get_hw_frames_parameters(codec, codec->hw_device_ctx, wanted, &frames) < 0)
        return AV_PIX_FMT_NONE;
    auto *pool = reinterpret_cast<AVHWFramesContext *>(frames->data);
    auto *native = static_cast<AVD3D12VAFramesContext *>(pool->hwctx);
    native->flags = D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS;
    if (av_hwframe_ctx_init(frames) < 0) {
        av_buffer_unref(&frames);
        return AV_PIX_FMT_NONE;
    }
    av_buffer_unref(&codec->hw_frames_ctx);
    codec->hw_frames_ctx = frames;
    return wanted;
}

AVHWDeviceType deviceType(decoderBackend backend) {
    switch (backend) {
    case decoderBackend::d3d11va: return AV_HWDEVICE_TYPE_D3D11VA;
    case decoderBackend::dxva2: return AV_HWDEVICE_TYPE_DXVA2;
    case decoderBackend::d3d12va: return AV_HWDEVICE_TYPE_D3D12VA;
    case decoderBackend::cuda: return AV_HWDEVICE_TYPE_CUDA;
    default: return AV_HWDEVICE_TYPE_NONE;
    }
}

bool supportsDevice(const AVCodec &decoder, AVHWDeviceType type) {
    const auto format = hardwareFormat(type);
    for (int i = 0; const auto *config = avcodec_get_hw_config(&decoder, i); ++i) {
        if (config->device_type == type && config->pix_fmt == format
            && (config->methods & AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX))
            return true;
    }
    return false;
}
}

const AVCodec *videoFrameAdapter::selectDecoder(decoderBackend backend, const AVCodec &preferred) {
    if (usesSoftwareDecoder(backend)) return &preferred;
    const auto type = deviceType(backend);
    if (supportsDevice(preferred, type)) return &preferred;

    // 同一编码可能默认选中纯软解实现（例如 AV1 的 libdav1d）。只在打开时查找替代实现。
    void *iterator = nullptr;
    while (const auto *candidate = av_codec_iterate(&iterator)) {
        if (candidate == &preferred || candidate->id != preferred.id || !av_codec_is_decoder(candidate))
            continue;
        if (supportsDevice(*candidate, type)) return candidate;
    }
    throw playerError(QStringLiteral("当前播放方案不支持 %1 编码。请在设置中尝试软件解码。")
                      .arg(QString::fromLatin1(avcodec_get_name(preferred.id)).toUpper()));
}

QSharedPointer<IUnknown> videoFrameAdapter::retainDevice(void *device, decoderBackend backend) {
    IUnknown *dev = usesD3d12(backend)
        ? static_cast<IUnknown *>(static_cast<ID3D12Device *>(device))
        : static_cast<IUnknown *>(static_cast<ID3D11Device *>(device));
    dev->AddRef();
    return QSharedPointer<IUnknown>(dev, [](IUnknown *p) { p->Release(); });
}

QString videoFrameAdapter::deviceFailure(IUnknown *device, decoderBackend backend) {
    if (!device) return {};
    const HRESULT reason = usesD3d12(backend)
        ? static_cast<ID3D12Device *>(device)->GetDeviceRemovedReason()
        : static_cast<ID3D11Device *>(device)->GetDeviceRemovedReason();
    if (SUCCEEDED(reason)) return {};
    return QStringLiteral("GetDeviceRemovedReason=0x%1").arg(quint32(reason), 8, 16, QChar('0'));
}

videoFrameAdapter::videoFrameAdapter(decoderBackend backend, IUnknown *device, AVCodecContext &codec)
    : mBackend(backend) {
    codec.get_format = chooseFormat;
    if (usesSoftwareDecoder(backend)) {
        if (backend == decoderBackend::painter) {
            mConverter.reset(new softwareVideoConverter);
            mPainterSource = av_frame_alloc();
            if (!mPainterSource) throw playerError(QStringLiteral("无法保留软件视频帧"));
        }
        return;
    }
    const auto type = deviceType(backend);
    if (backend == decoderBackend::dxva2 || backend == decoderBackend::cuda) {
        auto *dev = static_cast<ID3D11Device *>(device);
        if (backend == decoderBackend::dxva2) mBridge.reset(new dxvaBridge(dev));
        const auto index = QByteArray::number(mBridge ? mBridge->adapterIndex() : cudaBridge::adapterIndex(dev));
        if (av_hwdevice_ctx_create(&codec.hw_device_ctx, type, index.constData(), nullptr, 0) < 0)
            throw playerError(QStringLiteral("无法在 Qt 所用显卡上创建 ") + backendLabel(backend));
        return;
    }
    codec.hw_device_ctx = av_hwdevice_ctx_alloc(type);
    if (!codec.hw_device_ctx) throw playerError(QStringLiteral("无法分配硬件解码设备"));
    auto *hw = reinterpret_cast<AVHWDeviceContext *>(codec.hw_device_ctx->data);
    device->AddRef();
    if (backend == decoderBackend::d3d12va) {
        static_cast<AVD3D12VADeviceContext *>(hw->hwctx)->device = static_cast<ID3D12Device *>(device);
        // FFmpeg 7.1 手动初始化时只释放 video_device。最后一个帧池结束后
        // 再归还上面为外部设备取得的引用，不能在解码器关闭时提前释放。
        hw->free = [](AVHWDeviceContext *context) {
            auto *native = static_cast<AVD3D12VADeviceContext *>(context->hwctx);
            if (native->device) {
                native->device->Release();
                native->device = nullptr;
            }
        };
    } else {
        static_cast<AVD3D11VADeviceContext *>(hw->hwctx)->device = static_cast<ID3D11Device *>(device);
    }
    if (av_hwdevice_ctx_init(codec.hw_device_ctx) < 0)
        throw playerError(QStringLiteral("无法在 Qt 设备上初始化 ") + backendLabel(backend));
}

videoFrameAdapter::~videoFrameAdapter() {
    av_frame_free(&mPainterSource);
}

bool videoFrameAdapter::accepts(const AVFrame &frame) const {
    if (usesSoftwareDecoder(mBackend)) return !frame.hw_frames_ctx && frame.data[0];
    return frame.hw_frames_ctx && frame.format == hardwareFormat(deviceType(mBackend));
}

videoFrame videoFrameAdapter::resizePainterFrame(QSize size, quint64 generation) {
    if (!mPainterSource || !mPainterSource->data[0] || generation != mPainterGeneration)
        return {};
    if (size.isEmpty()) size = QSize(mPainterSource->width, mPainterSource->height);
    if (size == mConvertedSize) return {};
    videoFrame frame;
    frame.generation = generation;
    frame.image = mConverter->convert(*mPainterSource, size);
    frame.tenBit = frame.image.format() == QImage::Format_RGB30;
    mConvertedSize = frame.image.size();
    return frame;
}

videoFrame videoFrameAdapter::prepare(AVFrame &source, double fps, quint64 generation, QSize painterSize) {
    if (mConverter) {
        av_frame_unref(mPainterSource);
        av_frame_move_ref(mPainterSource, &source);
        mPainterGeneration = generation;
        mConvertedSize = {};
        auto frame = resizePainterFrame(painterSize, generation);
        frame.fps = fps;
        return frame;
    }
    videoFrame frame;
    frame.fps = fps;
    frame.generation = generation;
    const auto format = source.hw_frames_ctx
        ? reinterpret_cast<AVHWFramesContext *>(source.hw_frames_ctx->data)->sw_format : AVPixelFormat(source.format);
    const bool planar = format == AV_PIX_FMT_YUV420P || format == AV_PIX_FMT_YUVJ420P || format == AV_PIX_FMT_YUV420P10LE;
    if (format != AV_PIX_FMT_NV12 && format != AV_PIX_FMT_P010LE && !(mBackend == decoderBackend::software && planar))
        throw playerError(QStringLiteral("所选渲染路径暂不支持像素格式 %1").arg(QString::fromLatin1(av_get_pix_fmt_name(format))));
    AVFrame *ref = av_frame_alloc();
    if (!ref) throw playerError(QStringLiteral("无法保留视频帧"));
    av_frame_move_ref(ref, &source);
    frame.surface.reset(ref, [](AVFrame *f) { av_frame_free(&f); });
    frame.tenBit = format == AV_PIX_FMT_P010LE || format == AV_PIX_FMT_YUV420P10LE;
    if (mBridge) frame.shared = mBridge->convert(frame);
    return frame;
}

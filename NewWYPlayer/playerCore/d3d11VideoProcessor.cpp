#include "d3d11VideoProcessor.h"
#include "videoFrameAdapter.h"
#include "dxvaBridge.h"
#include <QHash>
#include <QSize>
#include <d3d11.h>
#include <d3d10.h>
extern "C" {
#include <libavutil/frame.h>
}

namespace {
void check(HRESULT hr, const char *step) {
    if (FAILED(hr)) throw QStringLiteral("%1 · 0x%2").arg(QString::fromLatin1(step)).arg(quint32(hr), 8, 16, QChar('0'));
}
template<class T> QSharedPointer<T> own(T *ptr) {
    return QSharedPointer<T>(ptr, [](T *p) { if (p) p->Release(); });
}
template<class T, class U> QSharedPointer<T> query(U *object) {
    T *ptr = nullptr;
    check(object->QueryInterface(IID_PPV_ARGS(&ptr)), "D3D11 QueryInterface");
    return own(ptr);
}
}

struct d3d11VideoProcessor::resources {
    QSharedPointer<ID3D11VideoDevice> video;
    QSharedPointer<ID3D11VideoContext> context;
    QSharedPointer<ID3D11VideoProcessorEnumerator> formats;
    QSharedPointer<ID3D11VideoProcessor> processor;
    QSharedPointer<ID3D11VideoProcessorOutputView> output;
    QHash<QPair<quintptr, UINT>, QSharedPointer<ID3D11VideoProcessorInputView>> inputs;
    ID3D11Texture2D *target = nullptr;
    QSize size;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
};

d3d11VideoProcessor::d3d11VideoProcessor(void *device) : mData(new resources) {
    auto *dev = static_cast<ID3D11Device *>(device);
    if (!dev || (dev->GetCreationFlags() & D3D11_CREATE_DEVICE_SINGLETHREADED))
        throw QStringLiteral("需要可多线程使用的 D3D11 设备");
    ID3D11DeviceContext *ptr = nullptr;
    dev->GetImmediateContext(&ptr);
    auto context = own(ptr);
    auto protection = query<ID3D10Multithread>(ptr);
    protection->SetMultithreadProtected(TRUE);
    if (!protection->GetMultithreadProtected()) throw QStringLiteral("无法启用 D3D11 线程保护");
    mData->video = query<ID3D11VideoDevice>(dev);
    mData->context = query<ID3D11VideoContext>(ptr);
}

d3d11VideoProcessor::~d3d11VideoProcessor() = default;

void d3d11VideoProcessor::draw(const videoFrame &frame, const videoRenderTarget &target) {
    auto &r = *mData;
    auto &f = *frame.surface;
    auto *source = frame.shared ? static_cast<ID3D11Texture2D *>(dxvaBridge::texture(*frame.shared))
                                : reinterpret_cast<ID3D11Texture2D *>(f.data[0]);
    auto *color = reinterpret_cast<ID3D11Texture2D *>(target.texture);
    if (!source || !color) throw QStringLiteral("缺少原生纹理");
    const QSize size(f.width, f.height);
    // 格式切换或换源时重建视图，避免缓存动态视频流的旧纹理。
    const auto expected = frame.shared ? (frame.tenBit ? DXGI_FORMAT_R10G10B10A2_UNORM : DXGI_FORMAT_B8G8R8X8_UNORM)
                                       : (frame.tenBit ? DXGI_FORMAT_P010 : DXGI_FORMAT_NV12);
    if (color != r.target || size != r.size || r.format != expected) {
        D3D11_TEXTURE2D_DESC in{}, out{};
        source->GetDesc(&in);
        color->GetDesc(&out);
        r.format = expected;
        if (in.Format != expected ||
            out.Format != (frame.tenBit ? DXGI_FORMAT_R10G10B10A2_UNORM : DXGI_FORMAT_R8G8B8A8_UNORM))
            throw QStringLiteral("纹理格式不匹配，实际 DXGI %1 → %2").arg(int(in.Format)).arg(int(out.Format));
        r.inputs.clear();
        D3D11_VIDEO_PROCESSOR_CONTENT_DESC desc{};
        desc.InputFrameFormat = D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE;
        desc.InputWidth = f.width;
        desc.InputHeight = f.height;
        desc.OutputWidth = out.Width;
        desc.OutputHeight = out.Height;
        desc.InputFrameRate = desc.OutputFrameRate = {UINT(qRound(frame.fps * 1000)), 1000};
        desc.Usage = D3D11_VIDEO_USAGE_PLAYBACK_NORMAL;
        ID3D11VideoProcessorEnumerator *formats = nullptr;
        check(r.video->CreateVideoProcessorEnumerator(&desc, &formats), "CreateVideoProcessorEnumerator");
        r.formats = own(formats);
        ID3D11VideoProcessor *processor = nullptr;
        check(r.video->CreateVideoProcessor(formats, 0, &processor), "CreateVideoProcessor");
        r.processor = own(processor);
        D3D11_VIDEO_PROCESSOR_OUTPUT_VIEW_DESC view{};
        view.ViewDimension = D3D11_VPOV_DIMENSION_TEXTURE2D;
        ID3D11VideoProcessorOutputView *output = nullptr;
        check(r.video->CreateVideoProcessorOutputView(color, formats, &view, &output), "Qt texture output view");
        r.output = own(output);
        r.context->VideoProcessorSetStreamAutoProcessingMode(processor, 0, FALSE);
        r.context->VideoProcessorSetStreamFrameFormat(processor, 0, D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE);
        D3D11_VIDEO_COLOR black{};
        black.RGBA.A = 1;
        r.context->VideoProcessorSetOutputBackgroundColor(processor, FALSE, &black);
        r.context->VideoProcessorSetOutputAlphaFillMode(processor, D3D11_VIDEO_PROCESSOR_ALPHA_FILL_MODE_OPAQUE, 0);
        D3D11_VIDEO_PROCESSOR_COLOR_SPACE rgb{};
        rgb.Nominal_Range = 2;
        r.context->VideoProcessorSetOutputColorSpace(processor, &rgb);
        // playbackPageWidget 已处理 SAR、留黑和铺满，避免二次纠正比例。
        RECT src{0, 0, f.width, f.height}, dst{0, 0, LONG(out.Width), LONG(out.Height)};
        r.context->VideoProcessorSetStreamSourceRect(processor, 0, TRUE, &src);
        r.context->VideoProcessorSetStreamDestRect(processor, 0, TRUE, &dst);
        r.target = color;
        r.size = size;
    }
    const auto slice = frame.shared ? 0u : UINT(reinterpret_cast<quintptr>(f.data[1]));
    // 流重配置可能更换同尺寸的解码表面池，限制旧视图持有的显存。
    constexpr int maxInputViews = 64;
    if (r.inputs.size() >= maxInputViews) r.inputs.clear();
    auto &input = r.inputs[qMakePair(quintptr(source), slice)];
    if (!input) {
        D3D11_VIDEO_PROCESSOR_INPUT_VIEW_DESC desc{};
        desc.ViewDimension = D3D11_VPIV_DIMENSION_TEXTURE2D;
        desc.Texture2D.ArraySlice = slice;
        ID3D11VideoProcessorInputView *view = nullptr;
        check(r.video->CreateVideoProcessorInputView(source, r.formats.data(), &desc, &view), "D3D11VA input view");
        input = own(view);
    }
    D3D11_VIDEO_PROCESSOR_COLOR_SPACE inputColor{};
    if (!frame.shared)
        inputColor.YCbCr_Matrix = f.colorspace == AVCOL_SPC_BT709 || (f.colorspace == AVCOL_SPC_UNSPECIFIED && f.height >= 720);
    inputColor.Nominal_Range = (frame.shared || f.color_range == AVCOL_RANGE_JPEG) ? 2 : 1;
    r.context->VideoProcessorSetStreamColorSpace(r.processor.data(), 0, &inputColor);
    D3D11_VIDEO_PROCESSOR_STREAM stream{};
    stream.Enable = TRUE;
    stream.pInputSurface = input.data();
    check(r.context->VideoProcessorBlt(r.processor.data(), r.output.data(), 0, 1, &stream), "VideoProcessorBlt");
    if (frame.shared) dxvaBridge::markRead(*frame.shared);
}

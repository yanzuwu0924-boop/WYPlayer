#include "videoFrameAdapter.h"
#include <QCoreApplication>
#include <QDebug>
#include <QScopeGuard>
#include <d3d12.h>
extern "C" {
#include <libavcodec/avcodec.h>
}

namespace {
// 只在隔离的测试进程中比较同一设备的引用计数。
ULONG referenceCount(ID3D12Device *device) {
    device->AddRef();
    return device->Release();
}

void openAndClose(ID3D12Device *device, const AVCodec *decoder) {
    auto *codec = avcodec_alloc_context3(decoder);
    if (!codec) throw QStringLiteral("无法分配解码器");
    const auto cleanup = qScopeGuard([&] { avcodec_free_context(&codec); });
    videoFrameAdapter adapter(decoderBackend::d3d12va, device, *codec);
    // 模拟绘制中的帧比解码器存活更久，最后一份引用释放后才可归还设备。
    auto *retained = av_buffer_ref(codec->hw_device_ctx);
    if (!retained) throw QStringLiteral("无法保留硬件上下文");
    const auto release = qScopeGuard([&] { av_buffer_unref(&retained); });
    const auto before = referenceCount(device);
    avcodec_free_context(&codec);
    if (referenceCount(device) != before)
        throw QStringLiteral("仍有硬件上下文引用时设备已被提前释放");
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    ID3D12Device *device = nullptr;
    if (FAILED(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)))) {
        qWarning() << "SKIP: D3D12 device unavailable";
        return 77;
    }
    const auto release = qScopeGuard([&] { device->Release(); });
    const auto *decoder = avcodec_find_decoder(AV_CODEC_ID_HEVC);
    if (!decoder) return 1;
    const auto baseline = referenceCount(device);
    try {
        for (int i = 0; i < 6; ++i) {
            openAndClose(device, decoder);
            const auto after = referenceCount(device);
            if (after != baseline) {
                qCritical() << "D3D12 device references after cycle" << i + 1 << after << "expected" << baseline;
                return 2;
            }
        }
    } catch (const QString &error) {
        qCritical() << error;
        return 3;
    } catch (const std::exception &error) {
        qCritical() << error.what();
        return 4;
    }
    qInfo() << "PASS: D3D12 device references balanced over six cycles";
    return 0;
}

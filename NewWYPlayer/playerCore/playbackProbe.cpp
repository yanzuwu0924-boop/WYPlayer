#include "playbackProbe.h"
#include "mediaResources.h"
#include "videoRenderer.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QList>
#include <QPainter>
#include <QScopeGuard>
#include <QtEndian>
#include <rhi/qrhi.h>
#include <rhi/qrhi_platform.h>

namespace {
void verifyFrame(QRhi &rhi, videoRenderer &renderer, const videoFrame &frame) {
    const QSize size(64, 64);
    const auto format = frame.tenBit ? QRhiTexture::RGB10A2 : QRhiTexture::RGBA8;
    QScopedPointer<QRhiTexture> color(rhi.newTexture(format, size, 1,
        QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource));
    QScopedPointer<QRhiRenderBuffer> depth(rhi.newRenderBuffer(QRhiRenderBuffer::DepthStencil, size));
    if (!color->create() || !depth->create()) throw QStringLiteral("无法创建离屏纹理");
    QScopedPointer<QRhiTextureRenderTarget> target(rhi.newTextureRenderTarget(
        QRhiTextureRenderTargetDescription(QRhiColorAttachment(color.data()), depth.data())));
    QScopedPointer<QRhiRenderPassDescriptor> pass(target->newCompatibleRenderPassDescriptor());
    target->setRenderPassDescriptor(pass.data());
    if (!target->create()) throw QStringLiteral("无法创建绘制目标");

    QRhiCommandBuffer *commands = nullptr;
    QRhiReadbackResult result;
    if (rhi.beginOffscreenFrame(&commands) != QRhi::FrameOpSuccess)
        throw QStringLiteral("无法开始离屏绘制");
    auto end = qScopeGuard([&] { rhi.endOffscreenFrame(); });
    renderer.render(frame, rhi, *commands, target.data(), color.data());
    // 仅检测进程读取测试色块，正常播放不回读视频帧。
    auto *batch = rhi.nextResourceUpdateBatch();
    batch->readBackTexture(QRhiReadbackDescription(color.data()), &result);
    commands->resourceUpdate(batch);
    end.dismiss();
    if (rhi.endOffscreenFrame() != QRhi::FrameOpSuccess || result.data.size() < 4 * size.width() * size.height())
        throw QStringLiteral("未得到完整的绘制结果");
    const auto pixel = qFromLittleEndian<quint32>(result.data.constData() + 4 * (32 * size.width() + 32));
    const int bits = frame.tenBit ? 10 : 8;
    const quint32 mask = (1u << bits) - 1;
    if ((pixel & mask) < mask * 3 / 4 || ((pixel >> bits) & mask) > mask / 4 ||
        ((pixel >> (2 * bits)) & mask) > mask / 4)
        throw QStringLiteral("测试画面的颜色异常");
}

// 编码和期望位深分别指定，同一编码可检测多种位深。
struct probeSample {
    AVCodecID codec;
    QString path;
    bool tenBit;
};

void verifyPainterFrame(const videoFrame &frame) {
    if (frame.image.size() != QSize(64, 64)) throw QStringLiteral("软件视频画面尺寸异常");
    QImage output(64, 64, QImage::Format_RGB32);
    output.fill(Qt::black);
    QPainter painter(&output);
    painter.drawImage(QPoint(), frame.image);
    painter.end();
    const auto pixel = output.pixelColor(32, 32);
    if (pixel.red() < 192 || pixel.green() > 64 || pixel.blue() > 64)
        throw QStringLiteral("软件绘制的测试画面颜色异常");
}

void testFormat(QRhi *rhi, decoderBackend backend, const probeSample &spec) {
    void *device = nullptr;
    void *queue = nullptr;
    if (rhi && usesD3d12(backend)) {
        const auto *handles = static_cast<const QRhiD3D12NativeHandles *>(rhi->nativeHandles());
        device = handles->dev;
        queue = handles->commandQueue;
    } else if (rhi) {
        device = static_cast<const QRhiD3D11NativeHandles *>(rhi->nativeHandles())->dev;
    }
    if (rhi && !device) throw QStringLiteral("无法获取显卡设备");
    const auto *preferred = avcodec_find_decoder(spec.codec);
    if (!preferred) throw QStringLiteral("未找到对应的 FFmpeg 解码器");
    const auto *decoder = videoFrameAdapter::selectDecoder(backend, *preferred);
    QFile sample(spec.path);
    if (!sample.open(QIODevice::ReadOnly)) throw QStringLiteral("无法读取内置测试帧");
    mediaResources media;
    media.codec = avcodec_alloc_context3(decoder);
    media.frame = av_frame_alloc();
    media.packet = av_packet_alloc();
    if (!media.codec || !media.frame || !media.packet || av_new_packet(media.packet, int(sample.size())) < 0)
        throw QStringLiteral("无法分配测试缓冲区");
    if (sample.read(reinterpret_cast<char *>(media.packet->data), media.packet->size) != media.packet->size)
        throw QStringLiteral("测试帧不完整");
    QScopedPointer<videoRenderer> renderer;
    QSharedPointer<IUnknown> retained;
    if (rhi) {
        renderer.reset(videoRenderer::create(backend, device, queue, rhi->resourceLimit(QRhi::FramesInFlight)));
        retained = videoFrameAdapter::retainDevice(device, backend);
    }
    videoFrameAdapter adapter(backend, retained.data(), *media.codec);
    media.codec->thread_count = 1;
    if (avcodec_open2(media.codec, decoder, nullptr) < 0 ||
        avcodec_send_packet(media.codec, media.packet) < 0)
        throw QStringLiteral("解码器未能接受测试帧");
    int ret = avcodec_receive_frame(media.codec, media.frame);
    if (ret == AVERROR(EAGAIN) && avcodec_send_packet(media.codec, nullptr) >= 0)
        ret = avcodec_receive_frame(media.codec, media.frame);
    if (ret < 0 || !adapter.accepts(*media.frame)) throw QStringLiteral("所选解码器未输出有效视频帧");
    const auto frame = adapter.prepare(*media.frame, 25, 0, QSize(64, 64));
    if (frame.tenBit != spec.tenBit) throw QStringLiteral("输出位深与测试帧不一致");
    if (rhi) verifyFrame(*rhi, *renderer, frame);
    else verifyPainterFrame(frame);
}
}

int playbackProbe::run(const QString &index) {
    bool valid = false;
    const int value = index.toInt(&valid);
    if (!valid || value < 0 || value > int(decoderBackend::painter)) return 2;
    const auto backend = decoderBackend(value);
    QScopedPointer<QRhi> rhi;
    if (backend != decoderBackend::painter) {
        QRhiD3D11InitParams params11;
        QRhiD3D12InitParams params12;
        rhi.reset(usesD3d12(backend) ? QRhi::create(QRhi::D3D12, &params12)
                                     : QRhi::create(QRhi::D3D11, &params11));
    }
    const QList<probeSample> samples = {
        {AV_CODEC_ID_H264, QStringLiteral(":/probes/h264.264"), false},
        {AV_CODEC_ID_HEVC, QStringLiteral(":/probes/hevc.265"), true},
        {AV_CODEC_ID_AV1, QStringLiteral(":/probes/av1-8.obu"), false},
        {AV_CODEC_ID_AV1, QStringLiteral(":/probes/av1-10.obu"), true}
    };
    QJsonArray results;
    for (const auto &sample : samples) {
        QString error;
        try {
            if (backend != decoderBackend::painter && (!rhi || !rhi->nativeHandles()))
                throw QStringLiteral("图形设备初始化失败");
            testFormat(rhi.data(), backend, sample);
        } catch (const QString &message) {
            error = message;
        } catch (const std::exception &e) {
            error = QString::fromUtf8(e.what());
        }
        results.append(error);
    }
    QFile output;
    const auto data = QJsonDocument(results).toJson(QJsonDocument::Compact);
    return output.open(stdout, QIODevice::WriteOnly) && output.write(data) == data.size() && output.flush() ? 0 : 3;
}

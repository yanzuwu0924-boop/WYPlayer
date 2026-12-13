#include "videoFrameAdapter.h"
#include "playerError.h"
#include <QCoreApplication>
#include <QDebug>
extern "C" {
#include <libavcodec/avcodec.h>
}

/// 只检查项目随附 FFmpeg 的解码器注册信息，不初始化显卡。
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const auto *dav1d = avcodec_find_decoder_by_name("libdav1d");
    const auto *av1 = avcodec_find_decoder_by_name("av1");
    const auto *h264 = avcodec_find_decoder(AV_CODEC_ID_H264);
    const auto *ffv1 = avcodec_find_decoder(AV_CODEC_ID_FFV1);
    if (!dav1d || !av1 || !h264 || !ffv1) {
        qCritical() << "Missing test decoders in FFmpeg";
        return 1;
    }
    if (videoFrameAdapter::selectDecoder(decoderBackend::software, *dav1d) != dav1d ||
        videoFrameAdapter::selectDecoder(decoderBackend::painter, *dav1d) != dav1d)
        return 2;
    for (auto backend : {decoderBackend::dxva2, decoderBackend::d3d11va,
                         decoderBackend::d3d12va, decoderBackend::cuda}) {
        try {
            if (videoFrameAdapter::selectDecoder(backend, *dav1d) != av1 ||
                videoFrameAdapter::selectDecoder(backend, *h264) != h264) {
                qCritical() << backendLabel(backend) << "Unexpected AV1 or H.264 decoder";
                return 3;
            }
        } catch (const playerError &error) {
            qCritical() << backendLabel(backend) << error.what();
            return 4;
        }
        try {
            videoFrameAdapter::selectDecoder(backend, *ffv1);
            qCritical() << backendLabel(backend) << "Unexpected hardware decoder for FFV1";
            return 5;
        } catch (const playerError &) {
            // 无匹配硬解器时应告知用户，不能静默改为软解。
        }
    }
    qInfo() << "PASS: decoder selection";
    return 0;
}

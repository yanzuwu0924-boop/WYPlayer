#include "thumbnailReader.h"
#include "fileinput.h"
#include "mediaResources.h"
#include "playerError.h"
#include <QElapsedTimer>
#include <QScopeGuard>

extern "C" {
#include <libswscale/swscale.h>
}

namespace {
QImage scaleFrame(const AVFrame &frame, AVRational aspect) {
    if (frame.width <= 0 || frame.height <= 0) return {};
    const double ratio = aspect.num > 0 && aspect.den > 0 ? av_q2d(aspect) : 1.0;
    const double displayWidth = frame.width * ratio;
    const double scale = qMin(192.0 / displayWidth, 108.0 / frame.height);
    QImage image(qMax(1, qRound(displayWidth * scale)), qMax(1, qRound(frame.height * scale)),
                 QImage::Format_RGB32);
    if (image.isNull()) return {};
    auto *scaler = sws_getContext(frame.width, frame.height, AVPixelFormat(frame.format),
                                  image.width(), image.height(), AV_PIX_FMT_BGRA,
                                  SWS_BILINEAR, nullptr, nullptr, nullptr);
    if (!scaler) return {};
    const auto release = qScopeGuard([&] { sws_freeContext(scaler); });
    const int matrix = frame.colorspace == AVCOL_SPC_BT709 ? SWS_CS_ITU709 :
                       frame.colorspace == AVCOL_SPC_BT2020_NCL ? SWS_CS_BT2020 : SWS_CS_DEFAULT;
    const auto *coefficients = sws_getCoefficients(matrix);
    sws_setColorspaceDetails(scaler, coefficients, frame.color_range == AVCOL_RANGE_JPEG,
                             coefficients, 1, 0, 1 << 16, 1 << 16);
    uint8_t *planes[4] = {image.bits()};
    int strides[4] = {int(image.bytesPerLine())};
    if (sws_scale(scaler, frame.data, frame.linesize, 0, frame.height, planes, strides) != image.height())
        return {};
    return image;
}

bool openVideo(mediaResources &media, fileInput &file, const QString &path, int index, QAtomicInt &stopped) {
    media.input = avformat_alloc_context();
    if (!media.input) return false;
    media.input->interrupt_callback = {[](void *state) {
        return static_cast<QAtomicInt *>(state)->loadAcquire();
    }, &stopped};
    file.open(media.input, path);
    if (avformat_open_input(&media.input, path.toUtf8().constData(), nullptr, nullptr) < 0 ||
        avformat_find_stream_info(media.input, nullptr) < 0 || index < 0 || index >= int(media.input->nb_streams))
        return false;
    const auto *stream = media.input->streams[index];
    const auto *decoder = avcodec_find_decoder(stream->codecpar->codec_id);
    if (!decoder || decoder->type != AVMEDIA_TYPE_VIDEO) return false;
    media.codec = avcodec_alloc_context3(decoder);
    if (!media.codec || avcodec_parameters_to_context(media.codec, stream->codecpar) < 0) return false;
    media.codec->pkt_timebase = stream->time_base;
    media.codec->skip_frame = AVDISCARD_NONKEY;
    media.codec->thread_count = 1;
    media.packet = av_packet_alloc();
    media.frame = av_frame_alloc();
    return media.packet && media.frame && avcodec_open2(media.codec, decoder, nullptr) >= 0;
}

QImage decodeKeyframe(mediaResources &media, int index, qint64 originMs, qint64 durationMs,
                      const QAtomicInteger<qint64> &target, qint64 requestMs,
                      qint64 &keyMs, qint64 &endMs) {
    auto *stream = media.input->streams[index];
    constexpr AVRational ms{1, 1000};
    const auto relative = durationMs > 0 ? qMin(requestMs, durationMs - 1) : requestMs;
    const auto stamp = av_rescale_q(originMs + relative, ms, stream->time_base);
    if (av_seek_frame(media.input, index, stamp, AVSEEK_FLAG_BACKWARD) < 0) return {};
    avcodec_flush_buffers(media.codec);
    const auto cleanup = qScopeGuard([&] {
        av_frame_unref(media.frame);
        av_packet_unref(media.packet);
    });
    // 部分封装会先返回音频或其他流。限制缺失关键帧标记时的扫描量。
    QElapsedTimer elapsed;
    elapsed.start();
    for (int i = 0; i < 1024 && elapsed.elapsed() < 1000; ++i) {
        if (target.loadAcquire() != requestMs || av_read_frame(media.input, media.packet) < 0)
            return {};
        if (media.packet->stream_index == index && (media.packet->flags & AV_PKT_FLAG_KEY))
            break;
        av_packet_unref(media.packet);
    }
    if (!(media.packet->flags & AV_PKT_FLAG_KEY) || target.loadAcquire() != requestMs ||
        avcodec_send_packet(media.codec, media.packet) < 0) return {};

    // 有 B 帧重排的解码器可能暂存首帧，直接排空即可，不再读取后续视频包。
    int result = avcodec_receive_frame(media.codec, media.frame);
    if (result == AVERROR(EAGAIN) && avcodec_send_packet(media.codec, nullptr) >= 0)
        result = avcodec_receive_frame(media.codec, media.frame);
    if (result < 0 || !(media.frame->flags & AV_FRAME_FLAG_KEY) || target.loadAcquire() != requestMs)
        return {};

    const auto pts = media.frame->best_effort_timestamp;
    if (pts != AV_NOPTS_VALUE) {
        const auto start = qMax<qint64>(0, av_rescale_q(pts, stream->time_base, ms) - originMs);
        if (start <= requestMs) keyMs = start;
        // 仅在容器索引与实际取到的包一致时向后扩展缓存范围。
        const auto *entry = avformat_index_get_entry_from_timestamp(stream, stamp, AVSEEK_FLAG_BACKWARD);
        if (entry && (entry->timestamp == pts || entry->timestamp == media.packet->dts)) {
            const auto *next = avformat_index_get_entry_from_timestamp(stream, stamp + 1, 0);
            if (next)
                endMs = qMax(endMs, av_rescale_q(next->timestamp, stream->time_base, ms) - originMs);
            else if (stream->nb_frames > 0 && avformat_index_get_entries_count(stream) >= stream->nb_frames)
                endMs = qMax(endMs, durationMs);
        }
    }
    return scaleFrame(*media.frame, av_guess_sample_aspect_ratio(media.input, stream, media.frame));
}
}

thumbnailReader::thumbnailReader(const QString &path, QAtomicInteger<quint64> &bytesRead)
    : mPath(path), mBytesRead(bytesRead) {}

thumbnailReader::~thumbnailReader() {
    stop();
    wait();
}

void thumbnailReader::configure(int streamIndex, qint64 originMs, qint64 durationMs) {
    QMutexLocker lock(&mMutex);
    mStreamIndex = streamIndex;
    mOriginMs = originMs;
    mDurationMs = durationMs;
}

void thumbnailReader::request(qint64 positionMs) {
    QMutexLocker lock(&mMutex);
    if (mStopped || mStreamIndex < 0) return;
    mTarget.storeRelease(positionMs);
    if (positionMs >= 0 && !isRunning()) start(QThread::LowPriority);
    mWake.wakeOne();
}

void thumbnailReader::stop() {
    QMutexLocker lock(&mMutex);
    mStopped = true;
    mTarget.storeRelease(-1);
    mWake.wakeOne();
}

void thumbnailReader::run() {
    while (!mStopped) {
        {
            QMutexLocker lock(&mMutex);
            while (!mStopped && mTarget < 0)
                mWake.wait(&mMutex);
            if (mStopped) return;
        }
        fileInput file(mBytesRead);
        mediaResources media;
        bool opened = false;
        try {
            opened = openVideo(media, file, mPath, mStreamIndex, mStopped);
        } catch (const playerError &) {
            // 文件可能已移动，保留独立于预览的播放和时间提示。
        }
        while (!mStopped) {
            qint64 processed;
            {
                QMutexLocker lock(&mMutex);
                const QDeadlineTimer idle(3000);
                while (!mStopped && mTarget < 0 && !idle.hasExpired())
                    mWake.wait(&mMutex, idle);
                if (mStopped) return;
                if (mTarget < 0) break;
                processed = mTarget.loadAcquire();
            }
            qint64 keyMs = processed;
            qint64 endMs = processed + 1;
            const auto image = opened
                ? decodeKeyframe(media, mStreamIndex, mOriginMs, mDurationMs, mTarget, processed, keyMs, endMs)
                : QImage();
            if (mTarget.testAndSetOrdered(processed, -1)) emit ready(processed, keyMs, endMs, image);
            if (!opened) break;
        }
    }
}

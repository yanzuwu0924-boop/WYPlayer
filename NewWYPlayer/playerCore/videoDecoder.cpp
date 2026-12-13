#include "videoDecoder.h"
#include <exception>
#include "playerError.h"

namespace {
// Decoders can leave frame tags unspecified even when the track carries them.
void resolveColor(AVFrame &f, const AVCodecContext &codec, const AVCodecParameters &track) {
    if (f.color_trc == AVCOL_TRC_UNSPECIFIED)
        f.color_trc = codec.color_trc != AVCOL_TRC_UNSPECIFIED ? codec.color_trc : track.color_trc;
    if (f.color_range == AVCOL_RANGE_UNSPECIFIED)
        f.color_range = codec.color_range != AVCOL_RANGE_UNSPECIFIED ? codec.color_range : track.color_range;
    if (f.color_range == AVCOL_RANGE_UNSPECIFIED)
        f.color_range = f.format == AV_PIX_FMT_YUVJ420P ? AVCOL_RANGE_JPEG : AVCOL_RANGE_MPEG;
    if (f.colorspace == AVCOL_SPC_UNSPECIFIED)
        f.colorspace = codec.colorspace != AVCOL_SPC_UNSPECIFIED ? codec.colorspace : track.color_space;
    if (f.colorspace == AVCOL_SPC_UNSPECIFIED)
        f.colorspace = f.height > 576 ? AVCOL_SPC_BT709 : AVCOL_SPC_SMPTE170M;
}

void checkDecode(int result) {
    if (result >= 0) return;
    if (result == AVERROR_INVALIDDATA)
        throw playerError(QStringLiteral("无法解码视频，数据可能已损坏或当前方案不支持该格式。"));
    char text[AV_ERROR_MAX_STRING_SIZE]{};
    av_strerror(result, text, sizeof(text));
    throw playerError(QStringLiteral("视频解码失败 · ") + QString::fromUtf8(text));
}
}

videoDecoder::videoDecoder(AVFormatContext &input, AVCodecContext &codec, int streamIndex,
    QMutex &mutex, QWaitCondition &wake, const QAtomicInt &stopped,
    const QAtomicInteger<qint64> &pendingSeek, videoFrameQueue &frames)
    : mInput(input), mCodec(codec), mStreamIndex(streamIndex), mMutex(mutex), mWake(wake),
      mStopped(stopped), mPendingSeek(pendingSeek), mFrames(frames) {
    mBuffers.packet = av_packet_alloc();
    mBuffers.frame = av_frame_alloc();
    if (!mBuffers.packet || !mBuffers.frame) throw playerError(QStringLiteral("无法分配音视频缓冲区"));
    mThread.reset(QThread::create([this] { run(); }));
    mOriginalInterrupt = mInput.interrupt_callback;
    mInput.interrupt_callback = {[](void *opaque) -> int {
        auto &self = *static_cast<videoDecoder *>(opaque);
        return self.mAbort || (self.mOriginalInterrupt.callback &&
            self.mOriginalInterrupt.callback(self.mOriginalInterrupt.opaque));
    }, this};
    mThread->start();
}

videoDecoder::~videoDecoder() {
    {
        QMutexLocker lock(&mMutex);
        mAbort = true;
        mWake.wakeAll();
    }
    mThread->wait();
    mInput.interrupt_callback = mOriginalInterrupt;
}

bool videoDecoder::interrupted() const {
    QMutexLocker lock(&mMutex);
    return mAbort || mStopped || mSeekRequested;
}

int videoDecoder::seek(int64_t timestamp, uint64_t generation) {
    QMutexLocker lock(&mMutex);
    mFrames.clear();
    mSeekTimestamp = timestamp;
    mRequestedGeneration = generation;
    mSeekRequested = true;
    mWake.wakeAll();
    while (!mAbort && !mStopped && mPendingSeek < 0 && mCompletedGeneration != generation && !mFrames.hasError())
        mWake.wait(&mMutex);
    mFrames.checkError();
    if (mAbort || mStopped) return AVERROR_EXIT;
    if (mPendingSeek >= 0) return AVERROR(EAGAIN);
    return mSeekResult;
}

void videoDecoder::performSeek() {
    // Keep the command stable until the seek completes. Consumers wait with the mutex released.
    int64_t timestamp;
    uint64_t generation;
    {
        QMutexLocker lock(&mMutex);
        timestamp = mSeekTimestamp;
        generation = mRequestedGeneration;
        mSeekRequested = false;
    }
    av_frame_unref(mBuffers.frame);
    av_packet_unref(mBuffers.packet);
    int result = avformat_seek_file(&mInput, mStreamIndex, INT64_MIN, timestamp, timestamp, 0);
    if (result >= 0) avcodec_flush_buffers(&mCodec);
    {
        QMutexLocker lock(&mMutex);
        mActiveGeneration = generation;
        mCompletedGeneration = generation;
        mSeekResult = result;
        if (result >= 0) mFrames.setEnded(false);
        mWake.wakeAll();
    }
}

void videoDecoder::receiveDecoded() {
    auto *stream = mInput.streams[mStreamIndex];
    while (!interrupted()) {
        int result = avcodec_receive_frame(&mCodec, mBuffers.frame);
        if (result == AVERROR(EAGAIN) || result == AVERROR_EOF) return;
        checkDecode(result);
        // HEVC 重排可能在跳转后先交付上一轮的帧，不能让它决定新的音频起点。
        if (mBuffers.frame->opaque && quintptr(mBuffers.frame->opaque) != mActiveGeneration + 1) {
            av_frame_unref(mBuffers.frame);
            continue;
        }
        resolveColor(*mBuffers.frame, mCodec, *stream->codecpar);
        mBuffers.frame->sample_aspect_ratio = av_guess_sample_aspect_ratio(&mInput, stream, mBuffers.frame);
        auto *copy = av_frame_clone(mBuffers.frame);
        if (!copy) throw playerError(QStringLiteral("无法分配音视频缓冲区"));
        QSharedPointer<AVFrame> frame(copy, [](AVFrame *f){ av_frame_free(&f); });
        av_frame_unref(mBuffers.frame);
        QMutexLocker lock(&mMutex);
        while (!mAbort && !mStopped && !mSeekRequested && (mPendingSeek >= 0 || mFrames.full()))
            mWake.wait(&mMutex);
        if (mAbort || mStopped || mSeekRequested) return;
        mFrames.push(frame, mActiveGeneration);
        mWake.wakeAll();
    }
}

void videoDecoder::decode() {
    for (;;) {
        {
            QMutexLocker lock(&mMutex);
            while (!mAbort && !mStopped && !mSeekRequested && (mFrames.ended() || mPendingSeek >= 0))
                mWake.wait(&mMutex);
            if (mAbort || mStopped) return;
            if (mSeekRequested) {
                lock.unlock();
                performSeek();
                continue;
            }
        }
        int result = av_read_frame(&mInput, mBuffers.packet);
        if (result == AVERROR_EOF) {
            checkDecode(avcodec_send_packet(&mCodec, nullptr));
            receiveDecoded();
            QMutexLocker lock(&mMutex);
            mFrames.setEnded(true);
            continue;
        }
        checkDecode(result);
        if (mBuffers.packet->stream_index == mStreamIndex) {
            // opaque 仅传递整数标记，不解引用。零保留给没有标记的输出。
            mBuffers.packet->opaque = reinterpret_cast<void *>(quintptr(mActiveGeneration + 1));
            result = avcodec_send_packet(&mCodec, mBuffers.packet);
            if (result == AVERROR(EAGAIN)) {
                receiveDecoded();
                if (!interrupted()) result = avcodec_send_packet(&mCodec, mBuffers.packet);
                else result = 0;
            }
            checkDecode(result);
            receiveDecoded();
        }
        av_packet_unref(mBuffers.packet);
    }
}

void videoDecoder::run() {
    try { decode(); }
    catch (const std::exception &error) {
        QMutexLocker lock(&mMutex);
        mFrames.setError(QString::fromUtf8(error.what()));
    }
}

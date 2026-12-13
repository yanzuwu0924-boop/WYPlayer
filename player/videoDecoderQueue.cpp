#include "videoDecoderQueue.h"
#include <chrono>
#include <stdexcept>

namespace {
void checkDecode(int result) {
    if (result >= 0) return;
    char text[AV_ERROR_MAX_STRING_SIZE]{};
    av_strerror(result, text, sizeof(text));
    throw std::runtime_error(std::string("视频生产线程解码失败 · ") + text);
}
}

videoDecoderQueue::videoDecoderQueue(AVFormatContext &input, AVCodecContext &codec, int streamIndex,
    std::mutex &mutex, std::condition_variable &wake, const std::atomic<bool> &stopped,
    const std::atomic<qint64> &pendingSeek, const std::atomic<uint64_t> &generation,
    std::function<void(AVFrame &)> prepare, std::function<void(const AVPacket &)> dispatch)
    : mInput(input), mCodec(codec), mStreamIndex(streamIndex), mMutex(mutex), mWake(wake),
      mStopped(stopped), mPendingSeek(pendingSeek), mGeneration(generation), mPrepare(std::move(prepare)), mDispatch(std::move(dispatch)) {
    mBuffers.packet = av_packet_alloc();
    mBuffers.frame = av_frame_alloc();
    if (!mBuffers.packet || !mBuffers.frame) throw std::bad_alloc();
    mOriginalInterrupt = mInput.interrupt_callback;
    mInput.interrupt_callback = {[](void *opaque) -> int {
        auto &self = *static_cast<videoDecoderQueue *>(opaque);
        return self.mAbort || (self.mOriginalInterrupt.callback &&
            self.mOriginalInterrupt.callback(self.mOriginalInterrupt.opaque));
    }, this};
    try { mThread = std::thread(&videoDecoderQueue::run, this); }
    catch (...) { mInput.interrupt_callback = mOriginalInterrupt; throw; }
}

videoDecoderQueue::~videoDecoderQueue() {
    {
        std::lock_guard<std::mutex> lock(mMutex);
        mAbort = true;
        mWake.notify_all();
    }
    if (mThread.joinable()) mThread.join();
    mInput.interrupt_callback = mOriginalInterrupt;
}

bool videoDecoderQueue::interrupted() const {
    std::lock_guard<std::mutex> lock(mMutex);
    return mAbort || mStopped || mSeekRequested;
}

int videoDecoderQueue::receive(AVFrame &target) {
    std::unique_lock<std::mutex> lock(mMutex);
    mWake.wait_for(lock, std::chrono::milliseconds(10), [&] {
        return mAbort || mStopped || mPendingSeek >= 0 || mError || mEnded || !mFrames.empty();
    });
    if (mError) std::rethrow_exception(mError);
    if (mAbort || mStopped || mPendingSeek >= 0) return AVERROR(EAGAIN);
    while (!mFrames.empty() && mFrames.front().second != mGeneration.load()) mFrames.pop_front();
    if (mFrames.empty()) return mEnded ? AVERROR_EOF : AVERROR(EAGAIN);
    av_frame_move_ref(&target, mFrames.front().first.get());
    mFrames.pop_front();
    mWake.notify_all();
    return 0;
}

int videoDecoderQueue::seek(int64_t timestamp, uint64_t generation) {
    std::unique_lock<std::mutex> lock(mMutex);
    mFrames.clear();
    mSeekTimestamp = timestamp;
    mRequestedGeneration = generation;
    mSeekRequested = true;
    mWake.notify_all();
    mWake.wait(lock, [&] {
        return mAbort || mStopped || mPendingSeek >= 0 || mError || mCompletedGeneration == generation;
    });
    if (mError) std::rethrow_exception(mError);
    if (mAbort || mStopped) return AVERROR_EXIT;
    if (mPendingSeek >= 0) return AVERROR(EAGAIN);
    return mSeekResult;
}

void videoDecoderQueue::performSeek() {
    // Keep the command stable until the seek completes. Consumers wait with the mutex released.
    int64_t timestamp;
    uint64_t generation;
    {
        std::lock_guard<std::mutex> lock(mMutex);
        timestamp = mSeekTimestamp;
        generation = mRequestedGeneration;
        mSeekRequested = false;
    }
    av_frame_unref(mBuffers.frame);
    av_packet_unref(mBuffers.packet);
    int result = avformat_seek_file(&mInput, mStreamIndex, INT64_MIN, timestamp, timestamp, 0);
    if (result >= 0) avcodec_flush_buffers(&mCodec);
    {
        std::lock_guard<std::mutex> lock(mMutex);
        mActiveGeneration = generation;
        mCompletedGeneration = generation;
        mSeekResult = result;
        if (result >= 0) mEnded = false;
        mWake.notify_all();
    }
}

void videoDecoderQueue::receiveDecoded() {
    while (!interrupted()) {
        int result = avcodec_receive_frame(&mCodec, mBuffers.frame);
        if (result == AVERROR(EAGAIN) || result == AVERROR_EOF) return;
        checkDecode(result);
        mPrepare(*mBuffers.frame);
        auto *copy = av_frame_clone(mBuffers.frame);
        if (!copy) throw std::bad_alloc();
        std::shared_ptr<AVFrame> frame(copy, [](AVFrame *f){ av_frame_free(&f); });
        av_frame_unref(mBuffers.frame);
        std::unique_lock<std::mutex> lock(mMutex);
        mWake.wait(lock, [&] {
            return mAbort || mStopped || mSeekRequested || (mPendingSeek < 0 && mFrames.size() < maxQueuedFrames);
        });
        if (mAbort || mStopped || mSeekRequested) return;
        mFrames.emplace_back(std::move(frame), mActiveGeneration);
        mWake.notify_all();
    }
}

void videoDecoderQueue::decode() {
    for (;;) {
        {
            std::unique_lock<std::mutex> lock(mMutex);
            mWake.wait(lock, [&] {
                return mAbort || mStopped || mSeekRequested || (!mEnded && mPendingSeek < 0);
            });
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
            std::lock_guard<std::mutex> lock(mMutex);
            mEnded = true;
            mWake.notify_all();
            continue;
        }
        checkDecode(result);
        if (mBuffers.packet->stream_index == mStreamIndex) {
            result = avcodec_send_packet(&mCodec, mBuffers.packet);
            if (result == AVERROR(EAGAIN)) {
                receiveDecoded();
                if (!interrupted()) result = avcodec_send_packet(&mCodec, mBuffers.packet);
                else result = 0;
            }
            checkDecode(result);
            receiveDecoded();
        }
        if (mDispatch && mBuffers.packet->stream_index != mStreamIndex) mDispatch(*mBuffers.packet);
        av_packet_unref(mBuffers.packet);
    }
}

void videoDecoderQueue::run() {
    try { decode(); }
    catch (...) {
        std::lock_guard<std::mutex> lock(mMutex);
        mError = std::current_exception();
        mWake.notify_all();
    }
}

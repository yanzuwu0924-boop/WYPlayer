#include "videoFrameQueue.h"
#include "playerError.h"

videoFrameQueue::videoFrameQueue(QMutex &mutex, QWaitCondition &wake,
        const QAtomicInt &stopped, const QAtomicInteger<qint64> &pendingSeek,
        const QAtomicInteger<uint64_t> &generation)
    : mMutex(mutex), mWake(wake), mStopped(stopped), mPendingSeek(pendingSeek), mGeneration(generation) {}

bool videoFrameQueue::ended() const { return mEnded; }
void videoFrameQueue::setEnded(bool ended) { mEnded = ended; mWake.wakeAll(); }
void videoFrameQueue::setError(const QString &error) { mError = error; mWake.wakeAll(); }
bool videoFrameQueue::hasError() const { return !mError.isNull(); }
void videoFrameQueue::checkError() const { if (hasError()) throw playerError(mError); }

int videoFrameQueue::receive(AVFrame &target, const QAtomicInt &refreshRequested,
                            QDeadlineTimer deadline) {
    QMutexLocker lock(&mMutex);
    while (!refreshRequested && !mStopped && mPendingSeek < 0 && !hasError() && !mEnded && empty()) {
        if (!mWake.wait(&mMutex, deadline)) break;
    }
    checkError();
    if (mStopped || mPendingSeek >= 0) return AVERROR(EAGAIN);
    if (!empty()) {
        const bool taken = take(target, mGeneration.loadAcquire());
        mWake.wakeAll();
        if (taken) return 0;
    }
    return mEnded ? AVERROR_EOF : AVERROR(EAGAIN);
}

bool videoFrameQueue::full() const { return mFrames.size() >= capacity; }
bool videoFrameQueue::empty() const { return mFrames.isEmpty(); }
int64_t videoFrameQueue::nextTimestamp() const {
    return empty() ? AV_NOPTS_VALUE : mFrames.head().first->best_effort_timestamp;
}
void videoFrameQueue::clear() { mFrames.clear(); }

void videoFrameQueue::push(const QSharedPointer<AVFrame> &frame, uint64_t generation) {
    mFrames.enqueue({frame, generation});
}

bool videoFrameQueue::take(AVFrame &target, uint64_t generation) {
    while (!empty() && mFrames.front().second != generation)
        mFrames.removeFirst();
    if (empty()) return false;
    av_frame_move_ref(&target, mFrames.front().first.data());
    mFrames.removeFirst();
    return true;
}

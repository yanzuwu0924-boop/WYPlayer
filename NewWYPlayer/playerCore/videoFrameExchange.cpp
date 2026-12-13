#include "videoFrameExchange.h"

void videoFrameExchange::notify() {
    if (!mQueued && !mHidden && mPending.ticket) {
        mQueued = true;
        emit refreshRequested();
    }
}

videoFrameExchange::result videoFrameExchange::publish(videoFrame frame) {
    QMutexLocker lock(&mMutex);
    if (mStopped || frame.generation != mGeneration) return result::cancelled;
    const auto ticket = ++mNextTicket;
    frame.ticket = ticket;
    mPending = std::move(frame);
    notify();
    while (!mHidden && mPending.ticket == ticket)
        mChanged.wait(&mMutex);
    if (mSubmitted == ticket) return result::submitted;
    return mPending.ticket == ticket ? result::hidden : result::cancelled;
}

videoFrame videoFrameExchange::pending() {
    QMutexLocker lock(&mMutex);
    mQueued = false;
    return mHidden ? videoFrame{} : mPending;
}

void videoFrameExchange::acknowledge(quint64 ticket) {
    QMutexLocker lock(&mMutex);
    if (!ticket || ticket != mPending.ticket) return;
    mSubmitted = ticket;
    mPending = {};
    mChanged.wakeOne();
}

bool videoFrameExchange::isCurrent(quint64 generation) {
    QMutexLocker lock(&mMutex);
    return !mStopped && generation == mGeneration;
}

void videoFrameExchange::invalidate(quint64 generation) {
    QMutexLocker lock(&mMutex);
    mGeneration = generation;
    mPending = {};
    mChanged.wakeOne();
}

void videoFrameExchange::setHidden(bool hidden) {
    QMutexLocker lock(&mMutex);
    mHidden = hidden;
    if (hidden) mChanged.wakeOne();
    else notify();
}

void videoFrameExchange::stop() {
    QMutexLocker lock(&mMutex);
    mStopped = true;
    mPending = {};
    mChanged.wakeOne();
}

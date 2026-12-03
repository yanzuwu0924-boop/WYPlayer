#include "audioPipeline.h"
#include <chrono>

audioPipeline::audioPipeline(std::atomic<quint64> &bytesRead) : mBytesRead(bytesRead) {}

audioPipeline::~audioPipeline() {
    { std::lock_guard<std::mutex> lock(mMutex); mAbort = true; mWake.notify_all(); }
    if (mThread.joinable()) mThread.join();
}

void audioPipeline::open(const QString &path, int streamIndex, int videoIndex, AVIOInterruptCB callback) {
    mPath = path; mStreamIndex = streamIndex; mVideoIndex = videoIndex; mInterrupt = callback;
    mThread = std::thread(&audioPipeline::run, this);
}

void audioPipeline::seek(qint64 absoluteMs, double speed) {
    std::lock_guard<std::mutex> lock(mMutex);
    mTarget = absoluteMs; mSpeed = speed; ++mSerial;
    mReady = false; mDone = false; mWake.notify_all();
}

void audioPipeline::pause(bool paused) {
    std::lock_guard<std::mutex> lock(mMutex); mPaused = paused; mWake.notify_all();
}

void audioPipeline::setVolume(int percent) {
    std::lock_guard<std::mutex> lock(mMutex); mVolume = percent; mWake.notify_all();
}

void audioPipeline::fill() {
    std::lock_guard<std::mutex> lock(mMutex);
    if (mError) std::rethrow_exception(mError);
}

qint64 audioPipeline::clockMs() const { return mClock.load(); }
bool audioPipeline::finished() const { return mReady && mDone; }
bool audioPipeline::ready() const { return mReady; }

int audioPipeline::interrupt(void *opaque) {
    auto &self = *static_cast<audioPipeline *>(opaque);
    return self.mAbort || (self.mInterrupt.callback && self.mInterrupt.callback(self.mInterrupt.opaque));
}

void audioPipeline::run() {
    try {
        audioTrack track(mBytesRead);
        track.open(mPath, mStreamIndex, mVideoIndex, {interrupt, this});
        uint64_t applied = 0;
        std::unique_lock<std::mutex> lock(mMutex);
        while (!mAbort && !(mInterrupt.callback && mInterrupt.callback(mInterrupt.opaque))) {
            const auto serial = mSerial;
            const auto target = mTarget;
            const auto speed = mSpeed;
            const auto paused = mPaused;
            const auto volume = mVolume;
            const bool changed = serial != applied;
            lock.unlock();
            if (changed) track.seek(target, speed);
            track.setVolume(volume);
            // Prefill a new seek even while paused, without starting the audio device.
            if (changed || (!paused && applied)) track.fill();
            lock.lock();
            if (serial == mSerial) {
                applied = serial;
                track.pause(mPaused || !applied);
                mClock = track.clockMs(); mDone = track.finished(); mReady = applied != 0;
            } else track.pause(true);
            const auto changedControl = [&] {
                return mAbort || mSerial != applied || mPaused != paused || mVolume != volume;
            };
            if (mPaused && serial == mSerial) mWake.wait(lock, changedControl);
            else mWake.wait_for(lock, std::chrono::milliseconds(5), changedControl);
        }
    } catch (...) {
        std::lock_guard<std::mutex> lock(mMutex); mError = std::current_exception(); mWake.notify_all();
    }
}

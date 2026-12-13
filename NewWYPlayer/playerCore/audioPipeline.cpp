#include "audioPipeline.h"
#include "playerError.h"
#include <QDeadlineTimer>
#include <exception>

audioPipeline::audioPipeline(QAtomicInteger<quint64> &bytesRead) : mBytesRead(bytesRead) {}

audioPipeline::~audioPipeline() {
    { QMutexLocker lock(&mMutex); mAbort = true; mWake.wakeAll(); }
    if (mThread) mThread->wait();
}

void audioPipeline::open(const QString &path, int streamIndex, int videoIndex, AVIOInterruptCB callback) {
    mPath = path; mStreamIndex = streamIndex; mVideoIndex = videoIndex; mInterrupt = callback;
    mThread.reset(QThread::create([this, streamIndex] { run(streamIndex); }));
    mThread->start();
}

void audioPipeline::seek(qint64 absoluteMs, double speed, int streamIndex) {
    QMutexLocker lock(&mMutex);
    if (streamIndex >= 0) mStreamIndex = streamIndex;
    mTarget = absoluteMs; mSpeed = speed; ++mSerial;
    mReady = false; mDone = false; mWake.wakeAll();
}

void audioPipeline::pause(bool paused) {
    QMutexLocker lock(&mMutex);
    if (mPaused == paused) return;
    mPaused = paused;
    mWake.wakeOne();
}

void audioPipeline::setVolume(int percent) {
    QMutexLocker lock(&mMutex);
    if (mVolume == percent) return;
    mVolume = percent;
    mWake.wakeOne();
}

void audioPipeline::fill() {
    QMutexLocker lock(&mMutex);
    if (!mError.isNull()) throw playerError(mError);
}

qint64 audioPipeline::clockMs() const { return mClock.loadAcquire(); }
bool audioPipeline::finished() const { return mReady && mDone; }
bool audioPipeline::ready() const { return mReady; }

int audioPipeline::interrupt(void *opaque) {
    auto &self = *static_cast<audioPipeline *>(opaque);
    return self.mAbort || (self.mInterrupt.callback && self.mInterrupt.callback(self.mInterrupt.opaque));
}

void audioPipeline::run(int initialStreamIndex) {
    try {
        audioTrack track(mBytesRead);
        track.open(mPath, initialStreamIndex, mVideoIndex, {interrupt, this});
        uint64_t applied = 0;
        QMutexLocker lock(&mMutex);
        while (!mAbort && !(mInterrupt.callback && mInterrupt.callback(mInterrupt.opaque))) {
            const auto serial = mSerial;
            const int streamIndex = mStreamIndex;
            const auto target = mTarget;
            const auto speed = mSpeed;
            const auto paused = mPaused;
            const auto volume = mVolume;
            const bool changed = serial != applied;
            lock.unlock();
            if (changed) {
                track.selectStream(streamIndex);
                track.seek(target, speed);
            }
            track.setVolume(volume);
            // Prefill a new seek even while paused, without starting the audio device.
            if (changed || (!paused && applied)) track.fill();
            lock.relock();
            if (serial == mSerial) {
                applied = serial;
                track.pause(mPaused || !applied);
                mClock = track.clockMs(); mDone = track.finished(); mReady = applied != 0;
            } else track.pause(true);
            const auto changedControl = [&] {
                return mAbort || mSerial != applied || mPaused != paused || mVolume != volume;
            };
            const QDeadlineTimer deadline = mPaused && serial == mSerial
                ? QDeadlineTimer(QDeadlineTimer::Forever)
                : QDeadlineTimer(5, Qt::PreciseTimer);
            while (!changedControl() && mWake.wait(&mMutex, deadline)) {}
        }
    } catch (const std::exception &error) {
        QMutexLocker lock(&mMutex); mError = QString::fromUtf8(error.what()); mWake.wakeAll();
    }
}

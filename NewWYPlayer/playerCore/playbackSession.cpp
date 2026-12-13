#include "playbackSession.h"
#include "audioPipeline.h"
#include "videoDecoder.h"

#include "mediaResources.h"
#include "playerError.h"
#include <QDeadlineTimer>
#include <QDebug>
#include <QElapsedTimer>
#include <QHash>
#include <QScopedPointer>
#include <QPair>
#include <exception>

extern "C" {
#include <libavformat/avformat.h>
#include <libavutil/pixdesc.h>
#include <libavutil/hwcontext.h>
}

namespace {
constexpr int tracksChanged = 1;
constexpr int painterSizeChanged = 2;

void check(int ret, const char *action) {
    if (ret >= 0) return;
    if (ret == AVERROR_INVALIDDATA)
        throw playerError(QString::fromUtf8(action) + QStringLiteral("，文件可能已损坏或格式不受支持。"));
    if (ret == AVERROR_STREAM_NOT_FOUND)
        throw playerError(QStringLiteral("文件中没有可播放的视频流。"));
    char detail[AV_ERROR_MAX_STRING_SIZE]{};
    av_strerror(ret, detail, sizeof(detail));
    throw playerError(QString::fromUtf8(action) + QStringLiteral(" · ") + QString::fromUtf8(detail));
}

QString sourceColorLabel(AVPixelFormat format, AVColorSpace matrix, AVColorRange range) {
    const auto *desc = av_pix_fmt_desc_get(format);
    const char *name = av_color_space_name(matrix);
    QString label = QString::fromLatin1(name ? name : "?").toUpper();
    if (matrix == AVCOL_SPC_BT709) label = QStringLiteral("BT.709");
    if (matrix == AVCOL_SPC_SMPTE170M || matrix == AVCOL_SPC_BT470BG) label = QStringLiteral("BT.601");
    if (desc) label.prepend(QStringLiteral("%1-bit · ").arg(desc->comp[0].depth));
    return label + (range == AVCOL_RANGE_JPEG ? QStringLiteral(" · 全范围") : QStringLiteral(" · 有限范围"));
}
}

void playbackSession::setPlaybackRate(double rate) {
    const QMutexLocker lock(&mMutex);
    mPlaybackRate = qBound(0.5, rate, 2.0);
}

double playbackSession::playbackRate() const {
    const QMutexLocker lock(&mMutex);
    return mPlaybackRate;
}

void playbackSession::setVolume(int percent) {
    mVolume = percent;
}

qint64 playbackSession::positionMs() const {
    return mPositionMs.loadAcquire();
}

quint64 playbackSession::presentedFrames() const {
    return mPresented.loadRelaxed();
}

quint64 playbackSession::bytesRead() const {
    return mBytesRead.loadRelaxed();
}

bool playbackSession::reachedEnd() const { return mReachedEnd.loadAcquire(); }

playbackSession::playbackSession(const QString &path, decoderBackend backend, bool fullSpeed, qint64 startPositionMs)
    : mPath(path), mBackend(backend), mStartPositionMs(startPositionMs), mFullSpeed(fullSpeed),
      mSubtitles(path, mBytesRead), mThumbnails(path, mBytesRead) {
    connect(&mSubtitles, &subtitlePipeline::failed, this, [this](const QString &message, quint64 revision) {
        if (!mStopped && revision == mSubtitles.revision()) emit subtitleUnavailable(message);
    }, Qt::QueuedConnection);
}

playbackSession::~playbackSession() {
    // 正常关闭时管理器已经收到完成通知。事件循环提前退出时也保护工作线程借用的成员。
    if (isRunning()) {
        stop();
        wait();
    }
}

void playbackSession::setFullSpeed(bool enabled) {
    QMutexLocker guard(&mMutex);
    mFullSpeed = enabled;
    mWake.wakeAll();
}

void playbackSession::setScrubbing(bool active) {
    QMutexLocker guard(&mMutex);
    mScrubbing = active;
    mWake.wakeAll();
}

void playbackSession::startPlayback(void *device, int framesInFlight) {
    if (mStopped || mStarted) return;
    if (mBackend != decoderBackend::painter) {
        if (!device) return renderFailed(QStringLiteral("无法获取视频渲染设备"));
        mDevice = videoFrameAdapter::retainDevice(device, mBackend);
    }
    mStarted = true;
    mRetainedSurfaces = usesD3d12(mBackend) ? framesInFlight : 0;
    start();
}

videoFrameExchange &playbackSession::exchange() { return mExchange; }

decoderBackend playbackSession::backend() const { return mBackend; }

void playbackSession::renderFailed(const QString &error) {
    if (mStopped) return;
    {
        QMutexLocker lock(&mMutex);
        mRenderError = error;
    }
    stop();
    if (!mStarted) {
        qWarning().noquote() << backendLabel(mBackend) << error;
        emit result(error, true);
    }
}

void playbackSession::setPaused(bool value) {
    QMutexLocker guard(&mMutex);
    mPaused = value;
    mWake.wakeAll();
}

void playbackSession::seekTo(qint64 milliseconds) {
    {
        QMutexLocker guard(&mMutex);
        mExchange.invalidate(++mGeneration);
        mPendingSeek = milliseconds;
        mWake.wakeAll();
    }
    publishSubtitle({});
}

void playbackSession::setPainterSize(QSize size) {
    if (size.isEmpty()) return;
    QMutexLocker lock(&mMutex);
    if (size == mPainterSize) return;
    mPainterSize = size;
    mPresentationPending.fetchAndOrRelease(painterSizeChanged);
    mWake.wakeAll();
}

void playbackSession::selectAudioTrack(int streamIndex) {
    if (streamIndex < 0) return;
    QMutexLocker lock(&mMutex);
    mRequestedAudioTrack = streamIndex;
    mPresentationPending.fetchAndOrRelease(tracksChanged);
    mWake.wakeAll();
}

void playbackSession::selectSubtitleTrack(int streamIndex) {
    if (!mSubtitles.selectTrack(streamIndex)) return;
    publishSubtitle({});
    QMutexLocker lock(&mMutex);
    mPresentationPending.fetchAndOrRelease(tracksChanged);
    mWake.wakeAll();
}

thumbnailReader &playbackSession::thumbnails() {
    return mThumbnails;
}

void playbackSession::stop() {
    mThumbnails.stop();
    mSubtitles.cancel();
    QMutexLocker guard(&mMutex);
    mStopped = true;
    requestInterruption();
    mExchange.stop();
    mWake.wakeAll();
}

void playbackSession::queueSubtitle(subtitlePresentation subtitle, quint64 revision, uint64_t generation) {
    {
        QMutexLocker guard(&mMutex);
        mPendingSubtitle = {std::move(subtitle), revision, generation};
        if (mSubtitleDeliveryQueued) return;
        mSubtitleDeliveryQueued = true;
    }
    QMetaObject::invokeMethod(this, [this] {
        subtitleDelivery pending;
        {
            QMutexLocker guard(&mMutex);
            pending = std::move(mPendingSubtitle);
            mSubtitleDeliveryQueued = false;
        }
        if (!mStopped && mGeneration.loadAcquire() == pending.generation && mSubtitles.revision() == pending.revision)
            publishSubtitle(pending.content);
    }, Qt::QueuedConnection);
}

void playbackSession::publishSubtitle(const subtitlePresentation &subtitle) {
    const bool textChanged = subtitle.text != mDisplayedSubtitle.text;
    const bool bitmapChanged = subtitle.bitmap != mDisplayedSubtitle.bitmap;
    mDisplayedSubtitle = subtitle;
    if (textChanged) emit subtitleTextChanged(subtitle.text);
    if (bitmapChanged) emit subtitleBitmapChanged(subtitle.bitmap);
}

void playbackSession::run() {
    QString status = QStringLiteral("播放结束");
    try { play(); }
    catch (const QString &error) { status = error; }
    catch (const std::exception &e) { status = QString::fromUtf8(e.what()); }
    mSubtitles.cancel();
    mThumbnails.stop();
    mSubtitles.wait();
    mThumbnails.wait();
    bool failed = false;
    {
        QMutexLocker lock(&mMutex);
        if (!mRenderError.isEmpty()) status = mRenderError;
        else if (mStopped) status = QStringLiteral("已停止");
        failed = !mRenderError.isEmpty() || (!mStopped && !mReachedEnd);
    }
    if (failed) {
        const auto reason = videoFrameAdapter::deviceFailure(mDevice.data(), mBackend);
        if (!reason.isEmpty()) status += QStringLiteral(" · ") + reason;
        qWarning().noquote() << backendLabel(mBackend) << "position(ms)" << positionMs()
                             << "frames" << presentedFrames() << status;
    }
    emit result(status, failed);
}

void playbackSession::play() {
    fileInput file(mBytesRead);
    mediaResources media;
    media.input = avformat_alloc_context();
    if (!media.input) throw playerError(QStringLiteral("无法分配音视频缓冲区"));
    media.input->interrupt_callback = {[](void *self) -> int {
        return static_cast<playbackSession *>(self)->mStopped.loadAcquire();
    }, this};
    file.open(media.input, mPath);
    check(avformat_open_input(&media.input, mPath.toUtf8().constData(), nullptr, nullptr), "打开视频失败");
    check(avformat_find_stream_info(media.input, nullptr), "读取媒体信息失败");
    const AVCodec *preferred = nullptr;
    const int index = av_find_best_stream(media.input, AVMEDIA_TYPE_VIDEO, -1, -1, &preferred, 0);
    if (index == AVERROR_DECODER_NOT_FOUND)
        throw playerError(QStringLiteral("当前版本没有可用的解码器来播放此视频"));
    check(index, "找不到视频流");
    AVStream *stream = media.input->streams[index];
    const auto *decoder = videoFrameAdapter::selectDecoder(mBackend, *preferred);
    media.codec = avcodec_alloc_context3(decoder);
    if (!media.codec) throw playerError(QStringLiteral("无法分配音视频缓冲区"));
    check(avcodec_parameters_to_context(media.codec, stream->codecpar), "初始化视频参数失败");
    videoFrameAdapter adapter(mBackend, mDevice.data(), *media.codec);
    media.codec->pkt_timebase = stream->time_base;
    // 让解码输出携带输入包所属的定位序号，不能根据出帧时刻反推。
    media.codec->flags |= AV_CODEC_FLAG_COPY_OPAQUE;
    media.codec->thread_count = usesSoftwareDecoder(mBackend) ? 0 : 1;
    // D3D12 还要保留 Qt 已提交、GPU 尚未读取完的帧。
    if (!usesSoftwareDecoder(mBackend))
        media.codec->extra_hw_frames = videoFrameQueue::capacity + 3 + mRetainedSurfaces;
    check(avcodec_open2(media.codec, decoder, nullptr), "打开视频解码器失败");
    media.frame = av_frame_alloc();
    if (!media.frame) throw playerError(QStringLiteral("无法分配音视频缓冲区"));

    const auto rate = av_guess_frame_rate(media.input, stream, nullptr);
    const double interval = rate.num > 0 && rate.den > 0 ? av_q2d(av_inv_q(rate)) : 1.0 / 30;
    constexpr AVRational msBase{1, 1000};
    constexpr AVRational containerBase{1, AV_TIME_BASE};
    const auto timeBase = stream->time_base;
    const qint64 videoDuration = stream->duration > 0 ? av_rescale_q(stream->duration, timeBase, msBase)
        : media.input->duration > 0 ? av_rescale_q(media.input->duration, containerBase, msBase) : 0;
    qint64 origin = stream->start_time;
    if (origin == AV_NOPTS_VALUE && media.input->start_time != AV_NOPTS_VALUE)
        origin = av_rescale_q(media.input->start_time, containerBase, timeBase);
    const AVCodec *audioDecoder = nullptr;
    int audioIndex = qMax(-1, av_find_best_stream(media.input, AVMEDIA_TYPE_AUDIO, -1, index, &audioDecoder, 0));
    const auto audioTracks = audioTrack::availableTracks(*media.input);
    QHash<int, qint64> audioDurations;
    const auto videoStartMs = origin == AV_NOPTS_VALUE ? 0 : av_rescale_q(origin, timeBase, msBase);
    for (const auto &track : audioTracks) {
        if (!track.supported) continue;
        const auto *audioStream = media.input->streams[track.streamIndex];
        const auto start = audioStream->start_time == AV_NOPTS_VALUE ? 0 : audioStream->start_time;
        const auto end = audioStream->duration > 0
            ? av_rescale_q(start + audioStream->duration, audioStream->time_base, msBase) - videoStartMs : 0;
        audioDurations.insert(track.streamIndex, qMax<qint64>(videoDuration, end));
    }
    qint64 duration = audioDurations.value(audioIndex, videoDuration);
    const bool seekable = media.input->pb && (media.input->pb->seekable & AVIO_SEEKABLE_NORMAL);
    if (seekable && duration > 0 && mStartPositionMs > 0) {
        QMutexLocker lock(&mMutex);
        // A user seek made while opening takes priority over the saved bookmark.
        if (mGeneration == 0) { mExchange.invalidate(++mGeneration); mPendingSeek = qMin(mStartPositionMs, duration - 1); }
    }
    if (seekable) mThumbnails.configure(index, videoStartMs, videoDuration);
    emit timelineReady(duration, seekable && duration > 0);
    emit audioTracksReady(audioTracks, audioIndex);
    int defaultSubtitleTrack;
    const auto subtitleTracks = subtitlePipeline::availableTracks(*media.input, defaultSubtitleTrack);
    for (unsigned i = 0; i < media.input->nb_streams; ++i)
        if (int(i) != index) media.input->streams[i]->discard = AVDISCARD_ALL;
    const auto sessionInterrupt = media.input->interrupt_callback;
    QScopedPointer<audioPipeline> audio;
    bool alignAudio = true;
    double speed = playbackRate();
    bool preview = false;
    qint64 tailTarget = -1;
    int lastReadyTrack = -1;
    auto publishAudioSelection = [&] {
        const auto newDuration = audioDurations.value(audioIndex, videoDuration);
        if (duration != newDuration) {
            duration = newDuration;
            emit timelineReady(duration, seekable && duration > 0);
        }
        emit audioTrackChanged(audioIndex);
    };
    auto audioError = [&](const std::exception &error) {
        audio.reset();
        // 全速播放或定位期间可以先选轨，直到新轨预填成功才替换回退目标。
        audioIndex = audioIndex == lastReadyTrack ? -1 : lastReadyTrack;
        lastReadyTrack = -1;
        alignAudio = true;
        if (!mStopped) {
            publishAudioSelection();
            emit audioUnavailable(QString::fromUtf8(error.what()));
        }
    };
    auto prepareAudio = [&](qint64 absoluteMs) {
        const double requested = playbackRate();
        if (speed != requested) {
            speed = requested;
            alignAudio = true;
        }
        if (mFullSpeed) {
            if (audio) audio->pause(true);
            alignAudio = true;
            return;
        }
        while (audioIndex >= 0 && !mStopped && mPendingSeek < 0 && !mFullSpeed) {
            try {
                if (!audio) {
                    audio.reset(new audioPipeline(mBytesRead));
                    audio->open(mPath, audioIndex, index, sessionInterrupt);
                }
                if (alignAudio) audio->seek(absoluteMs, speed, audioIndex);
                alignAudio = false;
                audio->setVolume(mVolume);
                audio->fill();
                audio->pause(mPaused || mScrubbing);
                while (!audio->ready() && !mStopped && mPendingSeek < 0 && !mFullSpeed) {
                    audio->fill();
                    QMutexLocker lock(&mMutex);
                    if (mRequestedAudioTrack >= 0 && mRequestedAudioTrack != audioIndex) return;
                    mWake.wait(&mMutex, QDeadlineTimer(5, Qt::PreciseTimer));
                }
                if (audio->ready()) lastReadyTrack = audioIndex;
                return;
            } catch (const std::exception &error) { audioError(error); }
        }
    };
    videoFrameQueue frames(mMutex, mWake, mStopped, mPendingSeek, mGeneration);
    videoDecoder producer(*media.input, *media.codec, index,
        mMutex, mWake, mStopped, mPendingSeek, frames);
    bool queueEnded = false;
    bool receivedFrame = false;
    qint64 discardBefore = AV_NOPTS_VALUE;
    qint64 nextPosition = 0;
    auto deadline = QDeadlineTimer::current(Qt::PreciseTimer);
    QElapsedTimer catchUp;
    int64_t lastPts = AV_NOPTS_VALUE;
    int width = 0, height = 0;
    double aspect = 0;
    QPair<AVPixelFormat, QPair<AVColorSpace, AVColorRange>> previousColor{AV_PIX_FMT_NONE, {AVCOL_SPC_UNSPECIFIED, AVCOL_RANGE_UNSPECIFIED}};
    qint64 shownAbsoluteMs = 0;
    uint64_t shownGeneration = 0;
    uint64_t subtitleGeneration = 0;
    quint64 subtitleRevision = 0;
    subtitlePresentation shownSubtitle;
    auto subtitleWaitDeadline = [&] {
        // 暂停或等帧时，仅在字幕读取可能更新当前台词时定时检查。
        return mSubtitles.needsOutputPolling() ? QDeadlineTimer(25, Qt::PreciseTimer)
                                             : QDeadlineTimer(QDeadlineTimer::Forever);
    };
    auto refreshSubtitle = [&](bool positionOrTrackChanged) {
        const bool outputChanged = mSubtitles.takeOutputChanged();
        if (!positionOrTrackChanged && !outputChanged) return;
        const auto revision = mSubtitles.revision();
        const auto generation = mGeneration.loadAcquire();
        if (!revision || !mPresented.loadRelaxed() || shownGeneration != generation || mPendingSeek >= 0) return;
        if (revision != subtitleRevision || generation != subtitleGeneration) {
            shownSubtitle = {};
            subtitleRevision = revision;
            subtitleGeneration = generation;
        }
        const auto subtitle = mSubtitles.presentationAt(shownAbsoluteMs, revision);
        if (subtitle.text == shownSubtitle.text && subtitle.bitmap == shownSubtitle.bitmap) return;
        shownSubtitle = subtitle;
        queueSubtitle(subtitle, revision, generation);
    };
    auto applyTrackChange = [&](int requested) {
        if (audioIndex == requested || !audioDurations.contains(requested)) return;
        audioIndex = requested;
        alignAudio = true;
        publishAudioSelection();
        if (!mFullSpeed && !mStopped && mPendingSeek < 0) {
            const auto absoluteMs = mPositionMs.loadAcquire() +
                (origin == AV_NOPTS_VALUE ? 0 : av_rescale_q(origin, timeBase, msBase));
            prepareAudio(absoluteMs);
        }
    };
    QSize painterSize;
    auto refreshPresentation = [&] {
        int changes = 0;
        int requested = -1;
        if (mPresentationPending.loadAcquire()) {
            QMutexLocker lock(&mMutex);
            changes = mPresentationPending.fetchAndStoreOrdered(0);
            painterSize = mPainterSize;
            requested = mRequestedAudioTrack;
            mRequestedAudioTrack = -1;
        }
        if (changes & tracksChanged) applyTrackChange(requested);
        refreshSubtitle(changes & tracksChanged);
        // 播放中由下一帧应用尺寸。暂停或音频收尾时只重画当前帧，不推进时钟。
        if ((changes & painterSizeChanged) && (mPaused || mScrubbing || queueEnded)
            && !mStopped && mPendingSeek < 0) {
            auto resized = adapter.resizePainterFrame(painterSize, mGeneration.loadAcquire());
            if (!resized.image.isNull()) mExchange.publish(std::move(resized));
        }
    };
    auto receive = [&] {
        while (!mStopped && mPendingSeek < 0) {
            const auto generation = mGeneration.loadAcquire();
            refreshPresentation();
            int ret = frames.receive(*media.frame, mPresentationPending, subtitleWaitDeadline());
            if (ret == AVERROR_EOF) { queueEnded = true; return; }
            if (ret == AVERROR(EAGAIN)) return;
            check(ret, "读取解码帧失败");
            AVFrame &f = *media.frame;
            receivedFrame = true;
            auto pts = f.best_effort_timestamp;
            if (origin == AV_NOPTS_VALUE && pts != AV_NOPTS_VALUE) origin = pts;
            if (discardBefore != AV_NOPTS_VALUE && pts != AV_NOPTS_VALUE && pts < discardBefore) {
                av_frame_unref(media.frame);
                continue;
            }
            discardBefore = AV_NOPTS_VALUE;
            if (!adapter.accepts(f)) throw playerError(QStringLiteral("未收到所选解码器的视频帧"));
            if (f.color_trc == AVCOL_TRC_SMPTE2084 || f.color_trc == AVCOL_TRC_ARIB_STD_B67)
                throw playerError(QStringLiteral("当前版本支持 SDR 视频，尚未实现 HDR 显示"));
            auto sar = f.sample_aspect_ratio;
            double ratio = double(f.width) / f.height * (sar.num > 0 && sar.den > 0 ? av_q2d(sar) : 1.);
            const auto inputFormat = f.hw_frames_ctx
                ? reinterpret_cast<const AVHWFramesContext *>(f.hw_frames_ctx->data)->sw_format
                : AVPixelFormat(f.format);
            const auto color = qMakePair(inputFormat, qMakePair(f.colorspace, f.color_range));
            if (width != f.width || height != f.height || ratio != aspect || color != previousColor) {
                emit picture(f.width, f.height, ratio, sourceColorLabel(inputFormat, f.colorspace, f.color_range));
                previousColor = color;
            }
            const qint64 position = pts == AV_NOPTS_VALUE ? nextPosition : av_rescale_q(pts - origin, timeBase, msBase);
            const qint64 absoluteMs = position + (origin == AV_NOPTS_VALUE ? 0 : av_rescale_q(origin, timeBase, msBase));
            if (!preview && !mPaused && !mScrubbing && tailTarget < 0) prepareAudio(absoluteMs);
            if (width && !mFullSpeed && !preview) {
                double delta = pts != AV_NOPTS_VALUE && lastPts != AV_NOPTS_VALUE
                             ? (double(pts) - double(lastPts)) * av_q2d(stream->time_base) : interval;
                deadline = QDeadlineTimer::addNSecs(deadline, qRound64((delta >= 0 && delta < 10 ? delta : interval) * 1e9 / speed));
                if (audio && audio->ready() && !audio->finished() && !alignAudio) {
                    const auto delay = absoluteMs - audio->clockMs();
                    if (delay < 10000)
                        deadline = QDeadlineTimer::addNSecs(QDeadlineTimer::current(Qt::PreciseTimer), qRound64(delay * 1e6 / speed));
                }
                QMutexLocker lock(&mMutex);
                // 队列追上音频时只送显仍在显示时段内的帧。保留末帧和变帧率视频中的长帧。
                const auto lateNs = QDeadlineTimer::current(Qt::PreciseTimer).deadlineNSecs() - deadline.deadlineNSecs();
                const auto toleranceNs = qMax<qint64>(20000000, qRound64(interval * 1e9 / speed));
                auto playing = [&] { return !mStopped && !mFullSpeed && !mPaused && !mScrubbing && mPendingSeek < 0; };
                // 持续过载时仍需定期显示新画面，避免一直丢帧。
                if (lateNs > toleranceNs && playing() && (!catchUp.isValid() || catchUp.elapsed() < 100)) {
                    // 严重落后时，给生产者一次短暂补帧机会，避免每清空一次队列就补播一帧。
                    if (frames.empty() && !frames.ended() && !frames.hasError() && lateNs > 2 * toleranceNs)
                        mWake.wait(&mMutex, QDeadlineTimer(8, Qt::PreciseTimer));
                    const auto nextPts = frames.nextTimestamp();
                    const bool nextDue = pts == AV_NOPTS_VALUE || nextPts == AV_NOPTS_VALUE ||
                        (double(nextPts) - double(pts)) * av_q2d(timeBase) <= lateNs * speed / 1e9;
                    if (playing() && !frames.empty() && nextDue) {
                        lock.unlock();
                        if (!catchUp.isValid()) catchUp.start();
                        lastPts = pts;
                        nextPosition = position + qRound64(interval * 1000);
                        av_frame_unref(media.frame);
                        continue;
                    }
                }
                while (!deadline.hasExpired() && playing()) {
                    if (!mPresentationPending)
                        mWake.wait(&mMutex, qMin(deadline, QDeadlineTimer(60, Qt::PreciseTimer)));
                    lock.unlock();
                    refreshPresentation();
                    if (audio && !mPaused && !mScrubbing && !mFullSpeed) {
                        try { audio->fill(); } catch (const std::exception &error) { audioError(error); }
                    }
                    lock.relock();
                }
                if (mStopped || mPendingSeek >= 0) return;
                if (mFullSpeed) deadline = QDeadlineTimer::current(Qt::PreciseTimer);
            } else deadline = QDeadlineTimer::current(Qt::PreciseTimer);
            if (mPresented.loadRelaxed() && (mScrubbing || (mPaused && !preview))) {
                if (audio) audio->pause(true);
                QMutexLocker lock(&mMutex);
                while (!mStopped && (mScrubbing || mPaused) && mPendingSeek < 0) {
                    if (!mPresentationPending) mWake.wait(&mMutex, subtitleWaitDeadline());
                    lock.unlock();
                    refreshPresentation();
                    lock.relock();
                }
                if (mStopped || mPendingSeek >= 0) return;
                deadline = QDeadlineTimer::current(Qt::PreciseTimer);
                lock.unlock();
                if (audio && !mFullSpeed && !alignAudio) audio->pause(false);
            }
            preview = false;
            if (mStopped || mPendingSeek >= 0 || generation != mGeneration.loadAcquire()) {
                av_frame_unref(media.frame);
                return;
            }
            catchUp.invalidate();
            width = f.width; height = f.height; aspect = ratio; lastPts = pts;
            const auto outcome = mExchange.publish(adapter.prepare(f, 1.0 / interval, generation, painterSize));
            if (outcome == videoFrameExchange::result::cancelled || mStopped ||
                generation != mGeneration.loadAcquire()) return;
            shownAbsoluteMs = absoluteMs;
            shownGeneration = generation;
            mPositionMs = qMax<qint64>(0, position);
            nextPosition = position + qRound64(interval * 1000);
            mSubtitles.advanceTo(shownAbsoluteMs);
            if (outcome == videoFrameExchange::result::submitted && mPresented.fetchAndAddRelaxed(1) == 0) {
                mSubtitles.selectTrack(defaultSubtitleTrack);
                emit subtitleTracksReady(subtitleTracks, defaultSubtitleTrack);
                emit startedPlayback();
            }
            refreshSubtitle(true);
        }
    };
    while (!mStopped) {
        if (audio && (mPaused || mScrubbing || mFullSpeed)) audio->pause(true);
        qint64 target;
        uint64_t seekGeneration;
        {
            QMutexLocker lock(&mMutex);
            target = mPendingSeek.fetchAndStoreOrdered(-1);
            seekGeneration = mGeneration.loadAcquire();
        }
        if (target >= 0) {
            // The right endpoint selects the last frame interval, before end-of-stream.
            const qint64 last = qMax<qint64>(0, videoDuration - qMax<qint64>(1, qRound64(interval * 1000)));
            const qint64 targetMs = qMin(target, last);
            const qint64 stamp = (origin == AV_NOPTS_VALUE ? 0 : origin) + av_rescale_q(targetMs, msBase, timeBase);
            av_frame_unref(media.frame);
            if (audio) audio->pause(true);
            const int seekResult = producer.seek(stamp, seekGeneration);
            if (mPendingSeek >= 0 || mStopped) continue;
            if (seekResult >= 0) {
                const auto originMs = origin == AV_NOPTS_VALUE ? 0 : av_rescale_q(origin, timeBase, msBase);
                mSubtitles.seekTo(originMs + targetMs);
                if (audio) audio->pause(true);
                alignAudio = true;
                preview = mPaused;
                tailTarget = target >= videoDuration && duration > videoDuration ? target : -1;
                queueEnded = false;
                discardBefore = stamp;
                nextPosition = targetMs;
                mPositionMs = targetMs;
                width = 0;
                lastPts = AV_NOPTS_VALUE;
                deadline = QDeadlineTimer::current(Qt::PreciseTimer);
            } else {
                emit seekFailed(QStringLiteral("无法跳转到所选位置"));
                shownGeneration = seekGeneration;
                refreshSubtitle(true);
                // A seek request may have interrupted receive() with decoded frames pending.
                receive();
            }
        }
        receive();
        if (mStopped || mPendingSeek >= 0) continue;
        if (!queueEnded) continue;
        if (!receivedFrame) throw playerError(QStringLiteral("未能解码任何视频帧，文件可能已损坏或当前方案不支持此格式"));
        // Let the device consume remaining PCM, including a longer audio tail.
        const qint64 originMs = origin == AV_NOPTS_VALUE ? 0 : av_rescale_q(origin, timeBase, msBase);
        if (alignAudio && !mFullSpeed && !mStopped && mPendingSeek < 0 && audioIndex >= 0) {
            const qint64 start = tailTarget >= 0 ? tailTarget : mPositionMs.loadAcquire();
            prepareAudio(originMs + start);
            if (audio && mPaused) audio->pause(true);
        }
        while (audio && !audio->finished() && !mStopped && !mFullSpeed && mPendingSeek < 0) {
            refreshPresentation();
            if (!audio) break;
            if (speed != playbackRate()) {
                prepareAudio(originMs + mPositionMs.loadAcquire());
                if (!audio) break;
            }
            audio->setVolume(mVolume);
            audio->pause(mPaused || mScrubbing);
            if (!mPaused && !mScrubbing) {
                try { audio->fill(); } catch (const std::exception &error) { audioError(error); break; }
                mPositionMs = qMax(mPositionMs.loadAcquire(), audio->clockMs() - originMs);
            }
            QMutexLocker lock(&mMutex);
            mWake.wait(&mMutex, QDeadlineTimer(10, Qt::PreciseTimer));
        }
        if (mPendingSeek >= 0) continue;
        if (!mStopped && duration > 0) mPositionMs = duration;
        if (!mStopped) mReachedEnd = true;
        break;
    }
}

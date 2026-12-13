#include "playback.h"
#include "audioPipeline.h"
#include "videoDecoderQueue.h"
#include "softwareD3d11Renderer.h"
#include "subtitleChannel.h"
#include "mediaResources.h"
#include <chrono>
#include <tuple>
#include <d3d12.h>
extern "C" {
#include <libavformat/avformat.h>
#include <libavutil/pixdesc.h>
#include <libavutil/hwcontext_d3d12va.h>
}

namespace {
void check(int ret, const char *action) {
    if (ret >= 0) return;
    char detail[AV_ERROR_MAX_STRING_SIZE]{};
    av_strerror(ret, detail, sizeof(detail));
    throw std::runtime_error(std::string(action) + " · " + detail);
}

AVPixelFormat selectFormat(AVCodecContext *codec, const AVPixelFormat *choices) {
    auto wanted = *static_cast<AVPixelFormat *>(codec->opaque);
    for (; *choices != AV_PIX_FMT_NONE && *choices != wanted; ++choices) {}
    if (*choices == AV_PIX_FMT_NONE) return AV_PIX_FMT_NONE;
    if (wanted == AV_PIX_FMT_D3D12) {
        AVBufferRef *frames = nullptr;
        int ret = avcodec_get_hw_frames_parameters(codec, codec->hw_device_ctx, wanted, &frames);
        if (ret >= 0) {
            auto *context = reinterpret_cast<AVHWFramesContext *>(frames->data);
            auto *hw = static_cast<AVD3D12VAFramesContext *>(context->hwctx);
            // Decode references and the pixel shader may read a surface concurrently.
            // Retained AVFrames keep the decoder from recycling a surface still in flight.
            hw->flags = D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS;
            ret = av_hwframe_ctx_init(frames);
        }
        if (ret < 0) {
            av_buffer_unref(&frames);
            av_log(codec, AV_LOG_ERROR, "Cannot create shader-readable D3D12 decode surfaces: %d\n", ret);
            return AV_PIX_FMT_NONE;
        }
        av_buffer_unref(&codec->hw_frames_ctx);
        codec->hw_frames_ctx = frames;
    }
    return wanted;
}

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
    mPlaybackRate.store(qBound(0.5, rate, 2.0));
    if (mSubtitles) mSubtitles->setPlaybackState(mPaused||mScrubbing,mPlaybackRate,mFullSpeed);
}

void playbackSession::setVolume(int percent) {
    mVolume = percent;
}

qint64 playbackSession::positionMs() const {
    return mPositionMs.load();
}

quint64 playbackSession::presentedFrames() const {
    return mPresented.load(std::memory_order_relaxed);
}

quint64 playbackSession::bytesRead() const {
    return mBytesRead.load(std::memory_order_relaxed);
}

bool playbackSession::reachedEnd() const { return mReachedEnd.load(); }

playbackSession::playbackSession(QString path, decoderBackend backend, QWindow *window, bool fullSpeed, qint64 startPositionMs)
    : mPath(std::move(path)), mBackend(backend), mWindow(window),
      mHandle(reinterpret_cast<HWND>(window->winId())), mStartPositionMs(startPositionMs), mFullSpeed(fullSpeed) {}

void playbackSession::setFullSpeed(bool enabled) {
    std::lock_guard<std::mutex> guard(mMutex);
    mFullSpeed = enabled;
    if (mSubtitles) mSubtitles->setPlaybackState(mPaused||mScrubbing,mPlaybackRate,mFullSpeed);
    mWake.notify_all();
}

void playbackSession::setScrubbing(bool active) {
    std::lock_guard<std::mutex> guard(mMutex);
    mScrubbing = active;
    if (mSubtitles) mSubtitles->setPlaybackState(mPaused||mScrubbing,mPlaybackRate,mFullSpeed);
    mWake.notify_all();
}

void playbackSession::setPaused(bool value) {
    std::lock_guard<std::mutex> guard(mMutex);
    mPaused = value;
    if (mSubtitles) mSubtitles->setPlaybackState(mPaused||mScrubbing,mPlaybackRate,mFullSpeed);
    mWake.notify_all();
}

void playbackSession::seekTo(qint64 milliseconds) {
    std::lock_guard<std::mutex> guard(mMutex);
    ++mGeneration;
    if (mSubtitles) mSubtitles->invalidate();
    mPendingSeek = milliseconds;
    mWake.notify_all();
}

void playbackSession::stop() {
    std::lock_guard<std::mutex> guard(mMutex);
    mStopped = true;
    if (mSubtitles) mSubtitles->invalidate();
    mWake.notify_all();
}

void playbackSession::setSubtitleChannel(std::shared_ptr<subtitleChannel> channel) {
    mSubtitles=std::move(channel);
    if (mSubtitles) mSubtitles->setPlaybackState(mPaused||mScrubbing,mPlaybackRate,mFullSpeed);
}

void playbackSession::run() {
    QString status = QStringLiteral("播放结束");
    try { play(); }
    catch (const std::exception &e) { status = QString::fromUtf8(e.what()); }
    emit result(mStopped ? QStringLiteral("已停止") : status);
}

void playbackSession::play() {
    const bool software = mBackend == decoderBackend::software;
    AVPixelFormat format = AV_PIX_FMT_NONE;
    fileInput file(mBytesRead);
    mediaResources media;
    media.input = avformat_alloc_context();
    if (!media.input) throw std::bad_alloc();
    media.input->interrupt_callback = {[](void *self) -> int {
        return static_cast<playbackSession *>(self)->mStopped.load();
    }, this};
    file.open(media.input, mPath);
    check(avformat_open_input(&media.input, mPath.toUtf8().constData(), nullptr, nullptr), "打开视频失败");
    check(avformat_find_stream_info(media.input, nullptr), "读取媒体信息失败");
    const AVCodec *decoder = nullptr;
    int index = av_find_best_stream(media.input, AVMEDIA_TYPE_VIDEO, -1, -1, &decoder, 0);
    check(index, "找不到视频流");
    AVStream *stream = media.input->streams[index];
    auto type = mBackend == decoderBackend::cuda ? AV_HWDEVICE_TYPE_CUDA :
                mBackend == decoderBackend::dxva2 ? AV_HWDEVICE_TYPE_DXVA2 :
                mBackend == decoderBackend::d3d12 ? AV_HWDEVICE_TYPE_D3D12VA : AV_HWDEVICE_TYPE_D3D11VA;
    if (!software) for (int i = 0; const auto *cfg = avcodec_get_hw_config(decoder, i); ++i) {
        if (cfg->device_type == type && (cfg->methods & AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX)) {
            format = cfg->pix_fmt;
            break;
        }
    }
    if (!software && format == AV_PIX_FMT_NONE) throw std::runtime_error("所选后端不支持此视频编码");
    media.codec = avcodec_alloc_context3(decoder);
    if (!media.codec) throw std::bad_alloc();
    check(avcodec_parameters_to_context(media.codec, stream->codecpar), "初始化视频参数失败");
    auto renderer = software ? std::unique_ptr<videoRenderer>(new softwareD3d11Renderer(mHandle)) :
        mBackend == decoderBackend::cuda ? cudaRenderer(mWindow) : directRenderer(mBackend, mHandle);
    QByteArray device = renderer->deviceName();
    if (!software) check(av_hwdevice_ctx_create(&media.codec->hw_device_ctx, type,
          device.isEmpty() ? nullptr : device.constData(), nullptr, 0), "创建硬件解码设备失败");
    media.codec->opaque = &format;
    media.codec->get_format = selectFormat;
    if (software) media.codec->get_format = [](AVCodecContext *, const AVPixelFormat *choices) {
        for (; *choices != AV_PIX_FMT_NONE; ++choices) {
            const auto *desc = av_pix_fmt_desc_get(*choices);
            if (desc && !(desc->flags & AV_PIX_FMT_FLAG_HWACCEL)) return *choices;
        }
        return AV_PIX_FMT_NONE;
    };
    media.codec->pkt_timebase = stream->time_base;
    media.codec->thread_count = software ? 0 : 1;
    // Queue + producer/consumer references; D3D12 additionally retains three GPU submissions.
    if (!software) media.codec->extra_hw_frames = videoDecoderQueue::maxQueuedFrames + 2 +
        (mBackend == decoderBackend::d3d12 ? 3 : 0);
    check(avcodec_open2(media.codec, decoder, nullptr), software ? "打开软件解码器失败" : "打开硬件解码器失败");
    media.frame = av_frame_alloc();
    if (!media.frame) throw std::bad_alloc();

    using Clock = std::chrono::steady_clock;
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
    int audioIndex = av_find_best_stream(media.input, AVMEDIA_TYPE_AUDIO, -1, index, nullptr, 0);
    qint64 duration = videoDuration;
    if (audioIndex >= 0) {
        auto *track = media.input->streams[audioIndex];
        if (track->duration > 0) {
            const auto start = track->start_time == AV_NOPTS_VALUE ? 0 : track->start_time;
            const auto videoStartMs = origin == AV_NOPTS_VALUE ? 0 : av_rescale_q(origin, timeBase, msBase);
            duration = qMax<qint64>(duration, av_rescale_q(start + track->duration, track->time_base, msBase) - videoStartMs);
        }
    }
    const bool seekable = duration > 0 && media.input->pb && (media.input->pb->seekable & AVIO_SEEKABLE_NORMAL);
    if (seekable && mStartPositionMs > 0) {
        std::lock_guard<std::mutex> lock(mMutex);
        // A user seek made while opening takes priority over the saved bookmark.
        if (mGeneration == 0) { ++mGeneration; mPendingSeek = qMin(mStartPositionMs, duration - 1); }
    }
    emit timelineReady(duration, seekable);
    std::shared_ptr<const subtitleSource> subtitleDescription;
    if (mSubtitles) {
        try {
            subtitleDescription=subtitleChannel::describe(*media.input,index);
            mSubtitles->configure(subtitleDescription);
            emit subtitlesReady();
        } catch (const std::exception &error) {
            mSubtitles->select(-1);
            emit subtitlesUnavailable(QStringLiteral("字幕不可用：")+QString::fromUtf8(error.what()));
        }
    }
    for (unsigned i = 0; i < media.input->nb_streams; ++i)
        if (int(i) != index) {
            bool subtitle=false;
            if (subtitleDescription) for (const auto &track:subtitleDescription->tracks)
                subtitle |= track.supported && track.index==int(i);
            media.input->streams[i]->discard = subtitle ? AVDISCARD_DEFAULT : AVDISCARD_ALL;
        }
    const auto sessionInterrupt = media.input->interrupt_callback;
    std::unique_ptr<audioPipeline> audio;
    bool alignAudio = true;
    double speed = mPlaybackRate.load();
    bool preview = false;
    qint64 tailTarget = -1;
    auto audioError = [&](const std::exception &error) {
        audio.reset();
        audioIndex = -1;
        if (!mStopped) emit audioUnavailable(QString::fromUtf8(error.what()));
    };
    auto prepareAudio = [&](qint64 absoluteMs) {
        const double requested = mPlaybackRate.load();
        if (speed != requested) {
            speed = requested;
            alignAudio = true;
        }
        if (mFullSpeed) {
            if (audio) audio->pause(true);
            alignAudio = true;
        } else if (audioIndex >= 0) {
            try {
                if (!audio) {
                    audio = std::make_unique<audioPipeline>(mBytesRead);
                    audio->open(mPath, audioIndex, index, sessionInterrupt);
                }
                if (alignAudio) audio->seek(absoluteMs, speed);
                alignAudio = false;
                audio->setVolume(mVolume);
                audio->fill();
                audio->pause(mPaused || mScrubbing);
                while (!audio->ready() && !mStopped && mPendingSeek < 0 && !mFullSpeed) {
                    audio->fill();
                    std::unique_lock<std::mutex> lock(mMutex);
                    mWake.wait_for(lock, std::chrono::milliseconds(5));
                }
            } catch (const std::exception &error) { audioError(error); }
        }
    };
    videoDecoderQueue producer(*media.input, *media.codec, index,
        mMutex, mWake, mStopped, mPendingSeek, mGeneration, [&](AVFrame &frame) {
            resolveColor(frame, *media.codec, *stream->codecpar);
            frame.sample_aspect_ratio = av_guess_sample_aspect_ratio(media.input, stream, &frame);
        }, [this](const AVPacket &packet) { if (mSubtitles) mSubtitles->submit(packet); });
    bool queueEnded = false;
    qint64 discardBefore = AV_NOPTS_VALUE;
    qint64 nextPosition = 0;
    auto deadline = Clock::now();
    int64_t lastPts = AV_NOPTS_VALUE;
    int width = 0, height = 0;
    double aspect = 0;
    auto previousColor = std::make_tuple(AV_PIX_FMT_NONE, AVCOL_SPC_UNSPECIFIED, AVCOL_RANGE_UNSPECIFIED);
    auto receive = [&] {
        while (!mStopped && mPendingSeek < 0) {
            const auto generation = mGeneration.load();
            int ret = producer.receive(*media.frame);
            if (ret == AVERROR_EOF) { queueEnded = true; return; }
            if (ret == AVERROR(EAGAIN)) return;
            check(ret, "读取解码帧失败");
            AVFrame &f = *media.frame;
            auto pts = f.best_effort_timestamp;
            if (origin == AV_NOPTS_VALUE && pts != AV_NOPTS_VALUE) origin = pts;
            if (discardBefore != AV_NOPTS_VALUE && pts != AV_NOPTS_VALUE && pts < discardBefore) {
                av_frame_unref(media.frame);
                continue;
            }
            discardBefore = AV_NOPTS_VALUE;
            if (!software && (f.format != format || !f.hw_frames_ctx)) throw std::runtime_error("未收到所选设备的硬件帧");
            if (f.color_trc == AVCOL_TRC_SMPTE2084 || f.color_trc == AVCOL_TRC_ARIB_STD_B67)
                throw std::runtime_error("当前版本支持 SDR 视频，尚未实现 HDR 显示");
            auto sar = f.sample_aspect_ratio;
            double ratio = double(f.width) / f.height * (sar.num > 0 && sar.den > 0 ? av_q2d(sar) : 1.);
            const auto inputFormat = software ? static_cast<AVPixelFormat>(f.format) :
                reinterpret_cast<const AVHWFramesContext *>(f.hw_frames_ctx->data)->sw_format;
            const auto color = std::make_tuple(inputFormat, f.colorspace, f.color_range);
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
                deadline += std::chrono::duration_cast<Clock::duration>(
                    std::chrono::duration<double>((delta >= 0 && delta < 10 ? delta : interval) / speed));
                if (audio && audio->ready() && !audio->finished() && !alignAudio) {
                    const auto delay = absoluteMs - audio->clockMs();
                    if (delay >= -500 && delay < 10000)
                        deadline = Clock::now() + std::chrono::microseconds(qRound64(delay * 1000.0 / speed));
                }
                std::unique_lock<std::mutex> lock(mMutex);
                while (Clock::now() < deadline && !mStopped && !mFullSpeed && !mPaused && !mScrubbing && mPendingSeek < 0) {
                    mWake.wait_until(lock, std::min(deadline, Clock::now() + std::chrono::milliseconds(60)));
                    lock.unlock();
                    if (audio && !mPaused && !mScrubbing && !mFullSpeed) {
                        try { audio->fill(); } catch (const std::exception &error) { audioError(error); }
                    }
                    lock.lock();
                }
                if (mStopped || mPendingSeek >= 0) return;
                if (mFullSpeed) deadline = Clock::now();
            } else deadline = Clock::now();
            if (mScrubbing || (mPaused && !preview)) {
                if (audio) audio->pause(true);
                std::unique_lock<std::mutex> lock(mMutex);
                mWake.wait(lock, [&]{ return mStopped || (!mScrubbing && !mPaused) || mPendingSeek >= 0; });
                if (mStopped || mPendingSeek >= 0) return;
                deadline = Clock::now();
                lock.unlock();
                if (audio && !mFullSpeed && !alignAudio) audio->pause(false);
            }
            preview = false;
            if (mStopped || mPendingSeek >= 0 || generation != mGeneration.load()) {
                av_frame_unref(media.frame);
                return;
            }
            width = f.width; height = f.height; aspect = ratio; lastPts = pts;
            renderer->present(f);
            mPositionMs = qMax<qint64>(0, position);
            if (mSubtitles) mSubtitles->present(absoluteMs,QSize(f.width,f.height),
                f.duration>0 ? av_rescale_q(f.duration,timeBase,msBase) : qRound64(interval*1000));
            nextPosition = position + qRound64(interval * 1000);
            mPresented.fetch_add(1, std::memory_order_relaxed);
            av_frame_unref(media.frame);
        }
    };
    while (!mStopped) {
        if (audio && (mPaused || mScrubbing || mFullSpeed)) audio->pause(true);
        const qint64 target = mPendingSeek.exchange(-1);
        if (target >= 0) {
            // The right endpoint selects the last frame interval, before end-of-stream.
            const qint64 last = qMax<qint64>(0, videoDuration - qMax<qint64>(1, qRound64(interval * 1000)));
            const qint64 targetMs = qMin(target, last);
            const qint64 stamp = (origin == AV_NOPTS_VALUE ? 0 : origin) + av_rescale_q(targetMs, msBase, timeBase);
            av_frame_unref(media.frame);
            if (audio) audio->pause(true);
            const int seekResult = producer.seek(stamp, mGeneration.load());
            if (mPendingSeek >= 0 || mStopped) continue;
            if (seekResult >= 0) {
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
                deadline = Clock::now();
            } else {
                emit seekFailed(QStringLiteral("无法跳转到所选位置"));
                // A seek request may have interrupted receive() with decoded frames pending.
                receive();
            }
        }
        receive();
        if (mStopped || mPendingSeek >= 0) continue;
        if (!queueEnded) continue;
        // Let the device consume remaining PCM, including a longer audio tail.
        const qint64 originMs = origin == AV_NOPTS_VALUE ? 0 : av_rescale_q(origin, timeBase, msBase);
        if (alignAudio && !mFullSpeed && !mStopped && mPendingSeek < 0 && audioIndex >= 0) {
            const qint64 start = tailTarget >= 0 ? tailTarget : mPositionMs.load();
            prepareAudio(originMs + start);
            if (audio && mPaused) audio->pause(true);
        }
        while (audio && !audio->finished() && !mStopped && !mFullSpeed && mPendingSeek < 0) {
            if (speed != mPlaybackRate.load()) {
                prepareAudio(originMs + mPositionMs.load());
                if (!audio) break;
            }
            audio->setVolume(mVolume);
            audio->pause(mPaused || mScrubbing);
            if (!mPaused && !mScrubbing) {
                try { audio->fill(); } catch (const std::exception &error) { audioError(error); break; }
                mPositionMs = qMax(mPositionMs.load(), audio->clockMs() - originMs);
            }
            std::unique_lock<std::mutex> lock(mMutex);
            mWake.wait_for(lock, std::chrono::milliseconds(10));
        }
        if (mPendingSeek >= 0) continue;
        if (!mStopped && duration > 0) mPositionMs = duration;
        if (!mStopped) mReachedEnd = true;
        break;
    }
}

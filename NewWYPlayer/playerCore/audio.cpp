#include "audio.h"
#include <SDL.h>
#include <string.h>
#include <QMutex>
#include <QStringList>
#include "playerError.h"
extern "C" {
#include <libavutil/avstring.h>
#include <libavfilter/buffersink.h>
#include <libavfilter/buffersrc.h>
}

namespace {
void require(int ret, const char *what) {
    if (ret >= 0) return;
    char error[AV_ERROR_MAX_STRING_SIZE]{};
    av_strerror(ret, error, sizeof(error));
    throw playerError(QString::fromUtf8(what) + QStringLiteral(" · ") + QString::fromUtf8(error));
}
// SDL 的子系统计数跨会话共用；换片时串行更新，音轨设备仍由各会话独占。
QMutex audioSubsystemMutex;
constexpr int frameBytes = 2 * sizeof(int16_t);
}

audioTrack::audioTrack(QAtomicInteger<quint64> &bytesRead) : mFile(bytesRead) {}

void audioTrack::setVolume(int percent) {
    mVolume = percent;
}

audioTrack::~audioTrack() {
    if (mDevice) SDL_CloseAudioDevice(mDevice);
    if (mInitialized) {
        QMutexLocker lock(&audioSubsystemMutex);
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
    }
    swr_free(&mSwr);
    av_channel_layout_uninit(&mLayout);
    avfilter_graph_free(&mTempo);
    av_frame_free(&mTempoFrame);
    av_frame_free(&mFrame);
    av_packet_free(&mPacket);
    avcodec_free_context(&mCodec);
    avformat_close_input(&mInput);
}

QList<audioTrackInfo> audioTrack::availableTracks(const AVFormatContext &input) {
    QList<audioTrackInfo> tracks;
    for (unsigned i = 0; i < input.nb_streams; ++i) {
        const auto *stream = input.streams[i];
        const auto *params = stream->codecpar;
        if (params->codec_type != AVMEDIA_TYPE_AUDIO) continue;
        QStringList label{QStringLiteral("音轨 %1").arg(tracks.size() + 1)};
        for (const char *key : {"language", "title"}) {
            const auto *tag = av_dict_get(stream->metadata, key, nullptr, 0);
            if (tag && *tag->value) label.append(QString::fromUtf8(tag->value));
        }
        label.append(QString::fromLatin1(avcodec_get_name(params->codec_id)).toUpper());
        if (params->ch_layout.nb_channels > 0)
            label.append(QStringLiteral("%1 声道").arg(params->ch_layout.nb_channels));
        const bool supported = avcodec_find_decoder(params->codec_id) != nullptr;
        if (!supported) label.append(QStringLiteral("暂不支持"));
        tracks.append({int(i), label.join(QStringLiteral(" · ")), supported});
    }
    return tracks;
}

void audioTrack::open(const QString &path, int streamIndex, int videoIndex, AVIOInterruptCB interrupt) {
    mInput = avformat_alloc_context();
    if (!mInput) throw playerError(QStringLiteral("无法分配音视频缓冲区"));
    mInput->interrupt_callback = interrupt;
    mFile.open(mInput, path);
    require(avformat_open_input(&mInput, path.toUtf8().constData(), nullptr, nullptr), "打开音轨失败");
    require(avformat_find_stream_info(mInput, nullptr), "读取音轨失败");
    // Matroska cues commonly index only video. Seeking on the audio track can
    // scan gigabytes before returning, even though the target cluster is indexed.
    if (av_match_name("matroska", mInput->iformat->name) &&
        videoIndex >= 0 && unsigned(videoIndex) < mInput->nb_streams &&
        mInput->streams[videoIndex]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO)
        mSeekIndex = videoIndex;
    selectStream(streamIndex);
    mPacket = av_packet_alloc();
    mFrame = av_frame_alloc();
    if (!mPacket || !mFrame) throw playerError(QStringLiteral("无法分配音视频缓冲区"));
    {
        QMutexLocker lock(&audioSubsystemMutex);
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) < 0) throw playerError(QString::fromUtf8(SDL_GetError()));
        mInitialized = true;
    }
    SDL_AudioSpec want{}, got{};
    want.freq = mCodec->sample_rate > 0 ? mCodec->sample_rate : 48000;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = 512;
    want.userdata = this;
    want.callback = consume;
    mDevice = SDL_OpenAudioDevice(nullptr, 0, &want, &got, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE);
    if (!mDevice) throw playerError(QString::fromUtf8(SDL_GetError()));
    mRate = got.freq;
    mRing.resize(mRate * frameBytes);
}

void audioTrack::selectStream(int streamIndex) {
    if (streamIndex < 0 || unsigned(streamIndex) >= mInput->nb_streams ||
        mInput->streams[streamIndex]->codecpar->codec_type != AVMEDIA_TYPE_AUDIO)
        throw playerError(QStringLiteral("音轨不可用"));
    if (mIndex == streamIndex) return;
    if (mDevice) pause(true);
    const auto *stream = mInput->streams[streamIndex];
    const auto *decoder = avcodec_find_decoder(stream->codecpar->codec_id);
    if (!decoder) throw playerError(QStringLiteral("缺少音频解码器"));
    avcodec_free_context(&mCodec);
    mCodec = avcodec_alloc_context3(decoder);
    if (!mCodec) throw playerError(QStringLiteral("无法分配音频解码器"));
    require(avcodec_parameters_to_context(mCodec, stream->codecpar), "读取音频参数失败");
    mCodec->pkt_timebase = stream->time_base;
    require(avcodec_open2(mCodec, decoder, nullptr), "打开音频解码器失败");
    mIndex = streamIndex;
    for (unsigned i = 0; i < mInput->nb_streams; ++i)
        mInput->streams[i]->discard = int(i) == mIndex ? AVDISCARD_DEFAULT : AVDISCARD_ALL;
}

void audioTrack::pause(bool value) {
    if (mPaused != value) SDL_PauseAudioDevice(mDevice, value);
    mPaused = value;
}

void audioTrack::resetTempo(double speed) {
    avfilter_graph_free(&mTempo);
    mTempoDrained = mTempoFlushed = false;
    mSpeed = speed;
    if (speed == 1.0) return;
    mTempo = avfilter_graph_alloc();
    if (!mTempoFrame) mTempoFrame = av_frame_alloc();
    if (!mTempo || !mTempoFrame) throw playerError(QStringLiteral("无法分配音视频缓冲区"));
    mTempo->nb_threads = 1;
    const QByteArray args = "sample_rate=" + QByteArray::number(mRate) +
            ":sample_fmt=s16:channel_layout=stereo:time_base=1/" + QByteArray::number(mRate);
    AVFilterContext *stretch = nullptr;
    require(avfilter_graph_create_filter(&mSource, avfilter_get_by_name("abuffer"), "input", args.constData(),
                                         nullptr, mTempo), "创建变速输入失败");
    require(avfilter_graph_create_filter(&stretch, avfilter_get_by_name("atempo"), "tempo",
                                         QByteArray::number(speed).constData(), nullptr, mTempo), "创建变速器失败");
    require(avfilter_graph_create_filter(&mSink, avfilter_get_by_name("abuffersink"), "output",
                                         nullptr, nullptr, mTempo), "创建变速输出失败");
    require(avfilter_link(mSource, 0, stretch, 0), "连接变速输入失败");
    require(avfilter_link(stretch, 0, mSink, 0), "连接变速输出失败");
    require(avfilter_graph_config(mTempo, nullptr), "配置音频变速失败");
}

void audioTrack::seek(qint64 ms, double speed) {
    pause(true);
    SDL_LockAudioDevice(mDevice);
    mBuffered = mRead = mWrite = 0;
    SDL_UnlockAudioDevice(mDevice);
    auto *stream = mInput->streams[mIndex];
    auto stamp = av_rescale_q(ms, {1,1000}, stream->time_base);
    // Before the first audio packet, synthesize silence up to the track start.
    if (stream->start_time != AV_NOPTS_VALUE) stamp = qMax<int64_t>(stamp, stream->start_time);
    int ret;
    if (mSeekIndex >= 0) {
        const auto anchor = av_rescale_q_rnd(stamp, stream->time_base, mInput->streams[mSeekIndex]->time_base,
                                             AV_ROUND_DOWN);
        ret = av_seek_frame(mInput, mSeekIndex, anchor, AVSEEK_FLAG_BACKWARD);
        if (ret < 0 && ret != AVERROR_EXIT)
            ret = av_seek_frame(mInput, mIndex, stamp, AVSEEK_FLAG_BACKWARD);
    } else {
        ret = av_seek_frame(mInput, mIndex, stamp, AVSEEK_FLAG_BACKWARD);
    }
    require(ret, "音轨定位失败");
    avcodec_flush_buffers(mCodec);
    swr_free(&mSwr);
    av_packet_unref(mPacket);
    av_frame_unref(mFrame);
    mDraining = mEof = false;
    mOffset = mCount = 0;
    mEnd = mBlockStart = av_rescale(ms, mRate, 1000);
    mNextBlockStart = AV_NOPTS_VALUE;
    mOriginMs = ms;
    mQueuedFrames = 0;
    resetTempo(speed);
}

bool audioTrack::decodeBlock() {
    while (!mEof) {
        int ret = avcodec_receive_frame(mCodec, mFrame);
        if (ret == AVERROR_EOF) {
            int remaining = mSwr ? swr_get_out_samples(mSwr, 0) : 0;
            if (remaining > 0) {
                mPcm.resize(remaining * frameBytes);
                auto *out = reinterpret_cast<uint8_t *>(mPcm.data());
                mCount = swr_convert(mSwr, &out, remaining, nullptr, 0);
                require(mCount, "排空音频转换失败");
                mBlockStart = mNextBlockStart == AV_NOPTS_VALUE ? mEnd : mNextBlockStart;
                mNextBlockStart = mBlockStart + mCount;
                mOffset = 0;
                if (mCount) return true;
            }
            mEof = true;
            return false;
        }
        if (ret == AVERROR(EAGAIN)) {
            if (mDraining) throw playerError(QStringLiteral("音频解码器排空失败"));
            ret = av_read_frame(mInput, mPacket);
            if (ret == AVERROR_EOF) {
                require(avcodec_send_packet(mCodec, nullptr), "排空音轨失败");
                mDraining = true;
            } else {
                require(ret, "读取音频包失败");
                if (mPacket->stream_index == mIndex)
                    require(avcodec_send_packet(mCodec, mPacket), "提交音频包失败");
                av_packet_unref(mPacket);
            }
            continue;
        }
        require(ret, "音频解码失败");
        AVChannelLayout &layout = mFrame->ch_layout;
        if (layout.order == AV_CHANNEL_ORDER_UNSPEC && layout.nb_channels > 0)
            av_channel_layout_default(&layout, layout.nb_channels);
        auto format = static_cast<AVSampleFormat>(mFrame->format);
        if (!mSwr || av_channel_layout_compare(&layout, &mLayout) != 0 || format != mFormat || mFrame->sample_rate != mInputRate) {
            swr_free(&mSwr);
            require(av_channel_layout_copy(&mLayout, &layout), "读取音频声道布局失败");
            mFormat = format;
            mInputRate = mFrame->sample_rate;
            const AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
            require(swr_alloc_set_opts2(&mSwr, &stereo, AV_SAMPLE_FMT_S16, mRate,
                                        &mLayout, mFormat, mInputRate, 0, nullptr), "配置音频转换失败");
            require(swr_init(mSwr), "初始化音频转换失败");
        }
        int capacity = swr_get_out_samples(mSwr, mFrame->nb_samples);
        require(capacity, "计算音频缓冲大小失败");
        mPcm.resize(capacity * frameBytes);
        auto *out = reinterpret_cast<uint8_t *>(mPcm.data());
        const AVRational outputBase{1, mRate};
        mBlockStart = mNextBlockStart == AV_NOPTS_VALUE ? mEnd : mNextBlockStart;
        if (mFrame->best_effort_timestamp != AV_NOPTS_VALUE) {
            const auto timestamp = av_rescale_q(mFrame->best_effort_timestamp, mCodec->pkt_timebase, outputBase)
                                 - swr_get_delay(mSwr, mRate);
            // Coarse container timestamps may jitter by up to two ticks. Keep
            // adjacent PCM samples contiguous, but honor real gaps and seeks.
            const auto tolerance = av_rescale_q_rnd(2, mCodec->pkt_timebase, outputBase, AV_ROUND_UP) + 1;
            if (mNextBlockStart == AV_NOPTS_VALUE || qAbs(timestamp - mBlockStart) > tolerance)
                mBlockStart = timestamp;
        }
        mCount = swr_convert(mSwr, &out, capacity, const_cast<const uint8_t **>(mFrame->extended_data), mFrame->nb_samples);
        require(mCount, "音频转换失败");
        mNextBlockStart = mBlockStart + mCount;
        av_frame_unref(mFrame);
        mOffset = 0;
        if (mCount) return true;
    }
    return false;
}

void audioTrack::queue(const void *data, int frames) {
    const int bytes = frames * frameBytes;
    const int first = qMin(bytes, int(mRing.size()) - mWrite);
    SDL_LockAudioDevice(mDevice);
    memcpy(mRing.data() + mWrite, data, first);
    memcpy(mRing.data(), static_cast<const char *>(data) + first, bytes - first);
    mWrite = (mWrite + bytes) % mRing.size();
    mBuffered += bytes;
    SDL_UnlockAudioDevice(mDevice);
    mQueuedFrames += frames;
}

void SDLCALL audioTrack::consume(void *user, Uint8 *stream, int size) {
    auto &a = *static_cast<audioTrack *>(user);
    memset(stream, 0, size);
    const int bytes = qMin(size, a.mBuffered.loadAcquire());
    if (!bytes) return;
    const int first = qMin(bytes, int(a.mRing.size()) - a.mRead);
    auto *src = reinterpret_cast<const Uint8 *>(a.mRing.constData());
    const int level = a.mVolume.loadAcquire() * SDL_MIX_MAXVOLUME / 100;
    SDL_MixAudioFormat(stream, src + a.mRead, AUDIO_S16SYS, first, level);
    if (bytes > first) SDL_MixAudioFormat(stream + first, src, AUDIO_S16SYS, bytes - first, level);
    a.mRead = (a.mRead + bytes) % a.mRing.size();
    a.mBuffered -= bytes;
}

int audioTrack::readAligned(char *output, int frames) {
    int written = 0;
    while (written < frames) {
        if (mOffset == mCount && !decodeBlock()) break;
        int n;
        if (mBlockStart + mOffset > mEnd) {
            n = int(qMin<qint64>(frames - written, mBlockStart + mOffset - mEnd));
            memset(output + written * frameBytes, 0, n * frameBytes);
        } else {
            mOffset += int(qMin<qint64>(mCount - mOffset, mEnd - mBlockStart - mOffset));
            n = qMin(mCount - mOffset, frames - written);
            memcpy(output + written * frameBytes, mPcm.constData() + mOffset * frameBytes, n * frameBytes);
            mOffset += n;
        }
        mEnd += n;
        written += n;
    }
    return written;
}

void audioTrack::fill() {
    int needed = mRate / 5 - mBuffered / frameBytes;
    while (needed > 0) {
        const int chunk = qMin(needed, 1024);
        if (!mTempo) {
            char pcm[1024 * frameBytes];
            int n = readAligned(pcm, chunk);
            if (!n) break;
            queue(pcm, n);
            needed -= n;
            continue;
        }
        av_frame_unref(mTempoFrame);
        int ret = av_buffersink_get_samples(mSink, mTempoFrame, chunk);
        if (ret == AVERROR_EOF) { mTempoDrained = true; break; }
        if (ret != AVERROR(EAGAIN)) {
            require(ret, "读取变速音频失败");
            queue(mTempoFrame->data[0], mTempoFrame->nb_samples);
            needed -= mTempoFrame->nb_samples;
            continue;
        }
        mTempoFrame->nb_samples = 1024;
        mTempoFrame->format = AV_SAMPLE_FMT_S16;
        av_channel_layout_default(&mTempoFrame->ch_layout, 2);
        mTempoFrame->sample_rate = mRate;
        mTempoFrame->pts = mEnd;
        require(av_frame_get_buffer(mTempoFrame, 0), "分配变速音频缓冲失败");
        mTempoFrame->nb_samples = readAligned(reinterpret_cast<char *>(mTempoFrame->data[0]), 1024);
        if (mTempoFrame->nb_samples) {
            require(av_buffersrc_add_frame(mSource, mTempoFrame), "提交变速音频失败");
        } else if (!mTempoFlushed) {
            require(av_buffersrc_add_frame(mSource, nullptr), "排空变速音频失败");
            mTempoFlushed = true;
        } else break;
    }
}

qint64 audioTrack::clockMs() const {
    return mOriginMs + qRound64((mQueuedFrames - mBuffered / frameBytes) * (1000.0 * mSpeed / mRate));
}

bool audioTrack::finished() const { return (mTempo ? mTempoDrained : mEof) && mBuffered == 0; }

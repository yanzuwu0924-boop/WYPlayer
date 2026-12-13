#include "subtitleChannel.h"
#include <stdexcept>
#include <QStringList>
extern "C" {
#include <libavcodec/avcodec.h>
}

std::shared_ptr<const subtitleSource> subtitleChannel::describe(const AVFormatContext &input, int videoIndex) {
    auto result = std::make_shared<subtitleSource>();
    const auto *video = input.streams[videoIndex]->codecpar;
    result->videoSize = QSize(video->width, video->height);
    qsizetype fontBytes = 0;
    for (unsigned i = 0; i < input.nb_streams; ++i) {
        const auto &stream = *input.streams[i];
        const auto &par = *stream.codecpar;
        if (par.codec_type == AVMEDIA_TYPE_SUBTITLE) {
            subtitleTrack track;
            track.index = int(i); track.timeBase = stream.time_base;
            const auto *decoder = avcodec_find_decoder(par.codec_id);
            const auto *descriptor = avcodec_descriptor_get(par.codec_id);
            track.supported = decoder && descriptor && (descriptor->props & AV_CODEC_PROP_TEXT_SUB);
            track.preferred = stream.disposition & (AV_DISPOSITION_DEFAULT | AV_DISPOSITION_FORCED);
            QStringList parts{QString::number(result->tracks.size() + 1)};
            for (const char *key : {"language", "title"})
                if (auto *tag = av_dict_get(stream.metadata, key, nullptr, 0)) parts << QString::fromUtf8(tag->value);
            parts << QString::fromLatin1(avcodec_get_name(par.codec_id)).toUpper();
            if (!track.supported) parts << QStringLiteral("暂不支持");
            track.label = parts.join(QStringLiteral(" · "));
            auto *copy = avcodec_parameters_alloc();
            if (!copy) throw std::bad_alloc();
            track.parameters = {copy, [](AVCodecParameters *p) { avcodec_parameters_free(&p); }};
            if (avcodec_parameters_copy(copy, &par) < 0) throw std::bad_alloc();
            result->tracks.push_back(std::move(track));
        } else if (par.codec_type == AVMEDIA_TYPE_ATTACHMENT && par.extradata_size > 0) {
            const auto *name = av_dict_get(stream.metadata, "filename", nullptr, 0);
            const auto filename = name ? QByteArray(name->value) : QByteArray();
            const auto ext = filename.toLower();
            if (!(ext.endsWith(".ttf") || ext.endsWith(".otf") || ext.endsWith(".ttc"))) continue;
            if (par.extradata_size > 8 * 1024 * 1024 || fontBytes + par.extradata_size > 32 * 1024 * 1024) continue;
            result->fonts.push_back({filename, QByteArray(reinterpret_cast<const char *>(par.extradata), par.extradata_size)});
            fontBytes += par.extradata_size;
        }
    }
    return result;
}

void subtitleChannel::configure(std::shared_ptr<const subtitleSource> source) {
    std::lock_guard<std::mutex> guard(mMutex);
    mSource = std::move(source);
    if (mSelected == -2) {
        mSelected = -1;
        for (const auto &track : mSource->tracks) if (track.supported) {
            if (mSelected < 0 || track.preferred) mSelected = track.index;
            if (track.preferred) break;
        }
    } else if (mSelected >= 0) {
        bool found = false;
        for (const auto &track : mSource->tracks) found |= track.supported && track.index == mSelected;
        if (!found) mSelected = -1;
    }
    mVideoSize = mSource->videoSize;
    ++mRevision; mWake.notify_all();
}

std::shared_ptr<const subtitleSource> subtitleChannel::source() const {
    std::lock_guard<std::mutex> guard(mMutex); return mSource;
}

void subtitleChannel::select(int index) {
    std::lock_guard<std::mutex> guard(mMutex);
    if (mSource && index >= 0) {
        bool found = false;
        for (const auto &track : mSource->tracks) found |= track.supported && track.index == index;
        if (!found) index = -1;
    }
    mSelected = index; ++mDiscontinuity; ++mRevision; mWake.notify_all();
}

int subtitleChannel::selected() const { std::lock_guard<std::mutex> guard(mMutex); return mSelected; }

void subtitleChannel::submit(const AVPacket &packet) {
    std::lock_guard<std::mutex> guard(mMutex);
    if (mStopped || !mError.isEmpty()) return;
    bool supported = false;
    if (mSource) for (const auto &track : mSource->tracks)
        supported |= track.supported && track.index == packet.stream_index;
    if (!supported) return;
    if (packet.size < 0 || mQueuedBytes + packet.size > 8 * 1024 * 1024 || mPackets.size() >= 2048) {
        mError = QStringLiteral("字幕数据超过缓冲上限，已关闭字幕；视频继续播放。");
        mSelected = -1; mPackets.clear(); mQueuedBytes = 0;
    } else {
        auto *copy = av_packet_clone(&packet);
        if (!copy) { mError = QStringLiteral("无法分配字幕包，已关闭字幕。"); mSelected = -1; }
        else { mPackets.emplace_back(copy, [](AVPacket *p) { av_packet_free(&p); }); mQueuedBytes += packet.size; }
    }
    ++mRevision; mWake.notify_all();
}

qint64 subtitleChannel::clockMs() const {
    if (!mValid || mPaused || mFullSpeed) return mPositionMs;
    const auto elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-mClockAnchor).count();
    return qMin(mFrameEndMs,mPositionMs+qRound64(elapsed*mRate));
}

void subtitleChannel::setPlaybackState(bool paused, double rate, bool fullSpeed) {
    std::lock_guard<std::mutex> guard(mMutex);
    mPositionMs=clockMs();mClockAnchor=std::chrono::steady_clock::now();
    mPaused=paused;mRate=rate;mFullSpeed=fullSpeed;
    ++mRevision;mWake.notify_all();
}

void subtitleChannel::present(qint64 absoluteMs, QSize videoSize, qint64 frameDurationMs) {
    std::lock_guard<std::mutex> guard(mMutex);
    mClockAnchor=std::chrono::steady_clock::now();mFrameEndMs=absoluteMs+qMax<qint64>(1,frameDurationMs);
    mPositionMs = absoluteMs; mVideoSize = videoSize; mValid = true;
    ++mRevision; mWake.notify_all();
}

void subtitleChannel::invalidate() {
    std::lock_guard<std::mutex> guard(mMutex); mValid = false; ++mDiscontinuity; ++mRevision; mWake.notify_all();
}

void subtitleChannel::stop() {
    std::lock_guard<std::mutex> guard(mMutex);
    mStopped = true; mValid = false; mPackets.clear(); mQueuedBytes = 0; ++mRevision; mWake.notify_all();
}

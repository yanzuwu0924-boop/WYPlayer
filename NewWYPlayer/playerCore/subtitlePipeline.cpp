#include "subtitlePipeline.h"
#include "fileinput.h"
#include "mediaResources.h"
#include "playerError.h"
#include <QRegularExpression>
#include <QScopeGuard>
#include <QStringList>
#include <QtEndian>
#include <algorithm>
#include <cstring>
#include <exception>
#include <utility>

namespace {
constexpr AVRational msBase{1, 1000};
constexpr AVRational usBase{1, AV_TIME_BASE};
constexpr qint64 seekPrerollMs = 30000;
constexpr qint64 readAheadMs = 4000;
constexpr qint64 pgsInterleaveMarginMs = 1000;
constexpr qsizetype maxTextBytes = 512 * 1024;
constexpr qsizetype maxBitmapBytes = 32 * 1024 * 1024;
constexpr qsizetype maxBitmapFrameBytes = maxBitmapBytes / 2;
constexpr qsizetype maxCues = 128;

bool supportsSubtitleCodec(AVCodecID codec) {
    return codec == AV_CODEC_ID_SUBRIP || codec == AV_CODEC_ID_ASS || codec == AV_CODEC_ID_SSA ||
        codec == AV_CODEC_ID_MOV_TEXT || codec == AV_CODEC_ID_HDMV_PGS_SUBTITLE;
}

bool hasPgsComposition(const AVPacket &packet) {
    // FFmpeg 输入由段类型、两字节长度和段数据组成。PCS 的固定字段占 11 字节。
    auto *data = packet.data;
    int remaining = packet.size;
    while (remaining >= 3) {
        const auto length = qFromBigEndian<quint16>(data + 1);
        if (length > remaining - 3) break;
        if (data[0] == 0x16 && length >= 11) return true;
        remaining -= 3 + length;
        data += 3 + length;
    }
    return false;
}

subtitleBitmapPtr copyBitmap(const AVSubtitle &subtitle, QSize canvas, qsizetype &bytes) {
    if (canvas.isEmpty()) return {};
    auto bitmap = QSharedPointer<subtitleBitmap>::create();
    bitmap->canvas = canvas;
    for (unsigned i = 0; i < subtitle.num_rects; ++i) {
        const auto *tile = subtitle.rects[i];
        if (!tile || tile->type != SUBTITLE_BITMAP || !tile->data[0] || !tile->data[1] ||
            tile->w <= 0 || tile->w > canvas.width() || tile->h <= 0 || tile->h > canvas.height() ||
            tile->linesize[0] < tile->w || tile->nb_colors != 256) return {};
        const qsizetype stride = (qsizetype(tile->w) + 3) & ~qsizetype(3);
        const qsizetype tileBytes = stride * tile->h + tile->nb_colors * qsizetype(sizeof(QRgb));
        if (tileBytes > maxBitmapFrameBytes - bytes) return {};
        QImage image(tile->w, tile->h, QImage::Format_Indexed8);
        if (image.isNull()) return {};
        const auto *palette = reinterpret_cast<const QRgb *>(tile->data[1]);
        image.setColorTable(QList<QRgb>(palette, palette + tile->nb_colors));
        for (int row = 0; row < tile->h; ++row)
            memcpy(image.scanLine(row), tile->data[0] + qsizetype(row) * tile->linesize[0], tile->w);
        bytes += tileBytes;
        bitmap->tiles.append({QPoint(tile->x, tile->y), image});
    }
    return bitmap;
}

QString dialogueText(QStringView event) {
    // FFmpeg 输出 Matroska 形式的 ASS 事件，正文从第九个字段开始。
    for (int field = 0; field < 8; ++field) {
        const auto separator = event.indexOf(u',');
        if (separator < 0) return {};
        event = event.sliced(separator + 1);
    }
    static const QRegularExpression drawingMode(QStringLiteral(R"(\\p\s*(\d+)(?=\s*(?:\\|$)))"));
    QString text;
    bool drawing = false;
    for (qsizetype i = 0; i < event.size(); ++i) {
        const auto ch = event.at(i);
        if (ch == u'{') {
            const auto end = event.indexOf(u'}', i + 1);
            if (end >= 0) {
                auto commands = drawingMode.globalMatchView(event.sliced(i + 1, end - i - 1));
                while (commands.hasNext()) drawing = commands.next().capturedView(1).toInt() != 0;
                i = end;
                continue;
            }
        }
        if (drawing) continue;
        if (ch == u'\\' && i + 1 < event.size()) {
            const auto next = event.at(i + 1);
            if (next == u'N' || next == u'n' || next == u'h') {
                text += next == u'h' ? u' ' : u'\n';
                ++i;
                continue;
            }
            if (next == u'{' || next == u'}') {
                text += next;
                ++i;
                continue;
            }
        }
        text += ch;
    }
    return text.trimmed();
}
}

subtitlePipeline::subtitlePipeline(const QString &path, QAtomicInteger<quint64> &bytesRead)
    : mPath(path), mBytesRead(bytesRead) {}

subtitlePipeline::~subtitlePipeline() {
    cancel();
    wait();
}

QList<subtitleTrackInfo> subtitlePipeline::availableTracks(const AVFormatContext &input, int &defaultTrack) {
    QList<subtitleTrackInfo> tracks;
    defaultTrack = -1;
    bool hasPreferredTrack = false;
    for (unsigned i = 0; i < input.nb_streams; ++i) {
        const auto *stream = input.streams[i];
        const auto &parameters = *stream->codecpar;
        if (parameters.codec_type != AVMEDIA_TYPE_SUBTITLE) continue;
        const bool supported = supportsSubtitleCodec(parameters.codec_id) && avcodec_find_decoder(parameters.codec_id);
        const bool preferred = stream->disposition & (AV_DISPOSITION_DEFAULT | AV_DISPOSITION_FORCED);
        if (supported && (defaultTrack < 0 || (preferred && !hasPreferredTrack))) {
            defaultTrack = int(i);
            hasPreferredTrack = preferred;
        }
        QStringList parts{QStringLiteral("字幕 %1").arg(tracks.size() + 1)};
        for (const char *key : {"language", "title"}) {
            const auto *tag = av_dict_get(stream->metadata, key, nullptr, 0);
            if (tag && *tag->value) parts.append(QString::fromUtf8(tag->value));
        }
        parts.append(QString::fromLatin1(avcodec_get_name(parameters.codec_id)).toUpper());
        if (!supported) parts.append(QStringLiteral("暂不支持"));
        tracks.append({int(i), parts.join(QStringLiteral(" · ")), supported,
                       parameters.codec_id == AV_CODEC_ID_HDMV_PGS_SUBTITLE});
    }
    return tracks;
}

bool subtitlePipeline::selectTrack(int streamIndex) {
    QMutexLocker lock(&mMutex);
    if (mStopping || mStreamIndex == streamIndex) return false;
    mStreamIndex = streamIndex;
    restartRead();
    if (streamIndex >= 0 && !isRunning()) start(QThread::LowPriority);
    return true;
}

void subtitlePipeline::advanceTo(qint64 absoluteMs) {
    QMutexLocker lock(&mMutex);
    mPositionMs = absoluteMs;
    const auto removed = discardExpired();
    if (mStopping || mStreamIndex < 0) return;
    if ((mWaitingForSpace && removed) || absoluteMs >= mResumeAtMs) {
        mReading.storeRelease(true);
        mWake.wakeOne();
    }
}

void subtitlePipeline::seekTo(qint64 absoluteMs) {
    QMutexLocker lock(&mMutex);
    mPositionMs = absoluteMs;
    if (!mStopping && mStreamIndex >= 0) restartRead();
}

void subtitlePipeline::restartRead() {
    mCues.clear();
    mQueuedBytes = 0;
    mReadFromMs = mPositionMs;
    mBitmapReadThrough = INT64_MIN;
    mOutputChanged.storeRelease(false);
    mReading.storeRelease(mStreamIndex >= 0);
    ++mRevision;
    mWake.wakeOne();
}

quint64 subtitlePipeline::revision() const { return mRevision.loadAcquire(); }

bool subtitlePipeline::takeOutputChanged() {
    return mOutputChanged.loadRelaxed() && mOutputChanged.fetchAndStoreAcquire(false);
}

bool subtitlePipeline::needsOutputPolling() const {
    return mReading.loadAcquire() || mOutputChanged.loadAcquire();
}

bool subtitlePipeline::canceled(quint64 revision) const {
    return mStopping.loadAcquire() || revision != this->revision();
}

void subtitlePipeline::cancel() {
    QMutexLocker lock(&mMutex);
    mStopping.storeRelease(true);
    mReading.storeRelease(false);
    mOutputChanged.storeRelease(false);
    mCues.clear();
    mQueuedBytes = 0;
    mWake.wakeOne();
}

subtitlePresentation subtitlePipeline::presentationAt(qint64 absoluteMs, quint64 revision) const {
    QMutexLocker lock(&mMutex);
    if (canceled(revision)) return {};
    QStringList lines;
    for (const auto &item : mCues) {
        if (item.start > absoluteMs) break;
        if (item.end <= absoluteMs) continue;
        if (item.presentation.bitmap)
            return absoluteMs <= mBitmapReadThrough ? item.presentation : subtitlePresentation{};
        if (!item.presentation.text.isEmpty()) lines.append(item.presentation.text);
    }
    return {lines.size() == 1 ? lines.first() : lines.join(u'\n'), {}};
}

void subtitlePipeline::waitForPlayhead(qint64 packetMs, quint64 revision, bool pgsReference) {
    QMutexLocker lock(&mMutex);
    if (canceled(revision)) return;
    packetMs = qMax(packetMs, qint64(INT64_MIN) + readAheadMs);
    if (pgsReference) {
        // 给复用顺序和 B 帧重排留出余量，再确认较早的字幕状态。
        confirmBitmapThrough(packetMs - pgsInterleaveMarginMs);
    }
    if (packetMs - readAheadMs <= mPositionMs) return;
    mResumeAtMs = packetMs - readAheadMs;
    mReading.storeRelease(false);
    while (!canceled(revision) && mPositionMs < mResumeAtMs) mWake.wait(&mMutex);
    mResumeAtMs = INT64_MAX;
    if (!canceled(revision)) mReading.storeRelease(true);
}

void subtitlePipeline::confirmBitmapThrough(qint64 absoluteMs) {
    if (absoluteMs <= mBitmapReadThrough) return;
    if (mBitmapReadThrough < mPositionMs && mPositionMs <= absoluteMs) mOutputChanged.storeRelease(true);
    mBitmapReadThrough = absoluteMs;
}

qsizetype subtitlePipeline::discardExpired() {
    return mCues.removeIf([&](const cue &item) {
        if (item.end > mPositionMs && item.end > item.start) return false;
        mQueuedBytes -= item.bytes;
        return true;
    });
}

void subtitlePipeline::enqueueCue(cue item, bool replacesPrevious, quint64 revision) {
    const auto budget = replacesPrevious ? maxBitmapBytes : maxTextBytes;
    if (item.start >= item.end || item.bytes > budget) return;
    QMutexLocker lock(&mMutex);
    if (canceled(revision)) return;
    const auto afterStart = [&](const auto &cues) {
        return std::upper_bound(cues.cbegin(), cues.cend(), item.start,
            [](qint64 ms, const cue &entry) { return ms < entry.start; });
    };
    if (replacesPrevious) {
        // PGS 的开始、替换和清屏共用一条显示时间线。
        confirmBitmapThrough(item.start - 1);
        const auto next = afterStart(mCues);
        if (next != mCues.cend()) item.end = qMin(item.end, next->start);
        if (next != mCues.cbegin()) {
            const auto previous = next - mCues.cbegin() - 1;
            mCues[previous].end = qMin(mCues.at(previous).end, item.start);
        }
        discardExpired();
        if (item.start <= mPositionMs && mPositionMs <= mBitmapReadThrough) mOutputChanged.storeRelease(true);
    }
    if (item.end <= mPositionMs) return;
    const auto full = [&] { return mCues.size() >= maxCues || item.bytes > budget - mQueuedBytes; };
    if (full() && item.start > mPositionMs) {
        mWaitingForSpace = true;
        mResumeAtMs = item.start;
        while (!canceled(revision) && item.start > mPositionMs && full()) {
            mReading.storeRelease(false);
            mWake.wait(&mMutex);
        }
        mWaitingForSpace = false;
        mResumeAtMs = INT64_MAX;
        if (canceled(revision)) return;
        mReading.storeRelease(true);
    }
    // 极端重叠或过大的显示状态不能阻塞正在播放的字幕轨。
    if (item.end <= mPositionMs || full()) return;
    mQueuedBytes += item.bytes;
    if (item.start <= mPositionMs && (!replacesPrevious || mPositionMs <= mBitmapReadThrough))
        mOutputChanged.storeRelease(true);
    mCues.insert(afterStart(mCues), std::move(item));
}

void subtitlePipeline::readTrack(int streamIndex, quint64 revision, qint64 positionMs) {
    struct readRequest { subtitlePipeline *pipeline; quint64 revision; } request{this, revision};
    fileInput file(mBytesRead);
    mediaResources media;
    media.input = avformat_alloc_context();
    if (!media.input) throw playerError(QStringLiteral("无法创建字幕输入"));
    media.input->interrupt_callback = {[](void *opaque) -> int {
        const auto &read = *static_cast<readRequest *>(opaque);
        return read.pipeline->canceled(read.revision);
    }, &request};
    file.open(media.input, mPath);
    const auto utf8Path = mPath.toUtf8();
    if (avformat_open_input(&media.input, utf8Path.constData(), nullptr, nullptr) < 0)
        throw playerError(QStringLiteral("无法读取内封字幕"));
    if (streamIndex < 0 || unsigned(streamIndex) >= media.input->nb_streams)
        throw playerError(QStringLiteral("字幕轨已不可用"));
    auto *stream = media.input->streams[streamIndex];
    if (stream->codecpar->codec_type != AVMEDIA_TYPE_SUBTITLE || !supportsSubtitleCodec(stream->codecpar->codec_id))
        throw playerError(QStringLiteral("字幕格式不受支持"));
    const bool pgs = stream->codecpar->codec_id == AV_CODEC_ID_HDMV_PGS_SUBTITLE;
    const int videoIndex = av_find_best_stream(media.input, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    const auto *video = videoIndex >= 0 ? media.input->streams[videoIndex] : nullptr;
    const auto startMs = media.input->start_time == AV_NOPTS_VALUE
        ? 0 : av_rescale_q(media.input->start_time, usBase, msBase);
    if (positionMs > startMs + seekPrerollMs) {
        const qint64 backMs = positionMs - seekPrerollMs;
        int result = AVERROR(ENOSYS);
        if (video) {
            // 从有限的回看区间恢复跳转时仍有效的台词，包括重叠台词。
            const auto back = av_rescale_q(backMs, msBase, video->time_base);
            result = avformat_seek_file(media.input, videoIndex, INT64_MIN, back, back, 0);
        }
        if (result < 0 && !canceled(revision)) {
            const auto target = av_rescale_q(positionMs, msBase, stream->time_base);
            const auto *entry = avformat_index_get_entry_from_timestamp(stream, target, AVSEEK_FLAG_BACKWARD);
            if (entry && av_rescale_q(entry->timestamp, stream->time_base, msBase) >= backMs)
                result = av_seek_frame(media.input, streamIndex, target, AVSEEK_FLAG_BACKWARD);
        }
        if (canceled(revision)) return;
        if (result < 0) throw playerError(QStringLiteral("无法定位到当前字幕"));
    }
    // 保留视频包的时间戳作为读取边界，即使很长一段没有字幕也能暂停预读。
    for (unsigned i = 0; i < media.input->nb_streams; ++i)
        if (int(i) != streamIndex && int(i) != videoIndex) media.input->streams[i]->discard = AVDISCARD_ALL;
    const auto *decoder = avcodec_find_decoder(stream->codecpar->codec_id);
    media.codec = avcodec_alloc_context3(decoder);
    media.packet = av_packet_alloc();
    if (!decoder || !media.codec || !media.packet ||
        avcodec_parameters_to_context(media.codec, stream->codecpar) < 0)
        throw playerError(QStringLiteral("无法初始化字幕解码器"));
    media.codec->pkt_timebase = stream->time_base;
    if (pgs) {
        // 跳转到图块或调色板定义之后时，忽略不完整的显示状态。
        media.codec->err_recognition |= AV_EF_EXPLODE;
        media.codec->max_pixels = maxBitmapFrameBytes;
    }
    if (avcodec_open2(media.codec, decoder, nullptr) < 0)
        throw playerError(QStringLiteral("无法打开字幕解码器"));
    while (!canceled(revision)) {
        const int result = av_read_frame(media.input, media.packet);
        if (canceled(revision)) return;
        if (result == AVERROR_EOF) {
            QMutexLocker lock(&mMutex);
            if (pgs && !canceled(revision)) confirmBitmapThrough(INT64_MAX);
            return;
        }
        if (result == AVERROR(EAGAIN)) continue;
        if (result < 0) throw playerError(QStringLiteral("读取字幕包失败"));
        auto &packet = *media.packet;
        if (video && packet.stream_index == videoIndex) {
            const auto stamp = packet.dts == AV_NOPTS_VALUE ? packet.pts : packet.dts;
            av_packet_unref(&packet);
            if (stamp != AV_NOPTS_VALUE)
                waitForPlayhead(av_rescale_q(stamp, video->time_base, msBase), revision, pgs);
            continue;
        }
        auto releasePacket = qScopeGuard([&] { av_packet_unref(&packet); });
        if (packet.stream_index != streamIndex) continue;
        const auto pts = packet.pts == AV_NOPTS_VALUE ? packet.dts : packet.pts;
        if (!video && pts != AV_NOPTS_VALUE) waitForPlayhead(av_rescale_q(pts, stream->time_base, msBase), revision);
        if (canceled(revision)) return;
        if (packet.size > (pgs ? maxBitmapFrameBytes : 1024 * 1024)) continue;
        AVSubtitle subtitle{};
        auto releaseSubtitle = qScopeGuard([&] { avsubtitle_free(&subtitle); });
        int gotSubtitle = 0;
        const int decoded = avcodec_decode_subtitle2(media.codec, &subtitle, &gotSubtitle, &packet);
        if (decoded < 0 || !gotSubtitle) {
            if (pgs && decoded < 0 && pts != AV_NOPTS_VALUE && hasPgsComposition(packet)) {
                const auto start = av_rescale_q(pts, stream->time_base, msBase);
                if (start != AV_NOPTS_VALUE) enqueueCue({start, INT64_MAX, {}, 0}, true, revision);
            }
            continue;
        }
        if (subtitle.pts == AV_NOPTS_VALUE && pts == AV_NOPTS_VALUE) continue;
        const qint64 base = subtitle.pts == AV_NOPTS_VALUE ? av_rescale_q(pts, stream->time_base, msBase)
            : av_rescale_q(subtitle.pts, usBase, msBase);
        if (base == AV_NOPTS_VALUE) continue;
        if (pgs) {
            // 空显示集合是有效的清屏事件，持续到下一次状态变化。
            cue item{base, INT64_MAX, {}, 0};
            if (subtitle.num_rects > 0) {
                item.presentation.bitmap = copyBitmap(subtitle, QSize(media.codec->width, media.codec->height), item.bytes);
                if (!item.presentation.bitmap) item.bytes = 0;
                // MKV 可在显示集合所在数据包中给出明确的持续时间。
                if (packet.duration > 0 && pts != AV_NOPTS_VALUE && base == av_rescale_q(pts, stream->time_base, msBase)) {
                    const auto duration = av_rescale_q(packet.duration, stream->time_base, msBase);
                    if (duration > 0 && base <= INT64_MAX - duration) item.end = base + duration;
                }
            }
            // 预读队列暂停时只持有 Qt 图块，及时归还解码器输出和压缩包。
            avsubtitle_free(&subtitle);
            releaseSubtitle.dismiss();
            av_packet_unref(&packet);
            releasePacket.dismiss();
            enqueueCue(std::move(item), true, revision);
            continue;
        }
        const qint64 endOffset = subtitle.end_display_time > subtitle.start_display_time &&
            subtitle.end_display_time != UINT32_MAX ? subtitle.end_display_time :
            av_rescale_q(packet.duration, stream->time_base, msBase);
        if (endOffset <= subtitle.start_display_time || base > INT64_MAX - endOffset) continue;
        QStringList parts;
        for (unsigned i = 0; i < subtitle.num_rects; ++i) {
            const auto *rect = subtitle.rects[i];
            if (!rect) continue;
            QString text;
            if (rect->text) text = QString::fromUtf8(rect->text).trimmed();
            else if (rect->ass) text = dialogueText(QString::fromUtf8(rect->ass));
            if (!text.isEmpty()) parts.push_back(text);
        }
        const auto text = parts.join(u'\n');
        if (!text.isEmpty()) {
            enqueueCue({base + subtitle.start_display_time, base + endOffset, {text, {}},
                        text.size() * qsizetype(sizeof(QChar))}, false, revision);
        }
    }
}

void subtitlePipeline::run() {
    quint64 processed = 0;
    for (;;) {
        int streamIndex;
        qint64 positionMs;
        {
            QMutexLocker lock(&mMutex);
            while (!mStopping && processed == revision()) mWake.wait(&mMutex);
            if (mStopping) return;
            processed = revision();
            streamIndex = mStreamIndex;
            positionMs = mReadFromMs;
        }
        if (streamIndex < 0) continue;
        try { readTrack(streamIndex, processed, positionMs); }
        catch (const std::exception &error) {
            if (!canceled(processed)) emit failed(QString::fromUtf8(error.what()), processed);
        }
        QMutexLocker lock(&mMutex);
        if (processed == revision()) mReading.storeRelease(false);
    }
}

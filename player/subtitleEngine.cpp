#include "subtitleEngine.h"
#include <QCryptographicHash>
#include <QSet>
#include <ass/ass.h>
#include <map>
#include <stdexcept>
#include <cstring>
extern "C" {
#include <libavcodec/avcodec.h>
}

struct subtitleEngine::state {
    struct trackState {
        AVCodecContext *codec = nullptr;
        ASS_Track *track = nullptr;
        AVRational timeBase{1, 1000};
        QSet<QByteArray> packets;
        ~trackState() { avcodec_free_context(&codec); if (track) ass_free_track(track); }
    };
    ASS_Library *library = nullptr;
    ASS_Renderer *renderer = nullptr;
    std::map<int, std::unique_ptr<trackState>> tracks;
    qsizetype textBytes = 0;
    int events = 0;
    ~state() {
        tracks.clear();
        if (renderer) ass_renderer_done(renderer);
        if (library) ass_library_done(library);
    }
};

subtitleEngine::subtitleEngine(std::shared_ptr<const subtitleSource> source) : mState(new state) {
    auto &s = *mState;
    s.library = ass_library_init();
    if (!s.library) throw std::runtime_error("初始化字幕字体库失败");
    // Avoid libass's verbose font lookup messages on the player's console.
    ass_set_message_cb(s.library, [](int, const char *, va_list, void *) {}, nullptr);
    for (const auto &font : source->fonts) ass_add_font(s.library, font.first.constData(), font.second.constData(), int(font.second.size()));
    s.renderer = ass_renderer_init(s.library);
    if (!s.renderer) throw std::runtime_error("初始化字幕排版器失败");
    ass_set_cache_limits(s.renderer, 1500, 32);
    ass_set_fonts(s.renderer, nullptr, "Microsoft YaHei", ASS_FONTPROVIDER_DIRECTWRITE, nullptr, 1);
    for (const auto &info : source->tracks) {
        if (!info.supported) continue;
        auto track = std::make_unique<state::trackState>();
        const auto *decoder = avcodec_find_decoder(info.parameters->codec_id);
        track->codec = avcodec_alloc_context3(decoder);
        if (!track->codec) throw std::bad_alloc();
        if (avcodec_parameters_to_context(track->codec, info.parameters.get()) < 0) throw std::bad_alloc();
        track->codec->pkt_timebase = info.timeBase;
        track->codec->thread_count = 1;
        if (avcodec_open2(track->codec, decoder, nullptr) < 0) throw std::runtime_error("打开内封字幕解码器失败");
        track->track = ass_new_track(s.library);
        if (!track->track) throw std::bad_alloc();
        ass_set_check_readorder(track->track, 0); // Packet hashes handle duplicate events across seeks.
        ass_process_codec_private(track->track, reinterpret_cast<char *>(track->codec->subtitle_header), track->codec->subtitle_header_size);
        track->timeBase = info.timeBase;
        s.tracks.emplace(info.index, std::move(track));
    }
}

subtitleEngine::~subtitleEngine() = default;

void subtitleEngine::submit(const AVPacket &packet) {
    auto &s = *mState;
    auto found = s.tracks.find(packet.stream_index);
    if (found == s.tracks.end() || packet.size < 0) return;
    auto &track = *found->second;
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(QByteArrayView(reinterpret_cast<const char *>(&packet.pts), sizeof(packet.pts)));
    hash.addData(QByteArrayView(reinterpret_cast<const char *>(&packet.duration), sizeof(packet.duration)));
    hash.addData(QByteArrayView(reinterpret_cast<const char *>(packet.data), packet.size));
    const auto key = hash.result();
    if (track.packets.contains(key)) return;
    if (s.textBytes + packet.size > 16 * 1024 * 1024 || s.events >= 50000)
        throw std::runtime_error("字幕文本超过缓存上限，已关闭字幕；视频继续播放。");
    AVSubtitle decoded{};
    struct cleanup { AVSubtitle &value; ~cleanup() { avsubtitle_free(&value); } } release{decoded};
    int got = 0;
    if (avcodec_decode_subtitle2(track.codec, &decoded, &got, const_cast<AVPacket *>(&packet)) < 0)
        throw std::runtime_error("内封字幕数据损坏，已关闭字幕；视频继续播放。");
    track.packets.insert(key); s.textBytes += packet.size; ++s.events;
    if (!got) return;
    constexpr AVRational ms{1, 1000}, us{1, AV_TIME_BASE};
    const auto pts = packet.pts != AV_NOPTS_VALUE ? packet.pts : packet.dts;
    qint64 start = decoded.pts != AV_NOPTS_VALUE ? av_rescale_q(decoded.pts, us, ms)
        : pts != AV_NOPTS_VALUE ? av_rescale_q(pts, track.timeBase, ms) : 0;
    qint64 duration = decoded.end_display_time > decoded.start_display_time && decoded.end_display_time != UINT32_MAX
        ? qint64(decoded.end_display_time) - decoded.start_display_time
        : packet.duration > 0 ? av_rescale_q(packet.duration, track.timeBase, ms) : 0;
    start += decoded.start_display_time;
    if (duration <= 0) return; // Never invent a long-lived subtitle for an undefined end time.
    for (unsigned i = 0; i < decoded.num_rects; ++i) {
        const auto *rect = decoded.rects[i];
        if (rect && rect->ass) {
            const auto size = std::strlen(rect->ass);
            if (size > 1024 * 1024) throw std::runtime_error("单条字幕过大，已关闭字幕。");
            ass_process_chunk(track.track, rect->ass, int(size), start, duration);
        }
    }
}

bool subtitleEngine::render(int index, qint64 ms, QSize canvas, QSize video, bool force, std::vector<subtitleBitmap> &bitmaps) {
    auto &s = *mState;
    const auto found = s.tracks.find(index);
    if (found == s.tracks.end()) { if (!force && bitmaps.empty()) return false; bitmaps.clear(); return true; }
    if (canvas.isEmpty() || canvas.width() > 16384 || canvas.height() > 16384) return false;
    ass_set_frame_size(s.renderer, canvas.width(), canvas.height());
    ass_set_storage_size(s.renderer, video.width(), video.height());
    int changed = 0;
    auto *image = ass_render_frame(s.renderer, found->second->track, ms, &changed);
    if (!changed && !force) return false;
    bitmaps.clear();
    qsizetype bytes = 0;
    for (; image; image = image->next) {
        if (image->w <= 0 || image->h <= 0) continue;
        const qint64 size = qint64(image->w) * image->h;
        if (size > 32 * 1024 * 1024 || bytes + size > 64 * 1024 * 1024 || bitmaps.size() >= 4096)
            throw std::runtime_error("字幕画面超过资源上限，已关闭字幕。");
        subtitleBitmap bitmap;
        bitmap.rect = QRect(image->dst_x, image->dst_y, image->w, image->h);
        bitmap.color = image->color;
        bitmap.mask.resize(qsizetype(size));
        for (int y = 0; y < image->h; ++y)
            std::memcpy(bitmap.mask.data() + y * image->w, image->bitmap + y * image->stride, image->w);
        bytes += size; bitmaps.push_back(std::move(bitmap));
    }
    return true;
}

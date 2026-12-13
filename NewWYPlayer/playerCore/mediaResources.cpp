#include "mediaResources.h"

mediaResources::~mediaResources() {
    av_frame_free(&frame);
    av_packet_free(&packet);
    avcodec_free_context(&codec);
    avformat_close_input(&input);
}

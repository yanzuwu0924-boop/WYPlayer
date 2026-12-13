#include "../player/softwareD3d11Renderer.h"
#include "../player/videoScreen.h"
#include <QtWidgets>
#include <QtTest/QTest>
#include <cstdio>
extern "C" {
#include <libswscale/swscale.h>
}

int main(int argc, char **argv) {
    QApplication::setAttribute(Qt::AA_DontCreateNativeWidgetSiblings);
    QApplication app(argc, argv); setvbuf(stdout, nullptr, _IONBF, 0);
    bool ok = true;
    auto check = [&](bool value, const char *name) { printf("%s %s\n", value ? "PASS" : "FAIL", name); ok &= value; };
    videoScreen screen; screen.resize(774, 438); screen.show();
    SetWindowPos(reinterpret_cast<HWND>(screen.winId()), HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    auto *surface = screen.open(false); const auto handle = reinterpret_cast<HWND>(surface->winId()); QTest::qWait(100);
    try {
        softwareD3d11Renderer renderer(handle);
        for (auto format : {AV_PIX_FMT_YUV420P, AV_PIX_FMT_YUVJ420P, AV_PIX_FMT_YUV420P10LE, AV_PIX_FMT_NV12, AV_PIX_FMT_P010LE})
        for (int full = 0; full < 2; ++full)
        for (auto matrix : {AVCOL_SPC_SMPTE170M, AVCOL_SPC_BT709, AVCOL_SPC_BT2020_NCL})
        for (int negative = 0; negative < 2; ++negative) {
            const bool semi = format == AV_PIX_FMT_NV12 || format == AV_PIX_FMT_P010LE;
            const bool wide = format == AV_PIX_FMT_YUV420P10LE || format == AV_PIX_FMT_P010LE;
            AVFrame *frame = av_frame_alloc(); if (!frame) return 2;
            frame->format = format; frame->width = negative ? 131 : 129; frame->height = negative ? 75 : 73;
            frame->colorspace = matrix; frame->color_range = full ? AVCOL_RANGE_JPEG : AVCOL_RANGE_MPEG;
            if (av_frame_get_buffer(frame, 64) < 0) return 2;
            for (int plane = 0; plane < (semi ? 2 : 3); ++plane) {
                const int width = plane ? (frame->width + 1) / 2 : frame->width;
                const int height = plane ? (frame->height + 1) / 2 : frame->height;
                const int components = semi && plane ? 2 : 1;
                for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x)
                for (int component = 0; component < components; ++component) {
                    const int zone = (x >= width / 2 ? 1 : 0) + (y >= height / 2 ? 2 : 0);
                    const int channel = !plane ? 0 : semi ? component + 1 : plane;
                    unsigned value = channel == 0 ? 40 + zone * 40 : channel == 1 ? 80 + zone * 20 : 180 - zone * 20;
                    if (wide) value *= 4;
                    if (format == AV_PIX_FMT_P010LE) value <<= 6;
                    if (wide) reinterpret_cast<uint16_t *>(frame->data[plane] + y * frame->linesize[plane])[x * components + component] = uint16_t(value);
                    else frame->data[plane][y * frame->linesize[plane] + x * components + component] = uint8_t(value);
                }
                if (negative) { frame->data[plane] += ptrdiff_t(height - 1) * frame->linesize[plane]; frame->linesize[plane] = -frame->linesize[plane]; }
            }
            QImage reference(frame->width, frame->height, QImage::Format_RGB888);
            auto *sws = sws_getContext(frame->width, frame->height, format, frame->width, frame->height, AV_PIX_FMT_RGB24, SWS_POINT, nullptr, nullptr, nullptr);
            if (!sws) return 2;
            const int cs = matrix == AVCOL_SPC_BT709 ? SWS_CS_ITU709 : matrix == AVCOL_SPC_BT2020_NCL ? SWS_CS_BT2020 : SWS_CS_ITU601;
            const auto *coeff = sws_getCoefficients(cs); sws_setColorspaceDetails(sws, coeff, full, coeff, 1, 0, 1 << 16, 1 << 16);
            uint8_t *data[] = {reference.bits()}; int strides[] = {int(reference.bytesPerLine())};
            sws_scale(sws, frame->data, frame->linesize, 0, frame->height, data, strides); sws_freeContext(sws);
            renderer.present(*frame); QTest::qWait(15); renderer.present(*frame); QTest::qWait(15);
            RECT rect{}; GetWindowRect(handle, &rect); HDC desktop = GetDC(nullptr); int error = 0;
            for (double y : {.25, .75}) for (double x : {.25, .75}) {
                const auto actual = GetPixel(desktop, rect.left + int(x * (rect.right - rect.left)), rect.top + int(y * (rect.bottom - rect.top)));
                const auto expected = reference.pixelColor(int(x * frame->width), int(y * frame->height));
                error = qMax(error, qAbs(int(GetRValue(actual)) - expected.red()));
                error = qMax(error, qAbs(int(GetGValue(actual)) - expected.green()));
                error = qMax(error, qAbs(int(GetBValue(actual)) - expected.blue()));
            }
            ReleaseDC(nullptr, desktop);
            printf("COLOR format=%d full=%d matrix=%d negative=%d maxError=%d\n", format, full, matrix, negative, error);
            check(error <= 2, "GPU color conversion matches CPU reference with odd sizes and padded/negative strides");
            av_frame_free(&frame);
        }
        AVFrame unsupported{}; unsupported.format = AV_PIX_FMT_RGB24; unsupported.width = 64; unsupported.height = 64;
        bool rejected = false; try { renderer.present(unsupported); } catch (const std::exception &) { rejected = true; }
        check(rejected, "unsupported software format is rejected");
        unsupported.color_trc = AVCOL_TRC_SMPTE2084;
        rejected = false; try { renderer.present(unsupported); } catch (const std::exception &) { rejected = true; }
        check(rejected, "HDR input is rejected by SDR renderer");
    } catch (const std::exception &error) { printf("FAIL %s\n", error.what()); return 1; }
    return ok ? 0 : 1;
}

#include "softwareVideoConverter.h"
#include "playerError.h"
#include <QCoreApplication>
#include <QDebug>
#include <QScopeGuard>
extern "C" {
#include <libavutil/frame.h>
}

// 生成中性灰测试帧，分别验证有限范围和全范围的映射。
namespace {
QImage convertGray(softwareVideoConverter &converter, int depth, int level, AVColorRange range, QSize size = {}) {
    auto *frame = av_frame_alloc();
    if (!frame) throw playerError(QStringLiteral("无法分配测试帧"));
    const auto cleanup = qScopeGuard([&] { av_frame_free(&frame); });
    frame->format = depth == 10 ? AV_PIX_FMT_YUV420P10LE : AV_PIX_FMT_YUV420P;
    frame->width = depth == 10 ? 320 : 640;
    frame->height = 240;
    frame->colorspace = AVCOL_SPC_BT709;
    frame->color_range = range;
    if (av_frame_get_buffer(frame, 32) < 0) throw playerError(QStringLiteral("无法分配测试数据"));
    for (int plane = 0; plane < 3; ++plane) {
        const int value = plane ? 128 : level;
        for (int y = 0; y < frame->height / (plane ? 2 : 1); ++y) {
            auto *line = frame->data[plane] + y * frame->linesize[plane];
            for (int x = 0; x < frame->width / (plane ? 2 : 1); ++x) {
                if (depth == 10) reinterpret_cast<quint16 *>(line)[x] = quint16(value << 2);
                else line[x] = quint8(value);
            }
        }
    }
    return converter.convert(*frame, size);
}

bool matches(const QImage &image, int gray) {
    const auto pixel = image.pixelColor(100, 100);
    return qAbs(pixel.red() - gray) <= 3 && qAbs(pixel.green() - gray) <= 3 &&
           qAbs(pixel.blue() - gray) <= 3;
}
}

// 转换器轮换缓冲区和退出后，界面保留的旧画面均应保持原有内容。
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QImage retained;
    try {
        softwareVideoConverter converter;
        retained = convertGray(converter, 8, 16, AVCOL_RANGE_MPEG);
        if (retained.format() != QImage::Format_RGB32 || !matches(retained, 0)) return 1;
        if (!matches(convertGray(converter, 8, 16, AVCOL_RANGE_JPEG), 16)) return 2;
        if (!matches(convertGray(converter, 8, 235, AVCOL_RANGE_MPEG), 255)) return 3;
        if (!matches(retained, 0)) return 4;
        const auto deep = convertGray(converter, 10, 235, AVCOL_RANGE_MPEG);
        if (deep.format() != QImage::Format_RGB30 || deep.width() != 320 || !matches(deep, 255)) return 5;
        const auto small = convertGray(converter, 8, 235, AVCOL_RANGE_MPEG, QSize(321, 181));
        if (small.size() != QSize(321, 181) || small.format() != QImage::Format_RGB32 ||
            !matches(small, 255) || small.pixelColor(320, 180).red() < 252) return 8;
        const auto large = convertGray(converter, 10, 16, AVCOL_RANGE_MPEG, QSize(1860, 1046));
        if (large.size() != QSize(1860, 1046) || large.format() != QImage::Format_RGB30 ||
            !matches(large, 0) || !matches(deep, 255)) return 9;
    } catch (const playerError &error) {
        qCritical() << error.what();
        return 6;
    }
    if (!matches(retained, 0)) return 7;
    qInfo() << "PASS: RGB32, RGB30, range changes, image retention, scaling";
    return 0;
}

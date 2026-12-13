#include "softwareVideoConverter.h"
#include "playerError.h"

extern "C" {
#include <libavutil/frame.h>
#include <libavutil/pixdesc.h>
#include <libswscale/swscale.h>
}

softwareVideoConverter::softwareVideoConverter() = default;

softwareVideoConverter::~softwareVideoConverter() {
    sws_freeContext(mScaler);
}

QImage softwareVideoConverter::convert(const AVFrame &frame, QSize size) {
    const auto input = AVPixelFormat(frame.format);
    const auto *desc = av_pix_fmt_desc_get(input);
    if (!desc || !sws_isSupportedInput(input) || frame.width <= 0 || frame.height <= 0)
        throw playerError(QStringLiteral("无法转换当前软件视频帧"));
    if (size.isEmpty()) size = QSize(frame.width, frame.height);
    const bool deep = desc->comp[0].depth > 8;
    const auto output = deep ? AV_PIX_FMT_X2RGB10LE : AV_PIX_FMT_BGRA;
    const auto format = deep ? QImage::Format_RGB30 : QImage::Format_RGB32;
    mScaler = sws_getCachedContext(mScaler, frame.width, frame.height, input,
                                   size.width(), size.height(), output, SWS_BILINEAR,
                                   nullptr, nullptr, nullptr);
    if (!mScaler) throw playerError(QStringLiteral("无法初始化软件视频颜色转换"));
    const int matrix = frame.colorspace == AVCOL_SPC_BT709 ? SWS_CS_ITU709 :
                       frame.colorspace == AVCOL_SPC_BT2020_NCL ? SWS_CS_BT2020 : SWS_CS_DEFAULT;
    const auto *coefficients = sws_getCoefficients(matrix);
    if (sws_setColorspaceDetails(mScaler, coefficients, frame.color_range == AVCOL_RANGE_JPEG,
                                 coefficients, 1, 0, 1 << 16, 1 << 16) < 0)
        throw playerError(QStringLiteral("无法设置软件视频色彩矩阵"));

    // 轮换使用两张图像，界面仍持有旧图时绝不覆盖它，也不复制旧像素。
    mBuffer.swap(mPrevious);
    if (!mBuffer.isDetached() || mBuffer.size() != size || mBuffer.format() != format)
        mBuffer = QImage(size, format);
    if (mBuffer.isNull()) throw playerError(QStringLiteral("无法分配软件视频画面"));
    uint8_t *planes[4] = {mBuffer.bits()};
    int strides[4] = {int(mBuffer.bytesPerLine())};
    if (sws_scale(mScaler, frame.data, frame.linesize, 0, frame.height, planes, strides) != size.height())
        throw playerError(QStringLiteral("软件视频画面转换失败"));
    return mBuffer;
}

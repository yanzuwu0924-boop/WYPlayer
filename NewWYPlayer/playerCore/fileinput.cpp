#include "fileinput.h"
#include "playerError.h"

fileInput::fileInput(QAtomicInteger<quint64> &bytesRead) : mBytesRead(bytesRead) {}

fileInput::~fileInput() {
    if (mIo) {
        av_freep(&mIo->buffer);
        avio_context_free(&mIo);
    }
}

void fileInput::open(AVFormatContext *format, const QString &path) {
    mInterrupt = format->interrupt_callback;
    mFile.setFileName(path);
    if (!mFile.open(QIODevice::ReadOnly | QIODevice::Unbuffered))
        throw playerError(mFile.errorString());
    constexpr int bufferSize = 64 * 1024;
    auto *buffer = static_cast<uint8_t *>(av_malloc(bufferSize));
    if (!buffer) throw playerError(QStringLiteral("无法分配音视频缓冲区"));
    mIo = avio_alloc_context(buffer, bufferSize, 0, this, read, nullptr, seek);
    if (!mIo) {
        av_free(buffer);
        throw playerError(QStringLiteral("无法分配音视频缓冲区"));
    }
    format->pb = mIo;
    format->flags |= AVFMT_FLAG_CUSTOM_IO;
}

int fileInput::read(void *opaque, uint8_t *buffer, int size) {
    auto &input = *static_cast<fileInput *>(opaque);
    if (input.mInterrupt.callback && input.mInterrupt.callback(input.mInterrupt.opaque))
        return AVERROR_EXIT;
    const auto count = input.mFile.read(reinterpret_cast<char *>(buffer), size);
    if (count < 0) return AVERROR(EIO);
    if (!count) return AVERROR_EOF;
    input.mBytesRead.fetchAndAddRelaxed(static_cast<quint64>(count));
    return static_cast<int>(count);
}

int64_t fileInput::seek(void *opaque, int64_t offset, int whence) {
    auto &input = *static_cast<fileInput *>(opaque);
    if (input.mInterrupt.callback && input.mInterrupt.callback(input.mInterrupt.opaque))
        return AVERROR_EXIT;
    auto &file = input.mFile;
    int64_t base = 0;
    switch (whence & ~AVSEEK_FORCE) {
    case AVSEEK_SIZE: return file.size();
    case SEEK_SET: break;
    case SEEK_CUR: base = file.pos(); break;
    case SEEK_END: base = file.size(); break;
    default: return AVERROR(EINVAL);
    }
    if (base < 0 || offset < -base || offset > INT64_MAX - base)
        return AVERROR(EINVAL);
    return file.seek(base + offset) ? base + offset : AVERROR(EIO);
}

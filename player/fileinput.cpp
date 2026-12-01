#include "fileinput.h"
#include <limits>
#include <stdexcept>

fileInput::fileInput(std::atomic<quint64> &bytesRead) : mBytesRead(bytesRead) {}

fileInput::~fileInput() {
    if (mIo) {
        av_freep(&mIo->buffer);
        avio_context_free(&mIo);
    }
}

void fileInput::open(AVFormatContext *format, const QString &path) {
    mFile.setFileName(path);
    if (!mFile.open(QIODevice::ReadOnly | QIODevice::Unbuffered))
        throw std::runtime_error(mFile.errorString().toUtf8().constData());
    constexpr int bufferSize = 64 * 1024;
    auto *buffer = static_cast<uint8_t *>(av_malloc(bufferSize));
    if (!buffer) throw std::bad_alloc();
    mIo = avio_alloc_context(buffer, bufferSize, 0, this, read, nullptr, seek);
    if (!mIo) {
        av_free(buffer);
        throw std::bad_alloc();
    }
    format->pb = mIo;
    format->flags |= AVFMT_FLAG_CUSTOM_IO;
}

int fileInput::read(void *opaque, uint8_t *buffer, int size) {
    auto &input = *static_cast<fileInput *>(opaque);
    const auto count = input.mFile.read(reinterpret_cast<char *>(buffer), size);
    if (count < 0) return AVERROR(EIO);
    if (!count) return AVERROR_EOF;
    input.mBytesRead.fetch_add(static_cast<quint64>(count), std::memory_order_relaxed);
    return static_cast<int>(count);
}

int64_t fileInput::seek(void *opaque, int64_t offset, int whence) {
    auto &file = static_cast<fileInput *>(opaque)->mFile;
    int64_t base = 0;
    switch (whence & ~AVSEEK_FORCE) {
    case AVSEEK_SIZE: return file.size();
    case SEEK_SET: break;
    case SEEK_CUR: base = file.pos(); break;
    case SEEK_END: base = file.size(); break;
    default: return AVERROR(EINVAL);
    }
    if (base < 0 || offset < -base || offset > std::numeric_limits<int64_t>::max() - base)
        return AVERROR(EINVAL);
    return file.seek(base + offset) ? base + offset : AVERROR(EIO);
}

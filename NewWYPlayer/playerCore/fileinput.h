#pragma once

#include <QFile>
#include <QAtomicInteger>
extern "C" {
#include <libavformat/avformat.h>
}

/// 为 FFmpeg 提供可定位、可取消的文件输入，并累计会话读取量。
class fileInput final {
public:
    /// 绑定会话共享的实际读取字节计数器。
    explicit fileInput(QAtomicInteger<quint64> &bytesRead);
    /// 释放自定义 AVIO 缓冲和上下文。
    ~fileInput();
    /// 打开文件并将读、定位回调安装到解封装上下文。
    void open(AVFormatContext *format, const QString &path);

private:
    /// 为 FFmpeg 读取数据并累计成功读取的字节。
    static int read(void *opaque, uint8_t *buffer, int size);
    /// 根据 FFmpeg 的定位请求移动文件指针或返回文件大小。
    static int64_t seek(void *opaque, int64_t offset, int whence);
    QFile mFile;
    AVIOContext *mIo = nullptr;
    AVIOInterruptCB mInterrupt{};
    QAtomicInteger<quint64> &mBytesRead;
};

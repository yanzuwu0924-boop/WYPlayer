#pragma once
#include <QImage>
#include <QScopedPointer>
#include <QSharedPointer>
#include <QString>

struct AVFrame;
struct AVCodec;
struct AVCodecContext;
struct IUnknown;
struct sharedSurface;
class dxvaBridge;
class softwareVideoConverter;

/// 与播放设置的持久化编号一致。
enum class decoderBackend { d3d11va = 0, dxva2 = 1, cuda = 2, d3d12va = 3, software = 4, painter = 5 };

/// 读取持久化编号，遇到无效设置时沿用原来的 DXVA2 默认值。
decoderBackend savedBackend(int index);
/// 两种软件显示方案共用 FFmpeg 软解和自动线程设置。
bool usesSoftwareDecoder(decoderBackend backend);
/// 确定解码、Qt 合成与渲染器应使用的图形设备类型。
bool usesD3d12(decoderBackend backend);
/// 用于播放信息面板的解码和图形后端名称。
QString backendLabel(decoderBackend backend);

/// 传递 RHI 路径的帧引用或 QPainter 路径的共享图像。
struct videoFrame {
    QSharedPointer<AVFrame> surface;
    QImage image;
    double fps = 0;
    bool tenBit = false;
    QSharedPointer<sharedSurface> shared;
    quint64 generation = 0;
    quint64 ticket = 0;
};

/// 在调度线程按后端配置解码器，准备对应渲染器所需的帧。
class videoFrameAdapter final {
public:
    /// 软解沿用 FFmpeg 的默认解码器，硬解在同一编码下匹配设备类型、帧格式和硬件上下文。
    static const AVCodec *selectDecoder(decoderBackend backend, const AVCodec &preferred);
    /// 保持 Qt 设备存活，直到后台解码资源已释放。
    static QSharedPointer<IUnknown> retainDevice(void *device, decoderBackend backend);
    /// 仅在播放异常结束时查询图形设备是否已被驱动移除。
    static QString deviceFailure(IUnknown *device, decoderBackend backend);
    /// 初始化解码器硬件上下文，DXVA2 使用匹配显卡上的共享桥。
    videoFrameAdapter(decoderBackend backend, IUnknown *device, AVCodecContext &codec);
    /// 释放适配器和共享纹理池。
    ~videoFrameAdapter();
    /// 检查解码器是否实际交付了指定后端的帧。
    bool accepts(const AVFrame &frame) const;
    /// 在调度线程转移帧引用、准备 DXVA2 共享纹理或转换软件图像。
    videoFrame prepare(AVFrame &source, double fps, quint64 generation, QSize painterSize = {});
    /// 暂停时从同一代的原始软件帧重新生成画面，尺寸未变时返回空帧。
    videoFrame resizePainterFrame(QSize size, quint64 generation);
private:
    decoderBackend mBackend;
    QScopedPointer<dxvaBridge> mBridge;
    QScopedPointer<softwareVideoConverter> mConverter;
    AVFrame *mPainterSource = nullptr;
    QSize mConvertedSize;
    quint64 mPainterGeneration = 0;
};

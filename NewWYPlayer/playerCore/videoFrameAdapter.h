#pragma once
#include <QScopedPointer>
#include <QSharedPointer>

struct AVFrame;
struct AVCodecContext;
struct ID3D11Device;
struct sharedSurface;
class dxvaBridge;

/// 与播放设置的持久化编号一致。
enum class decoderBackend { d3d11va = 0, dxva2 = 1 };

/// 持有硬件帧及可选的跨设备共享纹理，最后一个引用释放后才可复用。
struct videoFrame {
    QSharedPointer<AVFrame> surface;
    double fps = 0;
    bool tenBit = false;
    QSharedPointer<sharedSurface> shared;
    quint64 generation = 0;
    quint64 ticket = 0;
};

/// 在调度线程配置同一显卡上的硬解设备并准备 D3D11 可读输入。
class videoFrameAdapter final {
public:
    /// 保持 Qt 设备存活，直到后台解码资源已释放。
    static QSharedPointer<ID3D11Device> retainDevice(void *device);
    /// 初始化解码器硬件上下文，DXVA2 使用匹配显卡上的共享桥。
    videoFrameAdapter(decoderBackend backend, ID3D11Device *device, AVCodecContext &codec);
    /// 释放适配器和共享纹理池。
    ~videoFrameAdapter();
    /// 检查解码器是否实际交付了指定类型的硬件帧。
    bool accepts(const AVFrame &frame) const;
    /// 转移 AVFrame 引用，按需在 GPU 转换并等待共享纹理可读。
    videoFrame prepare(AVFrame &source, double fps, quint64 generation);
private:
    QScopedPointer<dxvaBridge> mBridge;
};

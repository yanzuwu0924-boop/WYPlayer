#pragma once
#include <QScopedPointer>
#include <QString>

struct videoFrame;

/// 在 Qt 的 D3D11 设备上将硬解 YUV 表面或 D3D9 共享 RGB 纹理缩放至 Qt 目标。
class d3d11VideoProcessor final {
public:
    /// 检查设备并启用解码与显示共用上下文所需的线程保护。
    explicit d3d11VideoProcessor(void *device);
    /// 释放所有输入输出视图和设备引用。
    ~d3d11VideoProcessor();
    /// 绘制到 Qt 提供的目标纹理，按布局指定的画面大小缩放。
    void draw(const videoFrame &frame, quint64 target);
private:
    struct resources;
    QScopedPointer<resources> mData;
};

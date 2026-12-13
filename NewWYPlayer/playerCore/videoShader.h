#pragma once
#include <QByteArray>
#include <QtGlobal>

struct AVFrame;
struct IUnknown;

/// SDR 转色常量，与两种图形后端的 HLSL 常量布局一致。
struct videoLevels {
    float black, yScale, neutral, cScale;
    float kr, kb, widthScale, heightScale;
};

/// 根据位深、有效区域、量化范围和色彩矩阵计算采样参数。
videoLevels yuvLevels(const AVFrame &source, bool tenBit, int width, int height);
/// 编译共享的顶点或像素着色器，按需选择三平面输入。
QByteArray videoShader(bool vertex, bool planar = false);
/// 将图形接口失败码转换成可向播放会话报告的错误。
void checkGraphics(qint32 result, const char *operation);
/// 用于 Qt 共享指针的图形资源释放回调。
void releaseGraphics(IUnknown *object);

#pragma once
#include <QString>

/// 在无窗口的独立进程中验证指定方案的解码、格式适配及离屏渲染。
class playbackProbe final {
public:
    /// 按设置页列顺序输出 H.264、HEVC、AV1 8 位和 AV1 10 位的检测结果，空字符串表示通过。
    static int run(const QString &index);
};

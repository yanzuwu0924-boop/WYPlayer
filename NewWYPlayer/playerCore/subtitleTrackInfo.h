#pragma once

#include <QString>

/// 描述菜单中的一条内封字幕轨，包括格式和当前版本的支持状态。
struct subtitleTrackInfo {
    int streamIndex;
    QString label;
    bool supported;
    bool bitmap;
};

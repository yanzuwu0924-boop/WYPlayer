#pragma once

#include <QString>

/// 描述文件中的一条音轨，供播放会话和选轨菜单共用。
struct audioTrackInfo {
    int streamIndex;
    QString label;
    bool supported;
};

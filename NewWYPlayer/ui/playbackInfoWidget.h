#pragma once

#include <QWidget>

/// 在视频左上方展示固定的播放信息样例。
class playbackInfoWidget final : public QWidget {
    Q_OBJECT
public:
    /// 加载播放信息面板，使点击可穿过面板到达视频区域。
    explicit playbackInfoWidget(QWidget *parent = nullptr);
};

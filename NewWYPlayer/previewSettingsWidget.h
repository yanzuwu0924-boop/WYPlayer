#pragma once

#include <QWidget>

/// 提供播放信息、字幕图层和字幕底板的手动预览设置。
class previewSettingsWidget final : public QWidget {
    Q_OBJECT
public:
    /// 加载布局选项并连接所有预览开关。
    explicit previewSettingsWidget(QWidget *parent = nullptr);

signals:
    /// 播放信息面板的可见性改变。
    void playbackInfoToggled(bool visible);
    /// 字幕占位控件的可见性改变。
    void subtitleToggled(bool visible);
    /// 字幕底板的 Alpha 改变。
    void subtitleBackdropChanged(int opacity);
};

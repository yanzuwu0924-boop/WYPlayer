#pragma once

#include <QWidget>
#include <QScopedPointer>
namespace Ui { class playbackInfoWidget; }

/// 在视频左上方展示当前会话的实时信息。
class playbackInfoWidget final : public QWidget {
    Q_OBJECT
public:
    /// 加载播放信息面板，使点击可穿过面板到达视频区域。
    explicit playbackInfoWidget(QWidget *parent = nullptr);
    /// 释放界面描述。
    ~playbackInfoWidget() override;
    /// 显示本次硬件解码和渲染路径。
    void setDecoder(const QString &name);
    /// 显示来自已解码帧的尺寸和色彩信息。
    void setPicture(int width, int height, const QString &color);
    /// 显示采样间隔内的平均帧率和读取速度。
    void setRates(double fps, double mibPerSecond);
private:
    QScopedPointer<Ui::playbackInfoWidget> mUi;
};

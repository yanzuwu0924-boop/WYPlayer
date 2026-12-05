#pragma once

#include <QWidget>

/// 显示视频区域的占位图层，并对外报告双击手势。
class videoSurfaceWidget final : public QWidget {
    Q_OBJECT
public:
    /// 加载视频预览区域。
    explicit videoSurfaceWidget(QWidget *parent = nullptr);

signals:
    /// 用户双击视频区域，请求切换全屏。
    void fullscreenRequested();

protected:
    /// 将左键双击转换成全屏请求。
    void mouseDoubleClickEvent(QMouseEvent *event) override;
};

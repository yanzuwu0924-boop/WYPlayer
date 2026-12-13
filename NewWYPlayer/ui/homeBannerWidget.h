#pragma once

#include <QPixmap>
#include <QWidget>

/// 绘制首页横幅，将完整图片拉伸到整个绘制区域。
class homeBannerWidget final : public QWidget {
    Q_OBJECT
public:
    /// 加载首页横幅资源。
    explicit homeBannerWidget(QWidget *parent = nullptr);

protected:
    /// 绘制圆角图片和文字下方的渐变遮罩。
    void paintEvent(QPaintEvent *event) override;

private:
    QPixmap mCover;
};

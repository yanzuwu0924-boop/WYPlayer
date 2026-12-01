#pragma once

#include <QPixmap>
#include <QWidget>

/// 绘制首页横幅的背景图和文字区域的渐变遮罩。
class homeBanner final : public QWidget {
    QPixmap mImage{":/art/lake"};

    /// 裁切横幅图片并绘制圆角和渐变遮罩。
    void paintEvent(QPaintEvent *) override;
};

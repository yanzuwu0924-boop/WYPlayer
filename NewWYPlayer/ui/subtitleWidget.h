#pragma once

#include "subtitlePresentation.h"
#include <QWidget>
#include <QTextLayout>
#include <QPainterPath>

/// 由播放页布局管理，承载覆盖视频的透明字幕绘制层。
class subtitleWidget final : public QWidget {
    Q_OBJECT
public:
    /// 加载 Designer 布局并将鼠标操作透传给视频。
    explicit subtitleWidget(QWidget *parent = nullptr);
    /// 保存当前台词并请求重绘，空文本清除字幕。
    void setText(const QString &text);
    /// 保存当前 PGS 显示状态，只刷新变动的图块区域。
    void setBitmap(const subtitleBitmapPtr &bitmap);

protected:
    /// 使用缓存的字形路径或 PGS 图块绘制当前字幕。
    void paintEvent(QPaintEvent *event) override;
private:
    /// 按可用宽度重新排版并缓存文字轮廓。
    void updateTextLayout(int horizontalMargin);
    /// 计算位图在当前画面上的脏区域。
    QRect bitmapRect(const subtitleBitmapPtr &bitmap) const;
    subtitleBitmapPtr mBitmap;
    QTextLayout mLayout;
    QPainterPath mGlyphs;
    int mLayoutWidth = 0;
};

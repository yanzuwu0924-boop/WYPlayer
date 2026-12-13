#pragma once

#include <QImage>
#include <QList>
#include <QPoint>
#include <QSharedPointer>
#include <QSize>
#include <QString>

/// 字幕画布内一块带透明度的图像及其左上角坐标。
struct subtitleBitmapTile {
    QPoint position;
    QImage image;
};

/// 本次 PGS 显示状态，多个图块按字幕轨指定顺序叠放。
struct subtitleBitmap {
    QSize canvas;
    QList<subtitleBitmapTile> tiles;
};

using subtitleBitmapPtr = QSharedPointer<const subtitleBitmap>;

/// 播放时刻应显示的台词或位图，空内容表示清除字幕。
struct subtitlePresentation {
    QString text;
    subtitleBitmapPtr bitmap;
};

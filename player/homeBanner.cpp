#include "homeBanner.h"
#include <QPainter>
#include <QPainterPath>

void homeBanner::paintEvent(QPaintEvent *) {
    QPainter painter(this);
    painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    QPainterPath shape;
    shape.addRoundedRect(rect(), 14, 14);
    painter.setClipPath(shape);
    painter.fillRect(rect(), QColor("#182b38"));
    if (!mImage.isNull()) {
        QSize crop = size().scaled(mImage.size(), Qt::KeepAspectRatio);
        QRect source(QPoint(), crop);
        source.moveCenter(mImage.rect().center());
        painter.drawPixmap(rect(), mImage, source);
    }
    QLinearGradient shade(0, 0, width(), 0);
    shade.setColorAt(0, QColor(9, 23, 35, 244));
    shade.setColorAt(0.48, QColor(9, 23, 35, 198));
    shade.setColorAt(1, QColor(9, 23, 35, 18));
    painter.fillRect(rect(), shade);
}

#include "homeBannerWidget.h"
#include "playerTheme.h"

#include <QPainter>
#include <QPainterPath>

homeBannerWidget::homeBannerWidget(QWidget *parent)
    : QWidget(parent), mCover(QStringLiteral(":/home/banner.png")) {}

void homeBannerWidget::paintEvent(QPaintEvent *) {
    QPainter painter(this);
    painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    QPainterPath clip;
    clip.addRoundedRect(rect(), 12, 12);
    painter.setClipPath(clip);
    const auto &colors = playerThemePalette();
    painter.fillRect(rect(), colors.surface);
    if (!mCover.isNull()) painter.drawPixmap(rect(), mCover);
    QLinearGradient shade(0, 0, 0, height());
    auto tint = colors.shade;
    tint.setAlpha(0);
    shade.setColorAt(0.32, tint);
    tint.setAlpha(134);
    shade.setColorAt(0.72, tint);
    tint.setAlpha(194);
    shade.setColorAt(1, tint);
    painter.fillRect(rect(), shade);
}

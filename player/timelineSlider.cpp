#include "timelineSlider.h"
#include <QMouseEvent>
#include <QStyleOptionSlider>

void timelineSlider::moveTo(int mouseX) {
    QStyleOptionSlider opt;
    initStyleOption(&opt);
    const QRect groove = style()->subControlRect(QStyle::CC_Slider, &opt, QStyle::SC_SliderGroove, this);
    const QRect handle = style()->subControlRect(QStyle::CC_Slider, &opt, QStyle::SC_SliderHandle, this);
    const int x = mouseX - mGrabOffset - groove.left();
    setSliderPosition(QStyle::sliderValueFromPosition(minimum(), maximum(), x,
                      qMax(1, groove.width() - handle.width()), opt.upsideDown));
}

void timelineSlider::mousePressEvent(QMouseEvent *e) {
    if (e->button() != Qt::LeftButton) { e->ignore(); return; }
    QStyleOptionSlider opt;
    initStyleOption(&opt);
    const QRect handle = style()->subControlRect(QStyle::CC_Slider, &opt, QStyle::SC_SliderHandle, this);
    mGrabOffset = handle.contains(e->pos()) ? e->pos().x() - handle.left() : handle.width() / 2;
    setSliderDown(true);
    moveTo(e->pos().x());
    e->accept();
}

void timelineSlider::mouseMoveEvent(QMouseEvent *e) {
    if (isSliderDown()) moveTo(e->pos().x());
}

void timelineSlider::mouseReleaseEvent(QMouseEvent *e) {
    if (e->button() == Qt::LeftButton && isSliderDown()) {
        moveTo(e->pos().x());
        setSliderDown(false);
    }
}

timelineSlider::timelineSlider() : QSlider(Qt::Horizontal) {
    setAccessibleName(tr("播放进度"));
    setRange(0, 1000000);
    setEnabled(false);
}

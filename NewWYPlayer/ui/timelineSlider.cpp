#include "timelineSlider.h"
#include "playerTheme.h"
#include <QMouseEvent>
#include <QPainter>
#include <QStyleOptionSlider>

namespace {
constexpr int trackInset = 6;
constexpr qreal handleRadius = 5.5;
}

int timelineSlider::valueAt(qreal x) const {
    if (isSliderDown()) x -= mGrabOffset;
    QStyleOptionSlider option;
    initStyleOption(&option);
    return QStyle::sliderValueFromPosition(minimum(), maximum(), qRound(x) - trackInset,
                                           qMax(1, width() - 2 * trackInset), option.upsideDown);
}

qreal timelineSlider::handleX(int position) const {
    QStyleOptionSlider option;
    initStyleOption(&option);
    return trackInset + QStyle::sliderPositionFromValue(minimum(), maximum(), position,
                                                       qMax(1, width() - 2 * trackInset), option.upsideDown);
}

void timelineSlider::paintEvent(QPaintEvent *) {
    const bool active = isEnabled() && (mHover || isSliderDown() || hasFocus());
    const qreal barHeight = active ? 5.0 : 3.0;
    const qreal y = height() / 2.0;
    const QRectF rail(trackInset, y - barHeight / 2, qMax(0, width() - 2 * trackInset), barHeight);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    const auto &progress = playerThemePalette().progress;
    auto railColor = progress;
    railColor.setAlpha(isEnabled() ? 104 : 56);
    painter.setBrush(railColor);
    painter.drawRoundedRect(rail, barHeight / 2, barHeight / 2);
    const qreal start = handleX(minimum());
    const qreal handle = handleX(sliderPosition());
    painter.setBrush(progress);
    if (start != handle)
        painter.drawRoundedRect(QRectF(qMin(start, handle), rail.y(), qAbs(handle - start), barHeight),
                                barHeight / 2, barHeight / 2);
    if (active) painter.drawEllipse(QPointF(handle, y), handleRadius, handleRadius);
}

bool timelineSlider::event(QEvent *event) {
    if (event->type() == QEvent::Enter || event->type() == QEvent::Leave) {
        mHover = event->type() == QEvent::Enter;
        update();
    }
    return QSlider::event(event);
}

void timelineSlider::moveTo(qreal mouseX) {
    setSliderPosition(valueAt(mouseX));
}

void timelineSlider::mousePressEvent(QMouseEvent *e) {
    if (e->button() != Qt::LeftButton) { e->ignore(); return; }
    const qreal offset = e->position().x() - handleX(sliderPosition());
    mGrabOffset = qAbs(offset) <= handleRadius ? offset : 0;
    setSliderDown(true);
    moveTo(e->position().x());
    update();
    e->accept();
}

void timelineSlider::mouseMoveEvent(QMouseEvent *e) {
    if (isSliderDown()) moveTo(e->position().x());
}

void timelineSlider::mouseReleaseEvent(QMouseEvent *e) {
    if (e->button() == Qt::LeftButton && isSliderDown()) {
        moveTo(e->position().x());
        setSliderDown(false);
        update();
    }
}

timelineSlider::timelineSlider(QWidget *parent) : QSlider(Qt::Horizontal, parent) {
    setAccessibleName(tr("播放进度"));
    setRange(0, 1000000);
    setEnabled(false);
}

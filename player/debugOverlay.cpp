#include "debugOverlay.h"
#include <QPainter>

debugOverlay::debugOverlay(QWidget *owner)
    : QLabel(owner, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus) {
    setObjectName("playbackDebugOverlay");
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setFocusPolicy(Qt::NoFocus);
    setTextFormat(Qt::PlainText);
    setWordWrap(true);
    setContentsMargins(12, 10, 12, 10);
    setStyleSheet("QLabel#playbackDebugOverlay {color:#f2f6f8;background:transparent;border:0;font:14px 'Microsoft YaHei UI';}");
    hide();
}

void debugOverlay::paintEvent(QPaintEvent *event) {
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QColor(255, 255, 255, 40));
        painter.setBrush(QColor(10, 16, 21, 190));
        painter.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), 8, 8);
    }
    QLabel::paintEvent(event);
}

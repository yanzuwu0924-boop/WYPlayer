#include "painterVideoWidget.h"
#include "playbackSession.h"
#include <QEvent>
#include <QPainter>

painterVideoWidget::painterVideoWidget(QWidget *parent) : QWidget(parent) {
    setAttribute(Qt::WA_OpaquePaintEvent);
}

void painterVideoWidget::bindSession(playbackSession &session) {
    mSession = &session;
    session.setPainterSize(size() * devicePixelRatioF());
}

bool painterVideoWidget::event(QEvent *event) {
    const bool handled = QWidget::event(event);
    if (mSession && (event->type() == QEvent::Resize || event->type() == QEvent::Show ||
                     event->type() == QEvent::DevicePixelRatioChange))
        mSession->setPainterSize(size() * devicePixelRatioF());
    return handled;
}

void painterVideoWidget::scheduleFrame() {
    if (!mSession) return;
    auto frame = mSession->exchange().pending();
    if (!frame.ticket) return;
    mCurrent = std::move(frame);
    update();
}

void painterVideoWidget::paintEvent(QPaintEvent *) {
    if (mCurrent.ticket && (!mSession || !mSession->exchange().isCurrent(mCurrent.generation)))
        mCurrent = {};
    QPainter painter(this);
    if (mCurrent.image.isNull()) {
        painter.fillRect(rect(), Qt::black);
        return;
    }
    const auto scale = devicePixelRatioF();
    if (mCurrent.image.size() == size() * scale) {
        // 按实际像素一对一绘制，避免分数缩放比例导致二次采样。
        painter.drawImage(QRectF(QPointF(), QSizeF(mCurrent.image.size()) / scale), mCurrent.image);
    } else {
        // 拉伸期间先铺满旧帧，等调度线程提交新尺寸。
        painter.drawImage(rect(), mCurrent.image);
    }
    painter.end();
    if (mSession && mCurrent.ticket) {
        mSession->exchange().acknowledge(mCurrent.ticket);
        mCurrent.ticket = 0;
    }
}

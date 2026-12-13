#include "videoSurfaceWidget.h"
#include "ui_videoSurfaceWidget.h"
#include "ui_painterSurface.h"
#include "playbackSession.h"
#include <QMouseEvent>

videoSurfaceWidget::videoSurfaceWidget(QWidget *parent) : QWidget(parent) {}

void videoSurfaceWidget::bindSession(playbackSession &session) {
    if (layout()) return;
    mSession = &session;
    // 两份表单互斥加载，软件绘制的窗口层次中不会创建 QRhiWidget。
    auto bind = [this, &session](auto form) {
        form.setupUi(this);
        auto *display = form.display;
        display->setAttribute(Qt::WA_TransparentForMouseEvents);
        display->bindSession(session);
        // 保留容器作为接收者，窗口拖动期间仍能及时派发刷新。
        connect(&session.exchange(), &videoFrameExchange::refreshRequested, this,
                [display] { display->scheduleFrame(); }, Qt::QueuedConnection);
    };
    if (session.backend() == decoderBackend::painter) bind(Ui::painterSurface{});
    else bind(Ui::videoSurfaceWidget{});
}

void videoSurfaceWidget::hideEvent(QHideEvent *event) {
    if (mSession) mSession->exchange().setHidden(true);
    QWidget::hideEvent(event);
}

void videoSurfaceWidget::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    if (!mSession) return;
    mSession->exchange().setHidden(false);
    if (mSession->backend() == decoderBackend::painter) mSession->startPlayback();
}

void videoSurfaceWidget::mouseDoubleClickEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton) {
        emit fullscreenRequested();
        event->accept();
        return;
    }
    QWidget::mouseDoubleClickEvent(event);
}

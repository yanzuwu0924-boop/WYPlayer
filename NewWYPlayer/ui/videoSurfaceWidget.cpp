#include "videoSurfaceWidget.h"
#include "ui_videoSurfaceWidget.h"
#include <QMouseEvent>

videoSurfaceWidget::videoSurfaceWidget(QWidget *parent) : QWidget(parent) {
    Ui::videoSurfaceWidget ui;
    ui.setupUi(this);
    setAttribute(Qt::WA_StyledBackground);
    ui.placeholderTitle->setAttribute(Qt::WA_TransparentForMouseEvents);
}

void videoSurfaceWidget::mouseDoubleClickEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton) {
        emit fullscreenRequested();
        event->accept();
        return;
    }
    QWidget::mouseDoubleClickEvent(event);
}

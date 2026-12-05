#include "playbackInfoWidget.h"
#include "ui_playbackInfoWidget.h"

playbackInfoWidget::playbackInfoWidget(QWidget *parent) : QWidget(parent) {
    Ui::playbackInfoWidget ui;
    ui.setupUi(this);
    setAttribute(Qt::WA_TransparentForMouseEvents);
}

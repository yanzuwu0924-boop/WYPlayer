#include "playbackControlsWidget.h"
#include "ui_playbackControlsWidget.h"

playbackControlsWidget::playbackControlsWidget(QWidget *parent)
    : QWidget(parent), mUi(std::make_unique<Ui::playbackControlsWidget>()) {
    mUi->setupUi(this);
    setAttribute(Qt::WA_StyledBackground);
    connect(mUi->settingsButton, &QToolButton::toggled, this, &playbackControlsWidget::settingsToggled);
    connect(mUi->fullscreenButton, &QToolButton::clicked, this, &playbackControlsWidget::fullscreenRequested);
}

playbackControlsWidget::~playbackControlsWidget() = default;

void playbackControlsWidget::setFullscreen(bool fullscreen) {
    mUi->fullscreenButton->setText(fullscreen ? tr("退出全屏") : tr("全屏"));
}

#include "demoWindow.h"
#include "ui_demoWindow.h"

demoWindow::demoWindow(QWidget *parent)
    : QWidget(parent), mUi(std::make_unique<Ui::demoWindow>()) {
    mUi->setupUi(this);
    setAttribute(Qt::WA_StyledBackground);
    mUi->titleBar->attachToWindow(this);

    connect(mUi->videoSurface, &videoSurfaceWidget::fullscreenRequested, this, &demoWindow::toggleFullscreen);
    connect(mUi->controls, &playbackControlsWidget::fullscreenRequested, this, &demoWindow::toggleFullscreen);
    connect(mUi->controls, &playbackControlsWidget::settingsToggled, mUi->settings, &QWidget::setVisible);
    connect(mUi->settings, &previewSettingsWidget::playbackInfoToggled, mUi->videoInfo, &QWidget::setVisible);
    connect(mUi->settings, &previewSettingsWidget::subtitleToggled, mUi->subtitleLayer, &QWidget::setVisible);
    connect(mUi->settings, &previewSettingsWidget::subtitleBackdropChanged,
            mUi->subtitleLayer, &subtitlePlaceholderWidget::setBackdropOpacity);
    connect(mUi->actionFullscreen, &QAction::triggered, this, &demoWindow::toggleFullscreen);
    connect(mUi->actionExitFullscreen, &QAction::triggered, this, [this] {
        if (isFullScreen())
            toggleFullscreen();
    });
}

demoWindow::~demoWindow() = default;

void demoWindow::changeEvent(QEvent *event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::WindowStateChange) {
        mUi->titleBar->setVisible(!isFullScreen());
        mUi->controls->setFullscreen(isFullScreen());
    }
}

void demoWindow::toggleFullscreen() {
    setWindowState(windowState() ^ Qt::WindowFullScreen);
}

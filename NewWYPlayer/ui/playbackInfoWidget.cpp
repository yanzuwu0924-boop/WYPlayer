#include "playbackInfoWidget.h"
#include "ui_playbackInfoWidget.h"
#include "playerTheme.h"

playbackInfoWidget::playbackInfoWidget(QWidget *parent) : QWidget(parent), mUi(new Ui::playbackInfoWidget) {
    mUi->setupUi(this);
    auto *panel = mUi->infoPanel;
    applyPlaybackInfoTheme(panel);
    setAttribute(Qt::WA_TransparentForMouseEvents);
}

playbackInfoWidget::~playbackInfoWidget() = default;

void playbackInfoWidget::setDecoder(const QString &name) {
    mUi->decoderValue->setText(name);
}

void playbackInfoWidget::setPicture(int width, int height, const QString &color) {
    mUi->resolutionValue->setText(QStringLiteral("%1 × %2").arg(width).arg(height));
    mUi->colorValue->setText(color);
    mUi->infoPanel->updateGeometry();
    updateGeometry();
}

void playbackInfoWidget::setRates(double fps, double mibPerSecond) {
    mUi->fpsValue->setText(QString::number(fps, 'f', 1) + QStringLiteral(" FPS"));
    mUi->readValue->setText(QString::number(mibPerSecond, 'f', 2) + QStringLiteral(" MiB/s"));
}

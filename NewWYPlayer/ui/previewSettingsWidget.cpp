#include "previewSettingsWidget.h"
#include "ui_previewSettingsWidget.h"

previewSettingsWidget::previewSettingsWidget(QWidget *parent) : QWidget(parent) {
    Ui::previewSettingsWidget ui;
    ui.setupUi(this);
    connect(ui.showInfo, &QCheckBox::toggled, this, &previewSettingsWidget::playbackInfoToggled);
    connect(ui.showSubtitles, &QCheckBox::toggled, this, &previewSettingsWidget::subtitleToggled);
    connect(ui.subtitleBackdrop, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int index) {
        constexpr int opacities[]{0, 150, 255};
        emit subtitleBackdropChanged(opacities[qBound(0, index, 2)]);
    });
}

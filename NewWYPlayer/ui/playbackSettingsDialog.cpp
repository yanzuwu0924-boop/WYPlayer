#include "playbackSettingsDialog.h"
#include "ui_playbackSettingsDialog.h"

#include <QSettings>
#include <QSignalBlocker>
#include <QStandardItemModel>
#include "videoFrameAdapter.h"

playbackSettingsDialog::playbackSettingsDialog(QSettings &settings, QWidget *parent)
    : QDialog(parent), mSettings(settings), mUi(new Ui::playbackSettingsDialog) {
    mUi->setupUi(this);
    auto *model = qobject_cast<QStandardItemModel *>(mUi->decoder->model());
    for (int row = 0; model && row < model->rowCount(); ++row) {
        if (row == int(decoderBackend::dxva2) || row == int(decoderBackend::d3d11va)) continue;
        if (auto *item = model->item(row)) {
            item->setEnabled(false);
            item->setToolTip(tr("此后端尚未接入新版播放器"));
        }
    }
    loadBackend();
    connect(mUi->decoder, &QComboBox::currentIndexChanged, this, [this](int value) {
        mSettings.setValue("playback/decoderBackend", value);
    });
    connect(mUi->closeDialog, &QPushButton::clicked, this, &QDialog::close);
}

playbackSettingsDialog::~playbackSettingsDialog() = default;

void playbackSettingsDialog::showEvent(QShowEvent *event) {
    loadBackend();
    QDialog::showEvent(event);
}

void playbackSettingsDialog::loadBackend() {
    int index = mSettings.value("playback/decoderBackend", int(decoderBackend::dxva2)).toInt();
    if (index != int(decoderBackend::dxva2) && index != int(decoderBackend::d3d11va)) {
        index = int(decoderBackend::dxva2);
        mSettings.setValue("playback/decoderBackend", index);
    }
    const QSignalBlocker decoderBlocker(mUi->decoder);
    mUi->decoder->setCurrentIndex(index);
}

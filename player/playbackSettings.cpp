#include "playbackSettings.h"
#include <QtWidgets>

playbackSettings::playbackSettings(QSettings &settings, QWidget *parent)
    : QDialog(parent), mPath(new QLineEdit), mDecoder(new QComboBox), mRenderer(new QComboBox),
      mFullSpeed(new QCheckBox(tr("全速播放"))), mShowDebug(new QCheckBox(tr("显示播放调试信息"))),
      mPlay(new QPushButton(tr("播放"))), mFps(new QLabel(tr("— FPS"))), mReadSpeed(new QLabel(tr("—"))),
      mResolution(new QLabel), mColor(new QLabel) {
    this->setWindowTitle(tr("播放设置"));
    this->setObjectName("playbackSettings");
    this->resize(510, 370);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(20, 16, 20, 16);
    layout->setSpacing(14);

    auto *playback = new QGroupBox(tr("播放选项"));
    auto *options = new QFormLayout(playback);
    auto *files = new QHBoxLayout;
    mPath->setPlaceholderText(tr("输入本地视频路径"));
    mPath->setText(settings.value("video/inputPath", settings.value("video/lastPath")).toString());
    files->addWidget(mPath, 1);
    mPlay->setAutoDefault(false);
    files->addWidget(mPlay);
    options->addRow(tr("视频路径"), files);
    options->addRow(tr("解码方式"), mDecoder);
    options->addRow(tr("渲染方式"), mRenderer);
    mSubtitleChoice = new QComboBox;
    mSubtitleChoice->setObjectName("subtitleTrack");
    mSubtitleChoice->addItem(tr("无内封字幕"), -1);
    mSubtitleChoice->setEnabled(false);
    options->addRow(tr("内封字幕"), mSubtitleChoice);
    mFullSpeed->setToolTip(tr("全速播放时关闭声音，取消勾选恢复原速和音频。"));
    options->addRow(QString(), mFullSpeed);
    mShowDebug->setObjectName("showPlaybackDebug");
    mShowDebug->setToolTip(tr("在视频左上角显示解码、渲染、分辨率、位深色彩、实时帧率和文件读取速度。"));
    mShowDebug->setChecked(settings.value("ui/showPlaybackDebug", false).toBool());
    options->addRow(QString(), mShowDebug);
    layout->addWidget(playback);

    auto *stats = new QGroupBox(tr("当前视频"));
    auto *rows = new QFormLayout(stats);
    mResolution->setText(tr("—"));
    mColor->setText(tr("—"));
    mFps->setToolTip(tr("每秒完成渲染提交的帧数"));
    rows->addRow(tr("分辨率"), mResolution);
    rows->addRow(tr("位深与色彩"), mColor);
    rows->addRow(tr("实时帧率"), mFps);
    mReadSpeed->setToolTip(tr("音频和视频从文件读取的总字节数，包含系统缓存命中的读取。"));
    rows->addRow(tr("文件读取速度"), mReadSpeed);
    layout->addWidget(stats);
    layout->addStretch();
    auto *buttons = new QDialogButtonBox;
    auto *closeButton = buttons->addButton(tr("关闭"), QDialogButtonBox::RejectRole);
    closeButton->setAutoDefault(false);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
}

QLineEdit *playbackSettings::path() const {
    return mPath;
}
QComboBox *playbackSettings::decoder() const {
    return mDecoder;
}
QComboBox *playbackSettings::renderer() const {
    return mRenderer;
}
QCheckBox *playbackSettings::fullSpeed() const {
    return mFullSpeed;
}
QCheckBox *playbackSettings::showDebug() const {
    return mShowDebug;
}
QPushButton *playbackSettings::openButton() const {
    return mPlay;
}
QLabel *playbackSettings::frameRate() const {
    return mFps;
}
QLabel *playbackSettings::readSpeed() const {
    return mReadSpeed;
}
QLabel *playbackSettings::resolution() const {
    return mResolution;
}
QLabel *playbackSettings::color() const {
    return mColor;
}
QComboBox *playbackSettings::subtitleChoice() const {
    return mSubtitleChoice;
}

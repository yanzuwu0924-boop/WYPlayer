#include "playbackPage.h"
#include "videoScreen.h"
#include "timelineSlider.h"
#include <QtWidgets>

playbackPage::playbackPage(QWidget *parent)
    : QWidget(parent), mScreen(new videoScreen), mLayout(new QGridLayout(this)) {
    setObjectName("playbackPage");
    mLayout->setContentsMargins(0, 0, 0, 0);
    mLayout->setSpacing(0);
    mLayout->setRowStretch(0, 1);
    mWidgets.panel = new QWidget(this);
    mWidgets.panel->setObjectName("dock");
    // A native Qt sibling is needed above the embedded native video surface.
    mWidgets.panel->setAttribute(Qt::WA_NativeWindow);
    mWidgets.transport = new QWidget(mWidgets.panel);
    mWidgets.pause = new QPushButton(tr("暂停"));
    mWidgets.pause->setObjectName("transport");
    mWidgets.pause->setCheckable(true);
    mWidgets.stop = new QPushButton(tr("停止"));
    mWidgets.speed = new QPushButton("1.0x");
    mWidgets.aspect = new QPushButton(tr("保持宽高比"));
    mWidgets.settings = new QPushButton(tr("设置"));
    mWidgets.fullscreen = new QPushButton(tr("全屏"));
    mWidgets.subtitles = new QPushButton(tr("字幕"));
    mWidgets.subtitles->setObjectName("subtitleMenu");
    mWidgets.subtitles->setMenu(new QMenu(mWidgets.subtitles));
    mWidgets.subtitles->setEnabled(false);
    mWidgets.timeline = new timelineSlider;
    mWidgets.time = new QLabel;
    mWidgets.volume = new QSlider(Qt::Horizontal);
    mWidgets.status = new QLabel(tr("请选择视频文件"));
    mWidgets.status->setTextFormat(Qt::PlainText);
    mWidgets.status->setObjectName("status");
    mWidgets.status->hide();
    auto *panel = new QVBoxLayout(mWidgets.panel);
    panel->setContentsMargins(18, 8, 18, 6);
    auto *row = new QHBoxLayout(mWidgets.transport);
    row->setContentsMargins(0, 0, 0, 0);
    row->addWidget(mWidgets.pause);
    row->addWidget(mWidgets.timeline, 1);
    row->addWidget(mWidgets.time);
    row->addWidget(mWidgets.speed);
    row->addWidget(mWidgets.subtitles);
    row->addWidget(new QLabel(tr("音量")));
    row->addWidget(mWidgets.volume);
    row->addWidget(mWidgets.stop);
    row->addWidget(mWidgets.aspect);
    row->addWidget(mWidgets.settings);
    row->addWidget(mWidgets.fullscreen);
    panel->addWidget(mWidgets.transport);
    panel->addWidget(mWidgets.status);
    mWidgets.settings->hide();
    mLayout->addWidget(mScreen, 0, 0);
    mLayout->addWidget(mWidgets.panel, 1, 0);
}
const playbackWidgets &playbackPage::widgets() const {
    return mWidgets;
}
videoScreen *playbackPage::screen() const {
    return mScreen;
}
void playbackPage::setFullscreen(bool fullscreen) {
    mLayout->removeWidget(mWidgets.panel);
    mLayout->addWidget(mWidgets.panel, fullscreen ? 0 : 1, 0, fullscreen ? Qt::AlignBottom : Qt::Alignment());
    mScreen->setFullscreenVideo(fullscreen);
    mWidgets.settings->setVisible(fullscreen);
    revealControls();
}
void playbackPage::revealControls() {
    mWidgets.panel->show();
    mWidgets.panel->raise();
}

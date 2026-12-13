#include "playbackControlsWidget.h"
#include "ui_playbackControlsWidget.h"
#include "playerTheme.h"

#include <QEnterEvent>
#include <QMouseEvent>
#include <QSettings>
#include <QList>
#include <QActionGroup>
#include <QMenu>
#include <QStyledItemDelegate>

namespace {
const QList<double> playbackRates{0.5, 0.75, 1.0, 1.25, 1.5, 2.0};
}

QString playbackControlsWidget::timeText(qint64 ms) {
    const auto seconds = ms / 1000;
    const auto minutes = seconds / 60;
    const QString mmss = QStringLiteral("%1:%2").arg(minutes % 60, 2, 10, QLatin1Char('0'))
                                                .arg(seconds % 60, 2, 10, QLatin1Char('0'));
    return minutes >= 60 ? QString::number(minutes / 60) + QLatin1Char(':') + mmss : mmss;
}

playbackControlsWidget::playbackControlsWidget(QWidget *parent)
    : QWidget(parent), mUi(new Ui::playbackControlsWidget) {
    mUi->setupUi(this);
    mUi->volumeButton->setIcon(playerThemeIcon(QStringLiteral(":/playback/volume.svg")));
    mUi->audioTrackButton->setIcon(playerThemeIcon(QStringLiteral(":/playback/audio-tracks.svg")));
    mUi->subtitleButton->setIcon(playerThemeIcon(QStringLiteral(":/playback/captions.svg")));
    mUi->aspectButton->setIcon(playerThemeIcon(QStringLiteral(":/playback/fit-video.svg"),
                                              QStringLiteral(":/playback/fill-video.svg")));
    mUi->fullscreenButton->setIcon(playerThemeIcon(QStringLiteral(":/playback/fullscreen.svg")));
    auto *speed = mUi->speed;
    speed->setItemDelegate(new QStyledItemDelegate(speed));
    speed->setLabelDrawingMode(QComboBox::LabelDrawingMode::UseDelegate);
    for (int index = 0; index < speed->count(); ++index) {
        speed->setItemData(index, QVariant::fromValue(Qt::Alignment(Qt::AlignCenter)), Qt::TextAlignmentRole);
    }
    auto *panel = mUi->controlsPanel;
    applyPlaybackControlsTheme(panel);
    panel->setAttribute(Qt::WA_StyledBackground);
    mUi->timeline->installEventFilter(this);
    connect(mUi->fullscreenButton, &QToolButton::clicked, this, &playbackControlsWidget::fullscreenRequested);
    connect(mUi->playButton, &QToolButton::toggled, this, &playbackControlsWidget::updatePauseButton);
    connect(mUi->playButton, &QToolButton::toggled, this, &playbackControlsWidget::pauseToggled);
    connect(mUi->volumeButton, &QToolButton::clicked, this, [this] {
        const int volume = mUi->volume->value();
        if (volume > 0) {
            mVolumeBeforeMute = volume;
            mUi->volume->setValue(0);
        } else {
            mUi->volume->setValue(mVolumeBeforeMute);
        }
    });
    connect(mUi->volume, &QSlider::valueChanged, this, [this, wasMuted = mUi->volume->value() == 0](int volume) mutable {
        const bool muted = volume == 0;
        if (muted != wasMuted) {
            wasMuted = muted;
            const auto icon = muted ? QStringLiteral(":/playback/mute.svg") : QStringLiteral(":/playback/volume.svg");
            const auto label = muted ? tr("取消静音") : tr("静音");
            mUi->volumeButton->setIcon(playerThemeIcon(icon));
            mUi->volumeButton->setToolTip(label);
            mUi->volumeButton->setAccessibleName(label);
        }
    });
    connect(mUi->aspectButton, &QToolButton::toggled, this, [this](bool fill) {
        mUi->aspectButton->setToolTip(fill ? tr("铺满画面（点击保持宽高比）") : tr("保持宽高比（点击铺满画面）"));
    });
    connect(mUi->volume, &QSlider::valueChanged, this, &playbackControlsWidget::volumeChanged);
    connect(mUi->aspectButton, &QToolButton::toggled, this, &playbackControlsWidget::fillChanged);
    connect(mUi->speed, &QComboBox::currentIndexChanged, this, [this](int index) {
        if (index >= 0 && index < playbackRates.size()) emit rateChanged(playbackRates[index]);
    });
    connect(mUi->timeline, &QSlider::sliderPressed, this, [this] { emit scrubbingChanged(true); });
    connect(mUi->timeline, &QSlider::sliderReleased, this, [this] {
        emit seekRequested(mDuration * mUi->timeline->sliderPosition() / mUi->timeline->maximum());
        emit scrubbingChanged(false);
    });
    connect(mUi->timeline, &QSlider::sliderMoved, this, [this](int value) {
        mUi->currentTime->setText(timeText(mDuration * value / mUi->timeline->maximum()));
    });
    updatePauseButton(false);
}

playbackControlsWidget::~playbackControlsWidget() = default;

void playbackControlsWidget::setSubtitleTracks(const QList<subtitleTrackInfo> &tracks, int selectedTrack) {
    if (tracks.isEmpty()) return;
    auto *button = mUi->subtitleButton;
    auto *menu = new QMenu(button);
    auto *group = new QActionGroup(menu);
    auto *off = menu->addAction(tr("关闭字幕"));
    off->setCheckable(true);
    off->setData(-1);
    group->addAction(off);
    off->setChecked(selectedTrack < 0);
    menu->addSeparator();
    for (const auto &track : tracks) {
        auto *action = menu->addAction(track.label);
        action->setCheckable(true);
        action->setData(track.streamIndex);
        group->addAction(action);
        action->setEnabled(track.supported);
        action->setChecked(track.streamIndex == selectedTrack);
    }
    connect(group, &QActionGroup::triggered, this,
            [this](QAction *action) { emit subtitleTrackSelected(action->data().toInt()); });
    button->setMenu(menu);
    button->setPopupMode(QToolButton::InstantPopup);
    button->setToolTip(tr("选择字幕轨"));
    button->setEnabled(true);
}

void playbackControlsWidget::setAudioTracks(const QList<audioTrackInfo> &tracks, int selectedTrack) {
    if (tracks.isEmpty()) return;
    auto *button = mUi->audioTrackButton;
    auto *menu = new QMenu(button);
    auto *group = new QActionGroup(menu);
    for (const auto &track : tracks) {
        auto *action = menu->addAction(track.label);
        action->setData(track.streamIndex);
        action->setCheckable(true);
        action->setEnabled(track.supported);
        group->addAction(action);
    }
    connect(group, &QActionGroup::triggered, this,
            [this](QAction *action) { emit audioTrackSelected(action->data().toInt()); });
    button->setMenu(menu);
    button->setEnabled(true);
    button->setToolTip(tr("选择音轨"));
    setSelectedAudioTrack(selectedTrack);
}

void playbackControlsWidget::setSelectedAudioTrack(int streamIndex) {
    if (auto *menu = mUi->audioTrackButton->menu()) {
        for (auto *action : menu->actions())
            action->setChecked(action->data().toInt() == streamIndex);
    }
}

void playbackControlsWidget::closeTrackMenus() {
    if (auto *menu = mUi->subtitleButton->menu()) menu->close();
    if (auto *menu = mUi->audioTrackButton->menu()) menu->close();
}

void playbackControlsWidget::setFullscreen(bool fullscreen) {
    const auto icon = fullscreen ? QStringLiteral(":/playback/exit-fullscreen.svg") : QStringLiteral(":/playback/fullscreen.svg");
    mUi->fullscreenButton->setIcon(playerThemeIcon(icon));
    mUi->fullscreenButton->setToolTip(fullscreen ? tr("退出全屏（Esc）") : tr("全屏（F11）"));
    mUi->fullscreenButton->setAccessibleName(fullscreen ? tr("退出全屏") : tr("全屏"));
}

void playbackControlsWidget::setNotice(const QString &message) {
    mUi->notice->setText(message);
    mUi->notice->setVisible(!message.isEmpty());
    mUi->overlayLayout->invalidate();
}

void playbackControlsWidget::restorePreferences(QSettings &settings) {
    const double rate = settings.value("playback/speed", 1.0).toDouble();
    for (int index = 0; index < playbackRates.size(); ++index) {
        if (qFuzzyCompare(rate, playbackRates[index])) {
            mUi->speed->setCurrentIndex(index);
            break;
        }
    }
    mUi->volume->setValue(settings.value("playback/volume", 70).toInt());
    mUi->aspectButton->setChecked(settings.value("playback/fillVideoArea", false).toBool());
    connect(mUi->speed, &QComboBox::currentIndexChanged, this, [&settings](int index) {
        if (index >= 0 && index < playbackRates.size())
            settings.setValue("playback/speed", playbackRates[index]);
    });
    auto *volumeSlider = mUi->volume;
    connect(volumeSlider, &QSlider::valueChanged, this, [volumeSlider, &settings](int volume) {
        if (!volumeSlider->isSliderDown()) settings.setValue("playback/volume", volume);
    });
    connect(volumeSlider, &QSlider::sliderReleased, this, [volumeSlider, &settings] {
        settings.setValue("playback/volume", volumeSlider->sliderPosition());
    });
    connect(mUi->aspectButton, &QToolButton::toggled, this, [&settings](bool fill) {
        settings.setValue("playback/fillVideoArea", fill);
    });
}

void playbackControlsWidget::setFullSpeed(bool enabled) {
    mUi->speed->setDisabled(enabled);
}

void playbackControlsWidget::togglePause() {
    mUi->playButton->click();
}

bool playbackControlsWidget::isPaused() const {
    return mUi->playButton->isChecked();
}

bool playbackControlsWidget::isAdjusting() const {
    return mUi->timeline->isSliderDown() || mUi->volume->isSliderDown();
}

bool playbackControlsWidget::isPointerOver() const {
    return isVisible() && underMouse();
}

void playbackControlsWidget::updatePauseButton(bool paused) {
    const auto icon = paused ? QStringLiteral(":/playback/play.svg") : QStringLiteral(":/playback/pause.svg");
    const auto label = paused ? tr("继续（空格）") : tr("暂停（空格）");
    mUi->playButton->setIcon(playerThemeIcon(icon));
    mUi->playButton->setToolTip(label);
    mUi->playButton->setAccessibleName(label);
}

void playbackControlsWidget::setTimelinePreview(QLabel *preview) {
    mPreview = preview;
    applyTimelinePreviewTheme(preview);
}

void playbackControlsWidget::setTimeline(qint64 duration, bool seekable) {
    mDuration = duration;
    mUi->totalTime->setText(duration > 0 ? timeText(duration) : tr("--:--"));
    const bool enabled = seekable && duration > 0;
    mUi->timeline->setEnabled(enabled);
    if (enabled) mUi->timeline->setCursor(Qt::PointingHandCursor);
    else mUi->timeline->unsetCursor();
    if (enabled && mPreview && mUi->timeline->underMouse())
        showTimelinePreview(mUi->timeline->mapFromGlobal(QCursor::pos()).x());
}

void playbackControlsWidget::setPosition(qint64 position) {
    if (mUi->timeline->isSliderDown()) return;
    const auto text = timeText(position);
    const int value = mDuration > 0
        ? int(qBound<qint64>(0, position, mDuration) * mUi->timeline->maximum() / mDuration) : 0;
    if (mUi->currentTime->text() == text && mUi->timeline->value() == value) return;
    mUi->currentTime->setText(text);
    mUi->timeline->setValue(value);
}

void playbackControlsWidget::leaveEvent(QEvent *event) {
    QWidget::leaveEvent(event);
    emit pointerLeft();
}

bool playbackControlsWidget::eventFilter(QObject *watched, QEvent *event) {
    auto *slider = mUi->timeline;
    if (watched == slider && mPreview) {
        const auto type = event->type();
        if (!slider->isEnabled() || type == QEvent::Hide ||
            (type == QEvent::Leave && !slider->isSliderDown())) {
            mPreview->hide();
        } else if (type == QEvent::Enter) {
            showTimelinePreview(static_cast<QEnterEvent *>(event)->position().x());
        } else if (type == QEvent::MouseMove || type == QEvent::MouseButtonRelease) {
            const auto pos = static_cast<QMouseEvent *>(event)->position();
            if (QRectF(slider->rect()).contains(pos) || (type == QEvent::MouseMove && slider->isSliderDown()))
                showTimelinePreview(pos.x());
            else
                mPreview->hide();
        } else if ((type == QEvent::Move || type == QEvent::Resize) && mPreview->isVisible()) {
            const auto pos = slider->mapFromGlobal(QCursor::pos());
            if (slider->rect().contains(pos) || slider->isSliderDown()) showTimelinePreview(pos.x());
            else mPreview->hide();
        }
    }
    return QWidget::eventFilter(watched, event);
}

void playbackControlsWidget::showTimelinePreview(qreal x) {
    auto *slider = mUi->timeline;
    const auto target = mDuration * slider->valueAt(x) / slider->maximum();
    const auto text = timeText(target);
    if (mPreview->text() != text) {
        mPreview->setText(text);
        mPreview->adjustSize();
    }
    const auto origin = slider->mapTo(mPreview->parentWidget(), QPoint());
    const int left = qBound(0, qRound(x) - mPreview->width() / 2, qMax(0, slider->width() - mPreview->width()));
    mPreview->move(origin.x() + left, qMax(0, origin.y() - mPreview->height() - 6));
    if (mPreview->isHidden()) mPreview->show();
}

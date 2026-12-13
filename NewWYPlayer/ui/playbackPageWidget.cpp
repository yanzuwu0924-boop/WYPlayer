#include "playbackPageWidget.h"
#include "ui_playbackPageWidget.h"

#include <QApplication>
#include <QEvent>
#include <QScopedValueRollback>
#include <QSettings>
#include "playbackSession.h"
#include "playerError.h"

playbackPageWidget::playbackPageWidget(QWidget *parent)
    : QWidget(parent), mUi(new Ui::playbackPageWidget), mPlaybackOptionsMenu(this) {
    mUi->setupUi(this);
    setStyleSheet({}); // 清除 Designer 占位样式，真实控件自行应用统一主题。
    mSubtitleBottomMargin = mUi->subtitlePlacement->contentsMargins().bottom();
    mUi->subtitleLayer->raise();
    mUi->videoInfo->raise();
    mUi->controls->raise();
    mUi->timelinePreview->raise();
    mUi->controls->setTimelinePreview(mUi->timelinePreview);
    connect(mUi->controls, &playbackControlsWidget::fillChanged, this, [this](bool fill) {
        mFill = fill;
        fitVideo();
    });
    mUi->videoInfo->hide();
    mPlaybackOptionsMenu.addAction(mUi->actionFullSpeed);
    mPlaybackOptionsMenu.addAction(mUi->actionShowPlaybackInfo);
    connect(mUi->videoSurface, &QWidget::customContextMenuRequested, this, [this](const QPoint &position) {
        revealControls();
        mPlaybackOptionsMenu.popup(mUi->videoSurface->mapToGlobal(position));
    });
    connect(&mPlaybackOptionsMenu, &QMenu::aboutToHide, this, &playbackPageWidget::revealControls);
    connect(mUi->actionFullSpeed, &QAction::toggled, mUi->controls, &playbackControlsWidget::setFullSpeed);
    connect(mUi->actionShowPlaybackInfo, &QAction::toggled, mUi->videoInfo, &QWidget::setVisible);

    mControlsTimer.setSingleShot(true);
    connect(&mControlsTimer, &QTimer::timeout, this, &playbackPageWidget::hideInactiveControls);
    connect(mUi->videoSurface, &videoSurfaceWidget::fullscreenRequested, this, &playbackPageWidget::fullscreenRequested);
    connect(mUi->controls, &playbackControlsWidget::fullscreenRequested, this, &playbackPageWidget::fullscreenRequested);
    connect(mUi->controls, &playbackControlsWidget::pauseToggled, this, &playbackPageWidget::revealControls);
    connect(mUi->controls, &playbackControlsWidget::pointerLeft, this, &playbackPageWidget::restartControlsTimer);
    // 鼠标移动可能发生在任意子控件上，包括滑块和按钮。
    for (auto *widget : findChildren<QWidget *>()) {
        widget->setMouseTracking(true);
        widget->installEventFilter(this);
    }
    setFullscreen(false);
}

playbackPageWidget::~playbackPageWidget() = default;

void playbackPageWidget::setNotice(const QString &message) {
    mUi->controls->setNotice(message);
    revealControls();
}

void playbackPageWidget::restorePreferences(QSettings &settings) {
    mUi->controls->restorePreferences(settings);
    mUi->actionFullSpeed->setChecked(settings.value("playback/fullSpeed", false).toBool());
    mUi->actionShowPlaybackInfo->setChecked(settings.value("ui/showPlaybackDebug", false).toBool());
    connect(mUi->actionFullSpeed, &QAction::toggled, this, [&settings](bool enabled) {
        settings.setValue("playback/fullSpeed", enabled);
    });
    connect(mUi->actionShowPlaybackInfo, &QAction::toggled, this, [&settings](bool visible) {
        settings.setValue("ui/showPlaybackDebug", visible);
    });
}

void playbackPageWidget::setFullscreen(bool fullscreen) {
    mFullscreen = fullscreen;
    mUi->controls->setFullscreen(fullscreen);
    revealControls();
}

void playbackPageWidget::setSettingsVisible(bool visible) {
    mSettingsVisible = visible;
    revealControls();
}

void playbackPageWidget::stopInteraction() {
    mPlaybackOptionsMenu.close();
    mUi->controls->closeTrackMenus();
    mControlsTimer.stop();
}

void playbackPageWidget::togglePause() {
    mUi->controls->togglePause();
}

bool playbackPageWidget::event(QEvent *event) {
    const bool handled = QWidget::event(event);
    if (event->type() == QEvent::Resize || event->type() == QEvent::LayoutRequest) {
        fitVideo();
        // 边距变更会使布局失效，拖动时在本次绘制前就应用新的视频和浮层位置。
        layout()->activate();
    }
    return handled;
}

bool playbackPageWidget::eventFilter(QObject *watched, QEvent *event) {
    const auto type = event->type();
    if ((type == QEvent::Move || type == QEvent::Resize) && watched == window() &&
        isVisible() && !mHandlingGeometry) {
        // 系统拖动时 Qt 可能持续合成旧画面，延后派发调度线程的刷新通知。
        // 只交付视频和字幕控件的排队调用，沿用本次窗口合成，避免额外送显。
        QScopedValueRollback guard(mHandlingGeometry, true);
        QCoreApplication::sendPostedEvents(mUi->videoSurface, QEvent::MetaCall);
        QCoreApplication::sendPostedEvents(mUi->subtitleLayer, QEvent::MetaCall);
    }
    if (type == QEvent::MouseMove && watched != window())
        revealControls();
    return QWidget::eventFilter(watched, event);
}

void playbackPageWidget::revealControls() {
    mUi->controls->show();
    unsetCursor();
    restartControlsTimer();
}

void playbackPageWidget::restartControlsTimer() {
    if (mPlaybackStarted && mUi->controls->isVisible() && !mUi->controls->isPaused() &&
        !mUi->controls->isPointerOver() && !mSettingsVisible)
        mControlsTimer.start(mFullscreen ? 1000 : 2000);
    else
        mControlsTimer.stop();
}

void playbackPageWidget::hideInactiveControls() {
    if (!mPlaybackStarted || mUi->controls->isPaused() || mSettingsVisible)
        return;
    if (mUi->controls->isAdjusting() || QApplication::activePopupWidget() || QApplication::activeModalWidget()) {
        mControlsTimer.start();
        return;
    }
    if (mUi->controls->isPointerOver()) return;
    mUi->controls->hide();
    if (mFullscreen) setCursor(Qt::BlankCursor);
}

void playbackPageWidget::bindSession(playbackSession &session) {
    window()->installEventFilter(this);
    connect(&session, &playbackSession::startedPlayback, this, [this] {
        mPlaybackStarted = true;
        revealControls();
    });
    connect(&session, &playbackSession::result, this, [this] {
        mPlaybackStarted = false;
        revealControls();
    });
    mUi->videoSurface->bindSession(session);
    mUi->videoInfo->setDecoder(backendLabel(session.backend()));
    auto *controls = mUi->controls;
    connect(mUi->timelinePreview, &timelinePreviewWidget::thumbnailRequested,
            &session.thumbnails(), &thumbnailReader::request);
    connect(&session.thumbnails(), &thumbnailReader::ready, mUi->timelinePreview,
            &timelinePreviewWidget::setThumbnail, Qt::QueuedConnection);
    connect(controls, &playbackControlsWidget::pauseToggled, &session, &playbackSession::setPaused);
    connect(controls, &playbackControlsWidget::scrubbingChanged, &session, &playbackSession::setScrubbing);
    connect(controls, &playbackControlsWidget::seekRequested, &session, &playbackSession::seekTo);
    connect(controls, &playbackControlsWidget::volumeChanged, &session, &playbackSession::setVolume);
    connect(controls, &playbackControlsWidget::rateChanged, &session, &playbackSession::setPlaybackRate);
    connect(controls, &playbackControlsWidget::audioTrackSelected, &session, &playbackSession::selectAudioTrack);
    connect(&session, &playbackSession::audioTracksReady, controls, &playbackControlsWidget::setAudioTracks);
    connect(&session, &playbackSession::audioTrackChanged, controls, &playbackControlsWidget::setSelectedAudioTrack);
    connect(controls, &playbackControlsWidget::subtitleTrackSelected, &session, &playbackSession::selectSubtitleTrack);
    connect(controls, &playbackControlsWidget::subtitleTrackSelected, this, [this](int index) {
        setSubtitleBitmapMode(mBitmapSubtitleTracks.contains(index));
    });
    connect(mUi->actionFullSpeed, &QAction::toggled, &session, &playbackSession::setFullSpeed);
    connect(&session, &playbackSession::timelineReady, controls, &playbackControlsWidget::setTimeline);
    connect(&session, &playbackSession::picture, this, [this](int w, int h, double aspect, const QString &color) {
        mAspect = aspect;
        fitVideo();
        mUi->videoInfo->setPicture(w, h, color);
    });
    connect(&session, &playbackSession::seekFailed, this, &playbackPageWidget::setNotice);
    connect(&session, &playbackSession::audioUnavailable, this, &playbackPageWidget::setNotice);
    connect(&session, &playbackSession::subtitleUnavailable, this, &playbackPageWidget::setNotice);
    connect(&session, &playbackSession::subtitleTracksReady, this,
            [this, controls](const QList<subtitleTrackInfo> &tracks, int selectedTrack) {
        mBitmapSubtitleTracks.clear();
        for (const auto &track : tracks)
            if (track.supported && track.bitmap) mBitmapSubtitleTracks.insert(track.streamIndex);
        setSubtitleBitmapMode(mBitmapSubtitleTracks.contains(selectedTrack));
        controls->setSubtitleTracks(tracks, selectedTrack);
    });
    connect(&session, &playbackSession::subtitleTextChanged, mUi->subtitleLayer, &subtitleWidget::setText);
    connect(&session, &playbackSession::subtitleBitmapChanged, mUi->subtitleLayer, &subtitleWidget::setBitmap);
}

void playbackPageWidget::updateProgress(qint64 position, double fps, double mibPerSecond) {
    mUi->controls->setPosition(position);
    if (mUi->videoInfo->isVisible()) mUi->videoInfo->setRates(fps, mibPerSecond);
}

void playbackPageWidget::fitVideo() {
    const QRect available = mUi->pictureLayout->geometry();
    if (available.isEmpty()) return;
    QSize picture = available.size();
    if (!mFill && mAspect > 0) {
        if (available.width() > available.height() * mAspect) picture.setWidth(qMax(1, qRound(available.height() * mAspect)));
        else picture.setHeight(qMax(1, qRound(available.width() / mAspect)));
    }
    const QSize padding = available.size() - picture;
    const int left = padding.width() / 2;
    const int top = padding.height() / 2;
    const int right = padding.width() - left;
    const int bottom = padding.height() - top;
    mUi->pictureLayout->setContentsMargins(left, top, right, bottom);
    // 竖版画面过窄时，保留可操作的控制栏宽度。
    const bool fitsPictureWidth = picture.width() >= mUi->controls->minimumSizeHint().width();
    mUi->controlsPlacement->setContentsMargins(fitsPictureWidth ? left : 0, 0,
                                               fitsPictureWidth ? right : 0, bottom);
    updateSubtitleInset(picture.height());
}

void playbackPageWidget::updateSubtitleInset(int pictureHeight) {
    const int overlap = qMin(mUi->controls->sizeHint().height(), pictureHeight / 2);
    auto margins = mUi->subtitlePlacement->contentsMargins();
    margins.setBottom(mBitmapSubtitleMode ? 0 : mSubtitleBottomMargin + overlap);
    mUi->subtitlePlacement->setContentsMargins(margins);
}

void playbackPageWidget::setSubtitleBitmapMode(bool enabled) {
    if (enabled == mBitmapSubtitleMode) return;
    mBitmapSubtitleMode = enabled;
    mUi->subtitlePlacement->setStretch(0, enabled ? 0 : 2);
    fitVideo();
}

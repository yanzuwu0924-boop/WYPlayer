#include "playerWindow.h"
#include "playbackPage.h"
#include "windowFrame.h"
#include "playbackSettings.h"
#include "playback.h"
#include "library.h"
#include "timelineSlider.h"
#include "videoScreen.h"
#include "debugOverlay.h"
#include "subtitleChannel.h"
#include "subtitleOverlay.h"
#include <QtWidgets>

static QString timeText(qint64 ms) {
    const qint64 s = ms / 1000;
    return QStringLiteral("%1:%2:%3").arg(s / 3600).arg(s / 60 % 60, 2, 10, QChar('0')).arg(s % 60, 2, 10, QChar('0'));
}

void playerWindow::updateSubtitleOverlay() {
    if (mSubtitleOverlay) mSubtitleOverlay->synchronize(mScreen->videoRect(),
        mSession && mSession->presentedFrames()>0 && isVisible() && !isMinimized() && mScreen->isVisible());
}

void playerWindow::selectSubtitle(int streamIndex) {
    if (!mSubtitleChannel) return;
    mSubtitleChannel->select(streamIndex);
    const int selected=mSubtitleChannel->selected();
    { QSignalBlocker blocker(mSubtitleChoice); mSubtitleChoice->setCurrentIndex(mSubtitleChoice->findData(selected)); }
    for (auto *action:mSubtitleButton->menu()->actions()) action->setChecked(action->data().toInt()==selected);
    mSettings.setValue(mSubtitleKey+"/stream",selected);
    mSettings.setValue(mSubtitleKey+"/fileSize",mMediaSize);
    mSettings.setValue(mSubtitleKey+"/modifiedMs",mMediaModified);
}

void playerWindow::setupSubtitleTracks() {
    if (!mSubtitleChannel) return;
    const auto source=mSubtitleChannel->source();
    if (!source) return;
    QSignalBlocker blocker(mSubtitleChoice);
    mSubtitleChoice->clear(); mSubtitleButton->menu()->clear();
    const auto add=[&](const QString &label,int index,bool enabled) {
        mSubtitleChoice->addItem(label,index);
        auto *model=qobject_cast<QStandardItemModel *>(mSubtitleChoice->model());
        if (model) model->item(mSubtitleChoice->count()-1)->setEnabled(enabled);
        auto *action=mSubtitleButton->menu()->addAction(label);
        action->setData(index); action->setEnabled(enabled); action->setCheckable(true);
        action->setChecked(index==mSubtitleChannel->selected());
        connect(action,&QAction::triggered,this,[this,index]{selectSubtitle(index);});
    };
    add(tr("关闭字幕"),-1,true);
    bool supported=false;
    for (const auto &track:source->tracks) { add(track.label,track.index,track.supported); supported|=track.supported; }
    mSubtitleChoice->setCurrentIndex(mSubtitleChoice->findData(mSubtitleChannel->selected()));
    mSubtitleChoice->setEnabled(!source->tracks.isEmpty());
    mSubtitleButton->setEnabled(!source->tracks.isEmpty());
    mSubtitleButton->setToolTip(source->tracks.isEmpty()?tr("此文件没有内封字幕"):tr("选择内封字幕；位图字幕暂不支持"));
    if (supported) {
        try {
            mSubtitleOverlay=new subtitleOverlay(this,mSubtitleChannel);
            const QPointer<subtitleOverlay> layer=mSubtitleOverlay;
            connect(mSubtitleOverlay,&subtitleOverlay::unavailable,this,[this,layer](const QString &reason){
                if (!layer || layer!=mSubtitleOverlay || !mSession) return;
                selectSubtitle(-1); mSubtitleTimer.stop(); layer->synchronize({},false);
                mSubtitleChoice->setEnabled(false); mSubtitleButton->setEnabled(false);
                mSubtitleButton->setToolTip(reason); showNotice(reason);
            });
            mSubtitleTimer.start(); updateSubtitleOverlay();
        } catch (const std::exception &error) { selectSubtitle(-1); showNotice(QString::fromUtf8(error.what())); }
    }
}

void playerWindow::requestFile(const QString &path) {
    if (path.isEmpty() || mClosing) return;
    const QFileInfo file(path);
    if (!file.isFile() || !file.isReadable()) {
        showNotice(tr("无法打开 %1，请确认文件仍在原位置且可以读取。").arg(file.fileName()));
        return;
    }
    if (mSession) {
        if (mNextFile.isEmpty() && mStop->isEnabled() && file == QFileInfo(mCurrentFile)) {
            return;
        }
        mNextFile = file.absoluteFilePath();
        mSession->stop();
        return;
    }
    start(file.absoluteFilePath());
}

void playerWindow::restorePreferences() {
    const int savedBackend = mSettings.value("playback/decoderBackend", int(decoderBackend::d3d11)).toInt();
    const int index = mDecoder->findData(savedBackend);
    mDecoder->setCurrentIndex(index >= 0 ? index : 0);
    const double rate = mSettings.value("playback/rate", 1.0).toDouble();
    for (auto *action : mSpeed->menu()->actions())
        if (qFuzzyCompare(action->data().toDouble(), rate)) { action->trigger(); break; }
    mVolume->setValue(qBound(0, mSettings.value("playback/volume", 100).toInt(), 100));
    const bool fill = mSettings.value("playback/fillVideoArea", false).toBool();
    for (auto *action : mAspectMode->menu()->actions())
        if (action->data().toBool() == fill) { action->trigger(); break; }
    mFullSpeed->setChecked(mSettings.value("playback/fullSpeed", false).toBool());
}

qint64 playerWindow::loadPlaybackPosition(const QString &file) {
    const QFileInfo info(file);
    QString path = info.canonicalFilePath();
    if (path.isEmpty()) path = info.absoluteFilePath();
    path = QDir::cleanPath(QDir::fromNativeSeparators(path)).toCaseFolded();
    mPositionKey = "playbackPositions/" + QString::fromLatin1(QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha256).toHex());
    mMediaSize = info.size(); mMediaModified = info.lastModified().toMSecsSinceEpoch();
    if (mSettings.value(mPositionKey + "/fileSize", -1).toLongLong() != mMediaSize ||
        mSettings.value(mPositionKey + "/modifiedMs", -1).toLongLong() != mMediaModified) {
        mSettings.remove(mPositionKey);
        return 0;
    }
    return qMax<qint64>(0, mSettings.value(mPositionKey + "/positionMs", 0).toLongLong());
}

void playerWindow::savePlaybackPosition() {
    if (!mSession || !mSeekable || mPositionKey.isEmpty() || mSession->presentedFrames() == 0) return;
    if (mSession->reachedEnd() || (mDuration > 0 && mSession->positionMs() >= mDuration)) {
        mSettings.remove(mPositionKey);
    } else {
        mSettings.setValue(mPositionKey + "/positionMs", mSession->positionMs());
        mSettings.setValue(mPositionKey + "/fileSize", mMediaSize);
        mSettings.setValue(mPositionKey + "/modifiedMs", mMediaModified);
        mSettings.setValue(mPositionKey + "/path", mCurrentFile);
    }
    mSettings.sync();
}

void playerWindow::showNotice(const QString &message) {
    mStatus->setText(message);
    mStatus->show();
    if (!isFullScreen()) mPanel->show();
}

void playerWindow::openSettings() {
    mSettingsDialog->show();
    mSettingsDialog->raise();
    mSettingsDialog->activateWindow();
}

void playerWindow::updateDebugOverlay() {
    if (!mShowDebug->isChecked() || !mSession || !isVisible() || isMinimized() || !mScreen->isVisible()) {
        mDebugOverlay->hide();
        return;
    }
    const QString mode = mFullSpeed->isChecked() ? tr("全速") : mSpeed->text();
    mDebugOverlay->setText(tr("解码：%1\n渲染：%2\n分辨率：%3\n位深与色彩：%4\n实时帧率：%5\n文件读取速度：%6\n播放模式：%7")
        .arg(mDecoder->currentText(), mRenderer->currentText(), mResolution->text(), mColor->text(),
             mFps->text(), mReadSpeed->text(), mode));
    mDebugOverlay->setFixedWidth(qMin(360, qMax(1, mScreen->width() - 32)));
    mDebugOverlay->adjustSize();
    mDebugOverlay->move(mScreen->mapToGlobal(QPoint(16, 16)));
    if (!mDebugOverlay->isVisible()) {
        mDebugOverlay->show();
        mDebugOverlay->raise();
    }
}

void playerWindow::revealFullscreenControls() {
    mScreen->hidePointer(false);
    mPlaybackPage->revealControls();
    mPointerIdle.restart();
}

bool playerWindow::pointerOverPlayback() const {
    const QPoint position=QCursor::pos();
    if (auto *widget=QApplication::widgetAt(position))
        return widget==this || isAncestorOf(widget);
    auto *hit=QGuiApplication::topLevelAt(position);
    while(hit) {
        if(hit==windowHandle()) return true;
        hit=hit->parent()?hit->parent():hit->transientParent();
    }
    return false;
}

void playerWindow::updateFullscreenControls() {
    const QPoint pointer = QCursor::pos();
    const bool inside = pointerOverPlayback();
    const bool dragging = mTimeline->isSliderDown() || mVolume->isSliderDown();
    const bool menuOpen = mPause->isChecked() || mSettingsDialog->isVisible() || mSpeed->menu()->isVisible() || mAspectMode->menu()->isVisible() || mSubtitleButton->menu()->isVisible();
    if (dragging || menuOpen || (inside && (!mPointerInside || pointer != mLastPointer))) {
        revealFullscreenControls();
    } else if (!inside || mPointerIdle.elapsed() >= 1000) {
        mPanel->hide();
        mScreen->hidePointer(inside);
    }
    mLastPointer = pointer;
    mPointerInside = inside;
}

void playerWindow::changeEvent(QEvent *event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::WindowStateChange && mPlayerLayout)
        updateResizeMargins();
    if (event->type() == QEvent::WindowStateChange)
        QTimer::singleShot(0, this, &playerWindow::updateDebugOverlay);
    if (event->type() == QEvent::ActivationChange && mCursorTimer.isActive())
        updateFullscreenControls();
}

void playerWindow::updateResizeMargins() {
    // Native video and transport children receive their own WM_NCHITTEST.
    // Let Windows reach the QWindowKit host along its resize edges.
    const int edge = isFullScreen() || isMaximized() ? 0 : 6;
    mPlayerLayout->setContentsMargins(edge, 0, edge, edge);
}

QString playerWindow::droppedFile(const QDropEvent *event) {
    if (!(event->possibleActions() & Qt::CopyAction)) return {};
    const auto urls = event->mimeData()->urls();
    if (urls.size() != 1 || !urls.first().isLocalFile()) return {};
    const QString path = urls.first().toLocalFile();
    return QFileInfo(path).isFile() ? path : QString();
}

void playerWindow::dragEnterEvent(QDragEnterEvent *event) {
    if (!droppedFile(event).isEmpty()) {
        event->setDropAction(Qt::CopyAction);
        event->accept();
    }
}

void playerWindow::dropEvent(QDropEvent *event) {
    const QString path = droppedFile(event);
    if (path.isEmpty()) return;
    event->setDropAction(Qt::CopyAction);
    event->accept();
    requestFile(path);
}

qint64 playerWindow::selectedTime() const {
    return qRound64(double(mTimeline->value()) / mTimeline->maximum() * mDuration);
}

void playerWindow::showTime(qint64 ms) {
    mTime->setText(timeText(ms) + QStringLiteral(" / ") + (mDuration > 0 ? timeText(mDuration) : QStringLiteral("—")));
}

void playerWindow::updatePosition(qint64 ms) {
    if (mTimeline->isSliderDown()) return;
    QSignalBlocker block(mTimeline);
    mTimeline->setValue(mDuration > 0 ? qRound(qBound(0., double(ms) / mDuration, 1.) * mTimeline->maximum()) : 0);
    showTime(ms);
}

void playerWindow::controls(bool active) {
    mDecoder->setEnabled(!active);
    mRenderer->setEnabled(!active);
    mPlay->setText(active ? tr("打开") : tr("播放"));
    mTransport->setVisible(active);
    mStop->setEnabled(active);
    mPause->setEnabled(active);
    mSpace->setEnabled(active);
    if (!active) mPause->setChecked(false);
    updateDebugOverlay();
}

void playerWindow::toggleFullscreen() {
    if (!mSession && !isFullScreen()) return;
    if (isFullScreen()) {
        mCursorTimer.stop();
        mScreen->hidePointer(false);
        if (mWasMaximized) showMaximized(); else showNormal();
        mPlaybackPage->setFullscreen(false);
        mPanel->show();
        mFullscreen->setText(tr("全屏"));
        mFullscreenSettings->hide();
        mLibrary->videoView(false);
    } else {
        mWasMaximized = isMaximized();

        // 控制栏始终属于播放页面，仅通过 Qt 布局切换显示位置。
        mPanel->hide();
        mPlaybackPage->setFullscreen(true);
        showFullScreen();
        mLibrary->videoView(true);
        mFullscreen->setText(tr("退出全屏"));
        mFullscreenSettings->show();
        mPointerInside = false;
        mPointerIdle.start();
        updateFullscreenControls();
        mCursorTimer.start();
    }
}

bool playerWindow::eventFilter(QObject *obj, QEvent *event) {
    if ((obj == this || obj == mScreen) && (event->type() == QEvent::Move || event->type() == QEvent::Resize ||
        event->type() == QEvent::Show || event->type() == QEvent::Hide))
        QTimer::singleShot(0, this, &playerWindow::updateDebugOverlay);
    if (event->type() == QEvent::MouseMove && mCursorTimer.isActive()) {
        const QPoint point = static_cast<QMouseEvent *>(event)->globalPosition().toPoint();
        if (!mPointerInside || point != mLastPointer) {
            mPointerInside = true;
            mLastPointer = point;
            revealFullscreenControls();
        }
    }
    // The native child window receives drag events over the rendered frame.
    if (event->type() == QEvent::DragEnter) {
        dragEnterEvent(static_cast<QDragEnterEvent *>(event));
        return event->isAccepted();
    }
    if (event->type() == QEvent::DragMove) {
        auto *move = static_cast<QDragMoveEvent *>(event);
        if (!droppedFile(move).isEmpty()) {
            move->setDropAction(Qt::CopyAction);
            move->accept();
            return true;
        }
    }
    if (event->type() == QEvent::Drop) {
        dropEvent(static_cast<QDropEvent *>(event));
        return event->isAccepted();
    }
    if (event->type() == QEvent::MouseButtonDblClick &&
        static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton) {
        toggleFullscreen();
        return true;
    }
    return QWidget::eventFilter(obj, event);
}

void playerWindow::start(const QString &file) {
    mCurrentFile = file;
    mSettings.setValue("video/lastPath", file);
    mSettings.setValue("video/inputPath", file);
    mPath->setText(file);
    mStatus->hide();
    if (!isFullScreen()) mPanel->show();
    mLibrary->selectFile(file, isFullScreen());
    mDuration = 0;
    mSeekable = false;
    const qint64 startPosition = loadPlaybackPosition(file);
    mSubtitleKey="subtitleSelections/"+mPositionKey.mid(QString("playbackPositions/").size());
    mSubtitleChannel=std::make_shared<subtitleChannel>();
    if (mSettings.value(mSubtitleKey+"/fileSize",-1).toLongLong()==mMediaSize &&
        mSettings.value(mSubtitleKey+"/modifiedMs",-1).toLongLong()==mMediaModified)
        mSubtitleChannel->select(mSettings.value(mSubtitleKey+"/stream",-2).toInt());
    updatePosition(0);
    auto backend = static_cast<decoderBackend>(mDecoder->currentData().toInt());
    auto *surface = mScreen->open(backend == decoderBackend::cuda);
    surface->installEventFilter(this);
    mSession = new playbackSession(file, backend, surface, mFullSpeed->isChecked(), startPosition);
    mSession->setSubtitleChannel(mSubtitleChannel);
    connect(mSession,&playbackSession::subtitlesReady,this,&playerWindow::setupSubtitleTracks);
    connect(mSession,&playbackSession::subtitlesUnavailable,this,&playerWindow::showNotice);
    mSession->setVolume(mVolume->value());
    mSession->setPlaybackRate(mPlaybackRate);
    connect(mSession, &playbackSession::audioUnavailable, this, [this](const QString &reason) {
        mVolume->setToolTip(reason);
        mVolume->setEnabled(false);
        mVolume->setAccessibleDescription(reason);
        showNotice(tr("音频不可用，视频将静音播放。"));
    });
    connect(mSession, &playbackSession::timelineReady, this, [this](qint64 duration, bool seekable) {
        mDuration = duration;
        mSeekable = seekable;
        mTimeline->setEnabled(seekable);
        if (duration > 0) {
            mTimeline->setSingleStep(qMax(1, qRound(1000.0 / duration * mTimeline->maximum())));
            mTimeline->setPageStep(qMax(1, qRound(10000.0 / duration * mTimeline->maximum())));
        }
        updatePosition(0);
    });
    connect(mSession, &playbackSession::seekFailed, this, &playerWindow::showNotice);
    connect(mSession, &playbackSession::picture, this, [this, first = true](int w, int h, double ratio, const QString &sourceColor) mutable {
        mScreen->setAspect(ratio);
        mResolution->setText(tr("%1 × %2").arg(w).arg(h));
        mColor->setText(sourceColor);
        updateDebugOverlay();
        if (first) {
            mLibrary->played(mCurrentFile);
            first = false;
        }
    });
    connect(mSession, &playbackSession::result, this, &playerWindow::showNotice);
    connect(mSession, &QThread::finished, this, [this] {
        mFpsTimer.stop();
        mFps->setText(tr("— FPS"));
        mReadSpeed->setText(tr("—"));
        mResolution->setText(tr("—"));
        mColor->setText(tr("—"));
        mSession->wait();
        mSubtitleTimer.stop();
        delete mSubtitleOverlay; mSubtitleOverlay=nullptr;
        mSubtitleChannel.reset();
        { QSignalBlocker blocker(mSubtitleChoice); mSubtitleChoice->clear(); mSubtitleChoice->addItem(tr("无内封字幕"),-1); }
        mSubtitleChoice->setEnabled(false); mSubtitleButton->setEnabled(false); mSubtitleButton->menu()->clear();
        mPositionSaveTimer.stop();
        savePlaybackPosition();
        mTimeline->setEnabled(false);
        {
            QSignalBlocker block(mTimeline);
            mTimeline->setSliderDown(false);
        }
        updatePosition(mSession->positionMs());
        mSession->deleteLater();
        mSession = nullptr;
        mScreen->clear();
        mVolume->setEnabled(true);
        mVolume->setToolTip(tr("音量"));
        mVolume->setAccessibleDescription({});
        mPause->setChecked(false);
        if (!mClosing && !mNextFile.isEmpty()) {
            QString next;
            next.swap(mNextFile);
            requestFile(next);
            if (mSession) return;
        }
        if (isFullScreen()) toggleFullscreen();
        mLibrary->finishVideo();
        controls(false);
        if (mClosing) close();
    });
    controls(true);
    mPreviousFrames = mPreviousBytes = 0;
    mFpsClock.start();
    mFpsTimer.start();
    mPositionSaveTimer.start();
    updateDebugOverlay();
    mSession->start();
}

void playerWindow::closeEvent(QCloseEvent *event) {
    mSettings.setValue("video/inputPath", mPath->text().trimmed());
    savePlaybackPosition();
    mSettings.sync();
    if (mSession) {
        mClosing = true;
        mSession->stop();
        event->ignore();
    } else event->accept();
}

void playerWindow::setupSettings() {
    connect(mPath,&QLineEdit::editingFinished,this,[this]{mSettings.setValue("video/inputPath",mPath->text().trimmed());});
    connect(mShowDebug,&QCheckBox::toggled,this,[this](bool enabled){mSettings.setValue("ui/showPlaybackDebug",enabled);updateDebugOverlay();});
    connect(mSubtitleChoice,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int index){if(index>=0)selectSubtitle(mSubtitleChoice->itemData(index).toInt());});
}

playerWindow::playerWindow()
    : mPlaybackPage(new playbackPage),
      mSettingsView(new playbackSettings(mSettings,this)),
      mScreen(mPlaybackPage->screen()),
      mPath(mSettingsView->path()),
      mDecoder(mSettingsView->decoder()),
      mRenderer(mSettingsView->renderer()),
      mFullSpeed(mSettingsView->fullSpeed()),
      mShowDebug(mSettingsView->showDebug()),
      mDebugOverlay(new debugOverlay(this)),
      mSpeed(mPlaybackPage->widgets().speed),
      mFps(mSettingsView->frameRate()),
      mReadSpeed(mSettingsView->readSpeed()),
      mResolution(mSettingsView->resolution()),
      mColor(mSettingsView->color()),
      mTimeline(mPlaybackPage->widgets().timeline),
      mTime(mPlaybackPage->widgets().time),
      mPlay(mSettingsView->openButton()),
      mStop(mPlaybackPage->widgets().stop),
      mPause(mPlaybackPage->widgets().pause),
      mFullscreen(mPlaybackPage->widgets().fullscreen),
      mFullscreenSettings(mPlaybackPage->widgets().settings),
      mAspectMode(mPlaybackPage->widgets().aspect),
      mVolume(mPlaybackPage->widgets().volume),
      mPanel(mPlaybackPage->widgets().panel),
      mTransport(mPlaybackPage->widgets().transport),
      mStatus(mPlaybackPage->widgets().status),
      mSettingsDialog(mSettingsView) {
    mSubtitleChoice=mSettingsView->subtitleChoice();
    mSubtitleButton=mPlaybackPage->widgets().subtitles;
    setWindowTitle("WYPlayer");
    setAcceptDrops(true);
    installEventFilter(this);
    mPath->setAcceptDrops(false);
    mPath->setObjectName("videoPath");
    mDecoder->setObjectName("decoderBackend");
    mRenderer->setObjectName("videoRenderer");
    mFullSpeed->setObjectName("fullSpeedPlayback");
    mSpeed->setObjectName("playbackRate");
    mVolume->setObjectName("playbackVolume");
    mTimeline->setObjectName("playbackTimeline");
    mTime->setObjectName("playbackTime");
    mAspectMode->setObjectName("videoAspect");
    mPositionSaveTimer.setInterval(5000);
    connect(&mPositionSaveTimer, &QTimer::timeout, this, &playerWindow::savePlaybackPosition);
    mPlayerLayout = new QVBoxLayout(this);
    updateResizeMargins();
    mPlayerLayout->setSpacing(0);
    mLibrary = new mediaLibrary(mPlaybackPage, mSettings);
    mPlayerLayout->addWidget(mLibrary, 1);
    setupSettings();
    mSubtitleTimer.setInterval(40);
    connect(&mSubtitleTimer,&QTimer::timeout,this,&playerWindow::updateSubtitleOverlay);
    mScreen->setMouseTracking(true);
    mScreen->installEventFilter(this);
    // Both the native video window and Qt controls share the desktop cursor.
    mCursorTimer.setInterval(80);
    connect(&mCursorTimer, &QTimer::timeout, this, &playerWindow::updateFullscreenControls);

    mPause->setObjectName("transport");
    mSpeed->setToolTip(tr("播放速度"));
    mSpeed->setAccessibleName(tr("播放速度"));
    auto *speeds = new QMenu(mSpeed);
    auto *choices = new QActionGroup(speeds);
    for (double rate : {2.0, 1.5, 1.25, 1.0, 0.75, 0.5}) {
        QString text = QString::number(rate, 'f', rate == 0.75 || rate == 1.25 ? 2 : 1) + "x";
        auto *choice = speeds->addAction(text);
        choices->addAction(choice);
        choice->setData(rate);
        choice->setCheckable(true);
        choice->setChecked(rate == mPlaybackRate);
        connect(choice, &QAction::triggered, this, [this, rate, text] {
            mPlaybackRate = rate;
            mSettings.setValue("playback/rate", rate);
            mSpeed->setText(text);
            if (mSession) mSession->setPlaybackRate(rate);
            updateDebugOverlay();
        });
    }
    mSpeed->setMenu(speeds);
    mAspectMode->setToolTip(tr("保持视频原始比例，或拉伸画面以铺满播放区域"));
    mAspectMode->setAccessibleName(tr("画面比例"));
    auto *aspectMenu = new QMenu(mAspectMode);
    auto *aspectChoices = new QActionGroup(aspectMenu);
    auto *keepAspect = aspectMenu->addAction(tr("保持宽高比"));
    auto *fillScreen = aspectMenu->addAction(tr("铺满屏幕"));
    for (auto *action : {keepAspect, fillScreen}) {
        aspectChoices->addAction(action);
        action->setCheckable(true);
    }
    keepAspect->setChecked(true);
    keepAspect->setData(false);
    fillScreen->setData(true);
    connect(aspectChoices, &QActionGroup::triggered, this, [this, fillScreen](QAction *action) {
        mScreen->setFillVideoArea(action == fillScreen);
        mSettings.setValue("playback/fillVideoArea", action == fillScreen);
        mAspectMode->setText(action->text());
        if (isFullScreen()) revealFullscreenControls();
    });
    mAspectMode->setMenu(aspectMenu);
    mFullscreenSettings->hide();
    connect(mFullscreenSettings, &QPushButton::clicked, this, &playerWindow::openSettings);
    mPause->setCheckable(true);
    mPause->setToolTip(tr("暂停 / 继续（空格）"));
    connect(mPause, &QPushButton::toggled, this, [this](bool checked) {
        mPause->setText(checked ? tr("继续") : tr("暂停"));
        if (mSession) mSession->setPaused(checked);
    });
    connect(mFullscreen, &QPushButton::clicked, this, &playerWindow::toggleFullscreen);
    new QShortcut(QKeySequence(Qt::Key_F11), this, [this]{ toggleFullscreen(); });
    new QShortcut(QKeySequence(Qt::Key_Escape), this, [this]{ if (isFullScreen()) toggleFullscreen(); });
    mSpace = new QShortcut(QKeySequence(Qt::Key_Space), this, [this]{ mPause->click(); });
    showTime(0);
    connect(mTimeline, &QSlider::sliderPressed, this, [this] {
        if (mSession) mSession->setScrubbing(true);
    });
    connect(mTimeline, &QSlider::valueChanged, this, [this] {
        showTime(selectedTime());
        if (mSession && !mTimeline->isSliderDown()) mSession->seekTo(selectedTime());
    });
    connect(mTimeline, &QSlider::sliderReleased, this, [this] {
        if (!mSession) return;
        mSession->seekTo(selectedTime());
        mSession->setScrubbing(false);
    });
    mVolume->setAccessibleName(tr("音量"));
    mVolume->setToolTip(tr("音量"));
    mVolume->setRange(0,100);
    mVolume->setValue(100);
    mVolume->setMaximumWidth(90);
    connect(mVolume, &QSlider::valueChanged, this, [this](int value){
        mSettings.setValue("playback/volume", value);
        if (mSession) mSession->setVolume(value);
    });
    mStatus->setTextFormat(Qt::PlainText);
    mStatus->setObjectName("status");
    mStatus->hide();
    mFpsTimer.setInterval(125);
    connect(&mFpsTimer, &QTimer::timeout, this, [this] {
        updatePosition(mSession->positionMs());
        if (mFpsClock.elapsed() < 500) return;
        const auto frames = mSession->presentedFrames();
        const auto bytes = mSession->bytesRead();
        const auto ms = mFpsClock.restart();
        mFps->setText(tr("%1 FPS").arg((frames - mPreviousFrames) * 1000.0 / ms, 0, 'f', 1));
        const double kbps = double(bytes - mPreviousBytes) / ms; // decimal kB/s
        mReadSpeed->setText(kbps >= 1000 ? tr("%1 MB/s").arg(kbps / 1000, 0, 'f', 2)
                                         : tr("%1 kB/s").arg(kbps, 0, 'f', 1));
        mPreviousFrames = frames;
        mPreviousBytes = bytes;
        updateDebugOverlay();
    });
    connect(mFullSpeed, &QCheckBox::toggled, this, [this](bool enabled) {
        mSettings.setValue("playback/fullSpeed", enabled);
        mSpeed->setDisabled(enabled);
        if (mSession) mSession->setFullSpeed(enabled);
        updateDebugOverlay();
    });
    mDecoder->addItem("D3D11VA", int(decoderBackend::d3d11));
    mDecoder->addItem("DXVA2", int(decoderBackend::dxva2));
    mDecoder->addItem("CUDA", int(decoderBackend::cuda));
    mDecoder->addItem("D3D12VA", int(decoderBackend::d3d12));
    mDecoder->addItem(tr("软件解码"), int(decoderBackend::software));
    mRenderer->addItems({"Direct3D 11", "Direct3D 9", "OpenGL", "Direct3D 12"});
    mRenderer->addItem(tr("Direct3D 11 · 软件帧渲染"));
    connect(mDecoder, qOverload<int>(&QComboBox::currentIndexChanged), mRenderer, &QComboBox::setCurrentIndex);
    connect(mRenderer, qOverload<int>(&QComboBox::currentIndexChanged), mDecoder, &QComboBox::setCurrentIndex);
    connect(mDecoder, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] {
        mSettings.setValue("playback/decoderBackend", mDecoder->currentData());
    });
    auto browseFiles = [this] {
        const QFileInfo current(mPath->text().trimmed());
        const QFileInfo last(mSettings.value("video/lastPath").toString());
        const QString directory = current.isDir() ? current.absoluteFilePath()
            : current.isFile() ? current.absolutePath() : last.absolutePath();
        const QString file = QFileDialog::getOpenFileName(this, tr("打开视频"), directory,
            tr("视频文件 (*.mp4 *.mkv *.mov *.avi *.ts *.m2ts *.webm *.flv);;所有文件 (*)"));
        requestFile(file);
    };
    new QShortcut(QKeySequence::Open, this, browseFiles);
    connect(mLibrary, &mediaLibrary::browseFiles, this, browseFiles);
    connect(mLibrary, &mediaLibrary::playFile, this, &playerWindow::requestFile);
    connect(mLibrary, &mediaLibrary::settingsRequested, this, &playerWindow::openSettings);
    new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Comma), this, [this]{ openSettings(); });
    auto openPath = [this] { requestFile(mPath->text().trimmed()); };
    connect(mPlay, &QPushButton::clicked, this, openPath);
    connect(mPath, &QLineEdit::returnPressed, this, openPath);
    connect(mStop, &QPushButton::clicked, this, [this] {
        mNextFile.clear();
        mSession->stop();
        mStop->setEnabled(false);
        showNotice(tr("正在停止…"));
    });
    restorePreferences();
    controls(false);
    mPanel->hide();
    mLibrary->applyTheme();

    // Place the whole decorated window inside a single monitor's work area.
    QScreen *target = QGuiApplication::screenAt(QCursor::pos());
    if (!target) target = QGuiApplication::primaryScreen();
    setScreen(target);
    installPlayerWindowFrame(this,mLibrary->titleBar());
    ensurePolished();
    create();
    // Leave room for Windows' invisible resize borders and fractional DPI rounding.
    const QRect area = target->availableGeometry().marginsRemoved(QMargins(12, 12, 12, 12));
    const QMargins margins = windowHandle()->frameMargins();
    const QSize frame(margins.left() + margins.right(), margins.top() + margins.bottom());
    resize(QSize(1180, 740).boundedTo(area.size() - frame));
    const QSize space = area.size() - (size() + frame);
    move(area.topLeft() + QPoint(qMax(0, space.width()) / 2, qMax(0, space.height()) / 2));
}

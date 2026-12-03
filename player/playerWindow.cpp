#include "playerWindow.h"
#include "playback.h"
#include "library.h"
#include "timelineSlider.h"
#include "videoScreen.h"
#include "debugOverlay.h"
#include <QtWidgets>

static QString timeText(qint64 ms) {
    const qint64 s = ms / 1000;
    return QStringLiteral("%1:%2:%3").arg(s / 3600).arg(s / 60 % 60, 2, 10, QChar('0')).arg(s % 60, 2, 10, QChar('0'));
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

void playerWindow::positionFullscreenPanel() {
    const int barHeight = mPanel->sizeHint().height();
    mPanel->setGeometry(0, height() - barHeight, width(), barHeight);
}

void playerWindow::revealFullscreenControls() {
    mScreen->hidePointer(false);
    positionFullscreenPanel();
    if (!mPanel->isVisible()) mPanel->show();
    mPanel->raise();
    // A native video child can be restacked independently of Qt's widget order.
    const HWND panel = reinterpret_cast<HWND>(mPanel->winId());
    if (GetWindow(panel, GW_HWNDPREV))
        SetWindowPos(panel, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    mPointerIdle.restart();
}

bool playerWindow::pointerOverPlayback() const {
    POINT point;
    if (!GetCursorPos(&point)) return false;
    const HWND hit = WindowFromPoint(point);
    const HWND player = reinterpret_cast<HWND>(winId());
    return hit == player || IsChild(player, hit);
}

void playerWindow::updateFullscreenControls() {
    const QPoint pointer = QCursor::pos();
    const bool inside = pointerOverPlayback();
    const bool dragging = mTimeline->isSliderDown() || mVolume->isSliderDown();
    const bool menuOpen = mSpeed->menu()->isVisible() || mAspectMode->menu()->isVisible();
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
        mScreen->setFullscreenVideo(false);
        mPlayerLayout->addWidget(mPanel, 1, 0);
        mPanel->show();
        mFullscreen->setText(tr("全屏"));
        mFullscreenSettings->hide();
        mLibrary->videoView(false);
    } else {
        mWasMaximized = isMaximized();
        mPlayerLayout->removeWidget(mPanel);
        // Keep the transport HWND in the same native window hierarchy as the video.
        mPanel->hide();
        mScreen->setFullscreenVideo(true);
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
    mPath->setText(file);
    mStatus->hide();
    if (!isFullScreen()) mPanel->show();
    mLibrary->selectFile(file, isFullScreen());
    mDuration = 0;
    updatePosition(0);
    auto backend = static_cast<decoderBackend>(mDecoder->currentData().toInt());
    auto *surface = mScreen->open(backend == decoderBackend::cuda);
    surface->installEventFilter(this);
    mSession = new playbackSession(file, backend, surface, mFullSpeed->isChecked());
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
    updateDebugOverlay();
    mSession->start();
}

void playerWindow::closeEvent(QCloseEvent *event) {
    if (mSession) {
        mClosing = true;
        mSession->stop();
        event->ignore();
    } else event->accept();
}

void playerWindow::setupSettings() {
    mSettingsDialog->setWindowTitle(tr("播放设置"));
    mSettingsDialog->setObjectName("playbackSettings");
    mSettingsDialog->resize(510, 370);
    auto *layout = new QVBoxLayout(mSettingsDialog);
    layout->setContentsMargins(20, 16, 20, 16);
    layout->setSpacing(14);

    auto *playback = new QGroupBox(tr("播放选项"));
    auto *options = new QFormLayout(playback);
    auto *files = new QHBoxLayout;
    mPath->setPlaceholderText(tr("输入本地视频路径"));
    mPath->setText(mSettings.value("video/lastPath").toString());
    files->addWidget(mPath, 1);
    mPlay->setAutoDefault(false);
    files->addWidget(mPlay);
    options->addRow(tr("视频路径"), files);
    options->addRow(tr("硬件解码"), mDecoder);
    options->addRow(tr("渲染方式"), mRenderer);
    mFullSpeed->setToolTip(tr("全速播放时关闭声音，取消勾选恢复原速和音频。"));
    options->addRow(QString(), mFullSpeed);
    mShowDebug->setObjectName("showPlaybackDebug");
    mShowDebug->setToolTip(tr("在视频左上角显示解码、渲染、分辨率、位深色彩、实时帧率和文件读取速度。"));
    mShowDebug->setChecked(mSettings.value("ui/showPlaybackDebug", false).toBool());
    connect(mShowDebug, &QCheckBox::toggled, this, [this](bool enabled) {
        mSettings.setValue("ui/showPlaybackDebug", enabled);
        updateDebugOverlay();
    });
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
    connect(buttons, &QDialogButtonBox::rejected, mSettingsDialog, &QDialog::reject);
    layout->addWidget(buttons);
}

playerWindow::playerWindow()
    : mScreen(new videoScreen),
      mPath(new QLineEdit),
      mDecoder(new QComboBox),
      mRenderer(new QComboBox),
      mFullSpeed(new QCheckBox(tr("全速播放"))),
      mShowDebug(new QCheckBox(tr("显示播放调试信息"))),
      mDebugOverlay(new debugOverlay(this)),
      mSpeed(new QPushButton("1.0x")),
      mFps(new QLabel(tr("— FPS"))),
      mReadSpeed(new QLabel(tr("—"))),
      mResolution(new QLabel),
      mColor(new QLabel),
      mTimeline(new timelineSlider),
      mTime(new QLabel),
      mPlay(new QPushButton(tr("播放"))),
      mStop(new QPushButton(tr("停止"))),
      mPause(new QPushButton(tr("暂停"))),
      mFullscreen(new QPushButton(tr("全屏"))),
      mFullscreenSettings(new QPushButton(tr("设置"))),
      mAspectMode(new QPushButton(tr("保持宽高比"))),
      mVolume(new QSlider(Qt::Horizontal)),
      mPanel(new QWidget),
      mTransport(new QWidget),
      mStatus(new QLabel(tr("请选择视频文件"))),
      mSettingsDialog(new QDialog(this)) {
    setWindowTitle("WYPlayer");
    setAcceptDrops(true);
    installEventFilter(this);
    mPath->setAcceptDrops(false);
    mPlayerLayout = new QGridLayout(this);
    updateResizeMargins();
    mPlayerLayout->setSpacing(0);
    mPlayerLayout->setRowStretch(0, 1);
    mLibrary = new mediaLibrary(mScreen, mSettings);
    mPlayerLayout->addWidget(mLibrary, 0, 0);
    setupSettings();
    mPanel->setObjectName("dock");
    mPlayerLayout->addWidget(mPanel, 1, 0);
    mPanel->setAttribute(Qt::WA_NativeWindow);
    auto *panelLayout = new QVBoxLayout(mPanel);
    panelLayout->setContentsMargins(18,8,18,6);
    mScreen->setMouseTracking(true);
    mScreen->installEventFilter(this);
    // Both the native video window and Qt controls share the desktop cursor.
    mCursorTimer.setInterval(80);
    connect(&mCursorTimer, &QTimer::timeout, this, &playerWindow::updateFullscreenControls);
    auto *progress = new QHBoxLayout(mTransport);
    progress->setContentsMargins(0, 0, 0, 0);
    mPause->setObjectName("transport");
    progress->addWidget(mPause);
    progress->addWidget(mTimeline, 1);
    progress->addWidget(mTime);
    mSpeed->setToolTip(tr("播放速度"));
    mSpeed->setAccessibleName(tr("播放速度"));
    auto *speeds = new QMenu(mSpeed);
    auto *choices = new QActionGroup(speeds);
    for (double rate : {2.0, 1.5, 1.25, 1.0, 0.75, 0.5}) {
        QString text = QString::number(rate, 'f', rate == 0.75 || rate == 1.25 ? 2 : 1) + "x";
        auto *choice = speeds->addAction(text);
        choices->addAction(choice);
        choice->setCheckable(true);
        choice->setChecked(rate == mPlaybackRate);
        connect(choice, &QAction::triggered, this, [this, rate, text] {
            mPlaybackRate = rate;
            mSpeed->setText(text);
            if (mSession) mSession->setPlaybackRate(rate);
            updateDebugOverlay();
        });
    }
    mSpeed->setMenu(speeds);
    progress->addWidget(mSpeed);
    progress->addWidget(new QLabel(tr("音量")));progress->addWidget(mVolume);
    progress->addWidget(mStop);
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
    connect(aspectChoices, &QActionGroup::triggered, this, [this, fillScreen](QAction *action) {
        mScreen->setFillVideoArea(action == fillScreen);
        mAspectMode->setText(action->text());
        if (isFullScreen()) revealFullscreenControls();
    });
    mAspectMode->setMenu(aspectMenu);
    progress->addWidget(mAspectMode);
    progress->addWidget(mFullscreenSettings);
    mFullscreenSettings->hide();
    connect(mFullscreenSettings, &QPushButton::clicked, this, &playerWindow::openSettings);
    progress->addWidget(mFullscreen);
    panelLayout->addWidget(mTransport);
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
    connect(mVolume, &QSlider::valueChanged, this, [this](int value){ if (mSession) mSession->setVolume(value); });
    mStatus->setTextFormat(Qt::PlainText);
    mStatus->setObjectName("status");
    mStatus->hide();
    panelLayout->addWidget(mStatus);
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
        mSpeed->setDisabled(enabled);
        if (mSession) mSession->setFullSpeed(enabled);
        updateDebugOverlay();
    });
    mDecoder->addItem("D3D11VA", int(decoderBackend::d3d11));
    mDecoder->addItem("DXVA2", int(decoderBackend::dxva2));
    mDecoder->addItem("CUDA", int(decoderBackend::cuda));
    mDecoder->addItem("D3D12VA", int(decoderBackend::d3d12));
    mRenderer->addItems({"Direct3D 11", "Direct3D 9", "OpenGL", "Direct3D 12"});
    connect(mDecoder, qOverload<int>(&QComboBox::currentIndexChanged), mRenderer, &QComboBox::setCurrentIndex);
    connect(mRenderer, qOverload<int>(&QComboBox::currentIndexChanged), mDecoder, &QComboBox::setCurrentIndex);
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
    controls(false);
    mPanel->hide();
    mLibrary->applyTheme();

    // Place the whole decorated window inside a single monitor's work area.
    QScreen *target = QGuiApplication::screenAt(QCursor::pos());
    if (!target) target = QGuiApplication::primaryScreen();
    setScreen(target);
    mLibrary->installWindowFrame();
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

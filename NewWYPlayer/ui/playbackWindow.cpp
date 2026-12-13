#include "playbackWindow.h"
#include "playbackSettingsDialog.h"
#include "playerTheme.h"
#include "ui_playbackWindow.h"
#include "videoFileSelection.h"

#include "playbackSession.h"
#include "playerError.h"
#include <QCryptographicHash>
#include <QDropEvent>
#include <QFileDialog>

playbackWindow::playbackWindow(const QString &path)
    : mFilePath(path), mUi(new Ui::playbackWindow) {
    mUi->setupUi(this);
    mResizeMargins = mUi->rootLayout->contentsMargins();
    setAttribute(Qt::WA_StyledBackground);
    setAttribute(Qt::WA_QuitOnClose, false);
    setAcceptDrops(true);
    mUi->titleBar->attachToWindow(this);
    mUi->titleBar->setCurrentFile(mFilePath);
    mUi->playback->restorePreferences(mSettings);
    applyPlayerTheme(this);
    const auto backend = static_cast<decoderBackend>(mSettings.value("playback/decoderBackend", int(decoderBackend::dxva2)).toInt());
    if (backend != decoderBackend::dxva2 && backend != decoderBackend::d3d11va)
        throw playerError(QStringLiteral("请在设置中选择 D3D11VA 或 DXVA2"));
    mPositionKey = "playbackPositions/" + QString::fromLatin1(QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha256).toHex());
    mCore.reset(new playbackSession(path, backend,
        mSettings.value("playback/fullSpeed", false).toBool(), mSettings.value(mPositionKey, 0).toLongLong()));
    mCore->setVolume(mSettings.value("playback/volume", 70).toInt());
    mCore->setPlaybackRate(mSettings.value("playback/speed", 1.0).toDouble());
    mUi->playback->bindSession(*mCore);
    connect(mCore.get(), &playbackSession::startedPlayback, this, &playbackWindow::playbackStarted);
    connect(mCore.get(), &playbackSession::timelineReady, this, [this](qint64, bool seekable) { mSeekable = seekable; });
    connect(mCore.get(), &playbackSession::result, this, [this](const QString &message) {
        if (!mClosing) emit playbackEnded(message);
    });
    connect(mCore.get(), &QThread::finished, this, [this] {
        if (mClosing) emit shutdownReady();
    }, Qt::QueuedConnection);
    connect(&mProgressTimer, &QTimer::timeout, this, &playbackWindow::sampleProgress);
    QTimer::singleShot(0, this, [this] {
        if (mClosing) return;
        mSampleClock.start();
        mProgressTimer.start(250);
    });

    connect(mUi->titleBar, &titleBarWidget::backRequested, this, &playbackWindow::backRequested);
    connect(mUi->playback, &playbackPageWidget::fullscreenRequested, this, &playbackWindow::toggleFullscreen);
    connect(mUi->actionOpen, &QAction::triggered, this, &playbackWindow::browseFiles);
    connect(mUi->actionSettings, &QAction::triggered, this, &playbackWindow::showSettings);
    connect(mUi->actionFullscreen, &QAction::triggered, this, &playbackWindow::toggleFullscreen);
    connect(mUi->actionExitFullscreen, &QAction::triggered, this, [this] {
        if (isFullScreen())
            toggleFullscreen();
    });
    connect(mUi->actionPause, &QAction::triggered, mUi->playback, &playbackPageWidget::togglePause);
}

playbackWindow::~playbackWindow() = default;

const QString &playbackWindow::filePath() const {
    return mFilePath;
}

void playbackWindow::setNotice(const QString &message) {
    mUi->playback->setNotice(message);
}

void playbackWindow::beginShutdown() {
    if (mClosing)
        return;
    mClosing = true;
    hide();
    if (mFileDialog)
        mFileDialog->reject();
    if (mSettingsDialog)
        mSettingsDialog->close();
    mUi->playback->stopInteraction();
    setEnabled(false);

    mProgressTimer.stop();
    savePosition();
    const bool running = mCore->isRunning();
    mCore->stop();
    if (!running) emit shutdownReady();
}

void playbackWindow::closeEvent(QCloseEvent *event) {
    QWidget::closeEvent(event);
    if (!mClosing)
        emit closeRequested();
}

void playbackWindow::changeEvent(QEvent *event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::WindowStateChange) {
        // 普通窗口的边缘留给 QWindowKit 命中。
        mUi->rootLayout->setContentsMargins(isFullScreen() || isMaximized() ? QMargins() : mResizeMargins);
        mUi->titleBar->setVisible(!isFullScreen());
        mUi->playback->setFullscreen(isFullScreen());
    }
}

void playbackWindow::dragEnterEvent(QDragEnterEvent *event) {
    if (videoFileSelection::droppedPath(*event).isEmpty())
        return;
    event->setDropAction(Qt::CopyAction);
    event->accept();
}

void playbackWindow::dropEvent(QDropEvent *event) {
    const auto path = videoFileSelection::droppedPath(*event);
    if (!path.isEmpty()) {
        event->setDropAction(Qt::CopyAction);
        event->accept();
        emit fileRequested(path);
    }
}

void playbackWindow::browseFiles() {
    if (mClosing || mFileDialog)
        return;
    mFileDialog = videoFileSelection::createDialog(this, mFilePath);
    connect(mFileDialog.data(), &QFileDialog::fileSelected, this, &playbackWindow::fileRequested);
    mFileDialog->open();
}

void playbackWindow::showSettings() {
    if (!mSettingsDialog) {
        mSettingsDialog.reset(new playbackSettingsDialog(mSettings, this));
        connect(mSettingsDialog.get(), &QDialog::finished, this, [this] { mUi->playback->setSettingsVisible(false); });
    }
    mUi->playback->setSettingsVisible(true);
    mSettingsDialog->show();
    mSettingsDialog->raise();
    mSettingsDialog->activateWindow();
}

void playbackWindow::toggleFullscreen() {
    setWindowState(windowState() ^ Qt::WindowFullScreen);
}

void playbackWindow::sampleProgress() {
    const auto frames = mCore->presentedFrames();
    const auto bytes = mCore->bytesRead();
    const auto elapsed = qMax<qint64>(1, mSampleClock.restart());
    mUi->playback->updateProgress(mCore->positionMs(), (frames - mLastFrames) * 1000.0 / elapsed,
                                  (bytes - mLastBytes) * 1000.0 / elapsed / 1048576.0);
    mLastFrames = frames;
    mLastBytes = bytes;
}

void playbackWindow::savePosition() {
    if (!mSeekable || !mCore->presentedFrames()) return;
    if (mCore->reachedEnd()) mSettings.remove(mPositionKey);
    else mSettings.setValue(mPositionKey, mCore->positionMs());
}

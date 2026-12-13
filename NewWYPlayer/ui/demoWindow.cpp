#include "demoWindow.h"
#include "playbackSessionManager.h"
#include "playbackSettingsDialog.h"
#include "playbackWindow.h"
#include "playerTheme.h"
#include "ui_demoWindow.h"
#include "videoFileSelection.h"

#include <QDir>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <exception>

namespace {
constexpr qsizetype recentFilesLimit = 60;
}

demoWindow::demoWindow(playbackSessionManager &sessions, QWidget *parent)
    : QWidget(parent), mSessions(sessions), mUi(new Ui::demoWindow),
      mRecentFiles(mSettings.value("library/recent").toStringList().mid(0, recentFilesLimit)),
      mLastFile(mSettings.value("video/lastPath").toString()) {
    mUi->setupUi(this);
    setAttribute(Qt::WA_StyledBackground);
    setAcceptDrops(true);
    mUi->titleBar->attachToWindow(this);
    mSettingsDialog.reset(new playbackSettingsDialog(mSettings, this));

    connect(mUi->home, &homePageWidget::browseRequested, this, &demoWindow::browseFiles);
    connect(mUi->home, &homePageWidget::fileRequested, this, &demoWindow::openFile);
    connect(mUi->home, &homePageWidget::settingsRequested, this, &demoWindow::showSettings);
    connect(mUi->actionOpen, &QAction::triggered, this, &demoWindow::browseFiles);
    connect(mUi->actionSettings, &QAction::triggered, this, &demoWindow::showSettings);
    connect(&mSessions, &playbackSessionManager::backRequested, this, &demoWindow::showHome);
    connect(&mSessions, &playbackSessionManager::fileRequested, this, &demoWindow::openFile);
    connect(&mSessions, &playbackSessionManager::shutdownStarted, this, [this] {
        if (mFileDialog)
            mFileDialog->reject();
        mSettingsDialog->close();
        hide();
    });
    applyPlayerTheme(this);
    refreshRecentFiles();
}

demoWindow::~demoWindow() = default;

bool demoWindow::openFile(const QString &path) {
    if (path.isEmpty() || mSessions.isShuttingDown())
        return false;
    const QFileInfo file(path);

    const auto absolutePath = QDir::cleanPath(file.absoluteFilePath());
#ifdef Q_OS_WIN
    constexpr auto pathComparison = Qt::CaseInsensitive;
#else
    constexpr auto pathComparison = Qt::CaseSensitive;
#endif
    auto *current = mSessions.activeWindow();
    if (current && absolutePath.compare(current->filePath(), pathComparison) == 0) {
        current->setNotice({});
        return true;
    }

    const QWidget *source = current ? static_cast<QWidget *>(current) : this;
    const auto normalGeometry = source->normalGeometry().isValid() ? source->normalGeometry() : source->geometry();
    const auto state = source->windowState() & (Qt::WindowMaximized | Qt::WindowFullScreen);
    playbackWindow *player = nullptr;
    try {
        player = mSessions.open(absolutePath);
    } catch (const std::exception &error) {
        showPlaybackError(absolutePath, QString::fromUtf8(error.what()));
        return false;
    }

    if (!player)
        return false;

    connect(player, &playbackWindow::playbackEnded, this, [this, player, absolutePath](const QString &message, bool failed) {
        if (mSessions.activeWindow() != player) return;
        showHome();
        if (failed) showPlaybackError(absolutePath, message);
        else showNotice(message);
    }, Qt::QueuedConnection);
    connect(player, &playbackWindow::playbackStarted, this, [this, player, absolutePath] {
        if (mSessions.activeWindow() != player) return;
        mLastFile = absolutePath;
        mRecentFiles.removeIf([&](const QString &recent) { return recent.compare(absolutePath, pathComparison) == 0; });
        mRecentFiles.prepend(absolutePath);
        mRecentFiles = mRecentFiles.mid(0, recentFilesLimit);
        mSettings.setValue("video/lastPath", absolutePath);
        mSettings.setValue("library/recent", mRecentFiles);
        refreshRecentFiles();
    });

    if (mFileDialog && mFileDialog->isVisible())
        mFileDialog->reject();
    mSettingsDialog->close();
    mUi->home->setNotice({});
    player->setGeometry(normalGeometry);
    player->setWindowState(state);
    player->show();
    player->activateWindow();
    hide();
    return true;
}

void demoWindow::browseFiles() {
    if (mSessions.isShuttingDown() || mFileDialog)
        return;
    mFileDialog = videoFileSelection::createDialog(this, mLastFile);
    connect(mFileDialog.data(), &QFileDialog::fileSelected, this, &demoWindow::openFile, Qt::QueuedConnection);
    mFileDialog->open();
}

void demoWindow::showHome() {
    mSessions.retireActive();
    show();
    raise();
    activateWindow();
}

void demoWindow::showSettings() {
    mSettingsDialog->show();
    mSettingsDialog->raise();
    mSettingsDialog->activateWindow();
}

void demoWindow::refreshRecentFiles() {
    mUi->home->setRecentFiles(mRecentFiles);
    mUi->home->setLastFile(mLastFile);
}

void demoWindow::showNotice(const QString &message) {
    if (auto *player = mSessions.activeWindow())
        player->setNotice(message);
    else
        mUi->home->setNotice(message);
}

void demoWindow::showPlaybackError(const QString &path, const QString &reason) {
    QWidget *parent = mSessions.activeWindow();
    auto *message = new QMessageBox(parent ? parent : this);
    message->setAttribute(Qt::WA_DeleteOnClose);
    message->setWindowTitle(tr("无法播放视频"));
    message->setTextFormat(Qt::PlainText);
    message->setText(QFileInfo(path).fileName());
    message->setInformativeText(reason);
    message->addButton(tr("确定"), QMessageBox::AcceptRole);
    message->open();
}

void demoWindow::closeEvent(QCloseEvent *event) {
    QWidget::closeEvent(event);
    mSessions.shutdown();
}

void demoWindow::dragEnterEvent(QDragEnterEvent *event) {
    if (videoFileSelection::droppedPath(*event).isEmpty())
        return;
    event->setDropAction(Qt::CopyAction);
    event->accept();
}

void demoWindow::dropEvent(QDropEvent *event) {
    if (openFile(videoFileSelection::droppedPath(*event))) {
        event->setDropAction(Qt::CopyAction);
        event->accept();
    }
}

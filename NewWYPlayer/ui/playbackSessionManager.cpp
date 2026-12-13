#include "playbackSessionManager.h"
#include "playbackWindow.h"

playbackSessionManager::playbackSessionManager(QObject *parent) : QObject(parent) {}

playbackSessionManager::~playbackSessionManager() = default;

playbackWindow *playbackSessionManager::activeWindow() const {
    const auto entry = mSessions.find(mActiveId);
    return entry == mSessions.end() ? nullptr : entry.value().data();
}

playbackWindow *playbackSessionManager::open(const QString &path) {
    if (mShuttingDown)
        return nullptr;

    auto player = QSharedPointer<playbackWindow>::create(path);
    retireActive();
    auto *window = player.data();
    const auto sessionId = ++mNextId;
    mSessions.insert(sessionId, player);
    mActiveId = sessionId;

    connect(window, &playbackWindow::backRequested, this, [this, sessionId] {
        if (sessionId == mActiveId && !mShuttingDown)
            emit backRequested();
    });
    connect(window, &playbackWindow::fileRequested, this, [this, sessionId](const QString &filePath) {
        if (sessionId == mActiveId && !mShuttingDown)
            emit fileRequested(filePath);
    }, Qt::QueuedConnection);
    connect(window, &playbackWindow::closeRequested, this, [this, sessionId] {
        if (sessionId == mActiveId)
            shutdown();
    }, Qt::QueuedConnection);
    connect(window, &playbackWindow::shutdownReady, this, [this, sessionId] {
        releaseSession(sessionId);
    }, Qt::QueuedConnection);
    return window;
}

void playbackSessionManager::retireActive() {
    auto *window = activeWindow();
    mActiveId = 0;
    if (window)
        window->beginShutdown();
}

void playbackSessionManager::shutdown() {
    if (mShuttingDown)
        return;
    mShuttingDown = true;
    retireActive();
    emit shutdownStarted();
    if (mSessions.isEmpty())
        emit readyToQuit();
}

bool playbackSessionManager::isShuttingDown() const {
    return mShuttingDown;
}

void playbackSessionManager::releaseSession(quint64 sessionId) {
    const auto entry = mSessions.find(sessionId);
    if (entry == mSessions.end() || sessionId == mActiveId)
        return;

    entry.value().clear();
    mSessions.remove(sessionId);
    if (mShuttingDown && mSessions.isEmpty())
        emit readyToQuit();
}

#pragma once

#include <QObject>
#include <QHash>
#include <QSharedPointer>

class playbackWindow;

/// 在 UI 线程管理当前和正在关闭的播放器，所有会话销毁后结束退出流程。
class playbackSessionManager final : public QObject {
    Q_OBJECT
public:
    /// 创建一个空的会话管理器。
    explicit playbackSessionManager(QObject *parent = nullptr);
    /// 释放管理器。正常退出时所有会话已完成关闭。
    ~playbackSessionManager() override;
    /// 返回当前可交互的播放器，正在关闭的窗口不作为当前播放器。
    playbackWindow *activeWindow() const;
    /// 隐藏当前播放器并为新文件创建独立会话。
    playbackWindow *open(const QString &path);
    /// 将当前播放器转入关闭流程。
    void retireActive();
    /// 开始退出，等待所有会话完成关闭。
    void shutdown();
    /// 返回应用是否正在退出。
    bool isShuttingDown() const;

signals:
    /// 当前播放器请求返回首页。
    void backRequested();
    /// 当前播放器请求打开另一个文件。
    void fileRequested(const QString &path);
    /// 应用开始退出，可以收起首页和对话框。
    void shutdownStarted();
    /// 所有播放器均已销毁，可以结束 Qt 事件循环。
    void readyToQuit();

private:
    /// 销毁已完成清理的播放器，并从容器移除该会话。
    void releaseSession(quint64 sessionId);

    QHash<quint64, QSharedPointer<playbackWindow>> mSessions;
    quint64 mNextId = 0;
    quint64 mActiveId = 0;
    bool mShuttingDown = false;
};

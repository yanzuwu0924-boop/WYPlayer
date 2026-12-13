#pragma once

#include <QMargins>
#include <QPointer>
#include <QTimer>
#include <QElapsedTimer>
#include <QSettings>
#include <QWidget>
#include <QScopedPointer>

class QFileDialog;
class playbackSession;
class playbackSettingsDialog;
namespace Ui { class playbackWindow; }

/// 承载一次播放会话的独立窗口，并拥有该会话的界面资源。
class playbackWindow final : public QWidget {
    Q_OBJECT
public:
    /// 为指定文件创建独立的播放器界面。
    explicit playbackWindow(const QString &path);
    /// 销毁当前会话及其界面资源。
    ~playbackWindow() override;
    /// 返回本次会话的文件路径。
    const QString &filePath() const;
    /// 在控制栏显示或清除提示。
    void setNotice(const QString &message);
    /// 隐藏窗口、停止界面交互并开始关闭会话。
    void beginShutdown();

signals:
    /// 首帧已呈现，通知主页登记最近播放。
    void playbackStarted();
    /// 会话结束后返回主页并报告结果。
    void playbackEnded(const QString &message, bool failed);
    /// 用户请求返回首页。
    void backRequested();
    /// 用户请求为另一文件新建会话。
    void fileRequested(const QString &path);
    /// 用户通过窗口关闭操作退出播放器。
    void closeRequested();
    /// 会话清理完成，窗口可在 UI 线程销毁。
    void shutdownReady();

protected:
    /// 在窗口关闭时通知启动方。
    void closeEvent(QCloseEvent *event) override;
    /// 同步全屏时的标题栏和控制栏。
    void changeEvent(QEvent *event) override;
    /// 接受单个本地文件的拖拽。
    void dragEnterEvent(QDragEnterEvent *event) override;
    /// 通过与文件选择器相同的入口处理拖入的文件。
    void dropEvent(QDropEvent *event) override;

private:
    /// 打开当前窗口自己的文件选择器。
    void browseFiles();
    /// 打开当前窗口自己的设置对话框。
    void showSettings();
    /// 切换全屏状态并保留原最大化状态。
    void toggleFullscreen();

    /// 采样会话时钟、帧数和读取计数。
    void sampleProgress();
    /// 在有有效位置时记忆当前视频的断点。
    void savePosition();

    const QString mFilePath;
    QString mPositionKey;
    QScopedPointer<playbackSession> mCore;
    QMargins mResizeMargins;
    QTimer mProgressTimer;
    QElapsedTimer mSampleClock;
    quint64 mLastFrames = 0;
    quint64 mLastBytes = 0;
    bool mSeekable = false;
    QSettings mSettings;
    QScopedPointer<Ui::playbackWindow> mUi;
    QScopedPointer<playbackSettingsDialog> mSettingsDialog;
    QPointer<QFileDialog> mFileDialog;
    bool mClosing = false;
};

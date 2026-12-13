#pragma once
#include <QPointer>
#include <QSettings>
#include <QStringList>
#include <QWidget>
#include <QScopedPointer>
namespace Ui {
class demoWindow;
}
class QFileDialog;
class playbackSessionManager;
class playbackSettingsDialog;

/// 管理首页和最近播放记录，并通过会话管理器打开播放器。
class demoWindow final : public QWidget {
    Q_OBJECT
  public:
    /// 加载包含提升控件的 Designer 界面，并连接各控件的信号。
    explicit demoWindow(playbackSessionManager &sessions, QWidget *parent = nullptr);
    /// 释放界面描述对象；控件由 Qt 父子关系管理。
    ~demoWindow() override;
    /// 验证文件路径，并为本次观看启动独立的播放器。
    bool openFile(const QString &path);

  protected:
    /// 将关闭首页交给会话管理器处理。
    void closeEvent(QCloseEvent *event) override;
    /// 接受单个本地文件的拖拽。
    void dragEnterEvent(QDragEnterEvent *event) override;
    /// 通过与文件选择器相同的入口处理拖入的文件。
    void dropEvent(QDropEvent *event) override;

  private:
    /// 从上次使用的目录打开 Qt 文件选择器。
    void browseFiles();
    /// 让当前播放器开始退出，同时立即恢复首页。
    void showHome();
    /// 显示独立设置窗口。
    void showSettings();
    /// 将最近文件和上次选择同步到首页。
    void refreshRecentFiles();
    /// 将打开失败的提示交给当前活动的窗口。
    void showNotice(const QString &message);
    /// 使用纯文本展示文件名和播放核心返回的失败原因。
    void showPlaybackError(const QString &path, const QString &reason);

    playbackSessionManager &mSessions;
    QSettings mSettings;
    QScopedPointer<Ui::demoWindow> mUi;
    QScopedPointer<playbackSettingsDialog> mSettingsDialog;
    QStringList mRecentFiles;
    QString mLastFile;
    QPointer<QFileDialog> mFileDialog;
};

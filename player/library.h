#pragma once

#include <QStringList>
#include <QWidget>

class QLabel;
class homePage;
class QPushButton;
class QSettings;
class QStackedWidget;

/// 协调应用标题栏、首页与播放页面切换，并管理最近播放数据及主题偏好。
class mediaLibrary final : public QWidget {
    Q_OBJECT
public:
    /// 创建首页、视频页和标题栏，并读取历史记录与主题。
    mediaLibrary(QWidget *video, QSettings &settings);
    /// 将指定文件设为当前项目并切换到视频页。
    void selectFile(const QString &file, bool fullscreen = false);
    /// 在首帧呈现后将文件加入最近播放记录。
    void played(const QString &file);
    /// 显示视频页并按全屏状态调整标题栏。
    void videoView(bool fullscreen = false);
    /// 结束当前播放状态并返回首页。
    void finishVideo();
    /// 根据当前主题更新播放器的配色和控件样式。
    void applyTheme();
    /// 返回标题栏，供主窗口注册窗口装饰与系统按钮。
    QWidget *titleBar() const;

signals:
    /// 通知主窗口播放指定路径的文件。
    void playFile(QString path);
    /// 请求打开视频文件选择对话框。
    void browseFiles();
    /// 请求显示播放设置。
    void settingsRequested();

private:
    /// 切换到首页以选择文件或查看历史记录。
    void showHome();
    /// 更新上次播放按钮的文件名和路径提示。
    void updateLastFile();
    /// 根据最近播放记录刷新文件列表。
    void updateHistory();

    QSettings &mSettings;
    QWidget *mVideo;
    QWidget *mHeader;
    QStackedWidget *mStack;
    homePage *mHome;
    QPushButton *mTheme;
    QPushButton *mHistoryButton;
    QPushButton *mOpenButton;
    QLabel *mFileName;
    QStringList mRecent;
    QString mCurrent;
    bool mDark;
    bool mPlaying = false;
};

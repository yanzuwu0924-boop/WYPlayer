#pragma once

#include <QElapsedTimer>
#include <QSettings>
#include <QTimer>
#include <QWidget>
#include <memory>

class mediaLibrary;
class playbackSession;
class videoScreen;
class timelineSlider;
class QCheckBox;
class QComboBox;
class QDialog;
class QVBoxLayout;
class playbackPage;
class playbackSettings;
class QLabel;
class QLineEdit;
class QPushButton;
class QShortcut;
class QSlider;
class subtitleChannel;
class subtitleOverlay;

/// 播放器主窗口，协调选片、播放会话、设置和全屏控制栏。
class playerWindow final : public QWidget {
public:
    /// 创建主窗口、绑定播放控制，并在当前屏幕的可用区域内定位。
    playerWindow();
    /// 打开指定文件；已有播放会话时，等待它停止后再切换。
    void requestFile(const QString &path);

protected:
    /// 在窗口激活状态改变时更新全屏控制栏。
    void changeEvent(QEvent *event) override;
    /// 在拖入可播放的文件路径时接受复制操作。
    void dragEnterEvent(QDragEnterEvent *event) override;
    /// 打开用户拖放到窗口上的文件。
    void dropEvent(QDropEvent *event) override;
    /// 处理视频区域的鼠标移动、双击和文件拖放。
    bool eventFilter(QObject *obj, QEvent *event) override;
    /// 在销毁窗口前请求停止正在运行的播放会话。
    void closeEvent(QCloseEvent *event) override;

private:
    /// 根据媒体轨道重建字幕菜单，并同步记忆的选择。
    void setupSubtitleTracks();
    /// 切换字幕轨并保存此文件的选择；-1 关闭。
    void selectSubtitle(int streamIndex);
    /// 同步独立字幕层与实际视频矩形、全屏及最小化状态。
    void updateSubtitleOverlay();
    /// 恢复解码配对、倍速、音量、全速模式及画面比例。
    void restorePreferences();
    /// 根据规范路径及文件指纹查找续播位置，忽略已替换文件的旧记录。
    qint64 loadPlaybackPosition(const QString &file);
    /// 保存当前已呈现位置；自然播完则删除该视频的断点。
    void savePlaybackPosition();
    /// 刷新播放统计浮层，并在播放画面上方定位；隐藏时不占布局空间。
    void updateDebugOverlay();
    /// 在普通窗口边缘给 QWindowKit 留出原生命中区域。
    void updateResizeMargins();
    /// 在播放器中显示状态或错误信息。
    void showNotice(const QString &message);
    /// 显示并激活播放设置窗口。
    void openSettings();
    /// 显示全屏控制栏和鼠标，并重新开始计算静止时间。
    void revealFullscreenControls();
    /// 判断指针下的原生窗口是否属于播放画面或控制栏。
    bool pointerOverPlayback() const;
    /// 根据指针位置、静止时间和正在进行的操作更新控制栏。
    void updateFullscreenControls();
    /// 从允许复制的拖放事件中提取单个本地文件路径。
    static QString droppedFile(const QDropEvent *event);
    /// 将滑块位置换算为视频时间，单位为毫秒。
    qint64 selectedTime() const;
    /// 显示当前位置和视频总时长。
    void showTime(qint64 ms);
    /// 在用户未拖动时同步进度滑块和时间显示。
    void updatePosition(qint64 ms);
    /// 按播放会话状态更新控制项的可用性和可见性。
    void controls(bool active);
    /// 在窗口和全屏模式间切换，并重新安置控制栏。
    void toggleFullscreen();
    /// 创建渲染窗口，启动播放线程并绑定状态通知。
    void start(const QString &file);
    /// 创建播放设置控件并连接配置与状态显示。
    void setupSettings();
    QSettings mSettings;
    playbackPage *mPlaybackPage;
    playbackSettings *mSettingsView;
    videoScreen *mScreen;
    QLineEdit *mPath;
    QComboBox *mDecoder;
    QComboBox *mRenderer;
    QCheckBox *mFullSpeed;
    QCheckBox *mShowDebug;
    QLabel *mDebugOverlay;
    QPushButton *mSpeed;
    double mPlaybackRate = 1.0;
    QLabel *mFps;
    QLabel *mReadSpeed;
    QLabel *mResolution;
    QLabel *mColor;
    QTimer mFpsTimer;
    QTimer mPositionSaveTimer;
    QString mPositionKey;
    qint64 mMediaSize = 0, mMediaModified = 0;
    bool mSeekable = false;
    timelineSlider *mTimeline;
    QLabel *mTime;
    qint64 mDuration = 0;
    QElapsedTimer mFpsClock;
    quint64 mPreviousFrames = 0;
    quint64 mPreviousBytes = 0;
    QPushButton *mPlay;
    QPushButton *mStop;
    QPushButton *mPause;
    QPushButton *mFullscreen;
    QPushButton *mFullscreenSettings;
    QPushButton *mAspectMode;
    QSlider *mVolume;
    QWidget *mPanel;
    QWidget *mTransport;
    QVBoxLayout *mPlayerLayout = nullptr;
    QTimer mCursorTimer;
    QElapsedTimer mPointerIdle;
    QPoint mLastPointer;
    bool mPointerInside = false;
    bool mWasMaximized = false;
    QShortcut *mSpace = nullptr;
    QLabel *mStatus;
    playbackSession *mSession = nullptr;
    bool mClosing = false;
    mediaLibrary *mLibrary = nullptr;
    QDialog *mSettingsDialog;
    QString mCurrentFile;
    QString mNextFile;
    QComboBox *mSubtitleChoice = nullptr;
    QPushButton *mSubtitleButton = nullptr;
    subtitleOverlay *mSubtitleOverlay = nullptr;
    std::shared_ptr<subtitleChannel> mSubtitleChannel;
    QTimer mSubtitleTimer;
    QString mSubtitleKey;
};

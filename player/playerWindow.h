#pragma once

#include <QElapsedTimer>
#include <QSettings>
#include <QTimer>
#include <QWidget>

class mediaLibrary;
class playbackSession;
class videoScreen;
class timelineSlider;
class QCheckBox;
class QComboBox;
class QDialog;
class QGridLayout;
class QLabel;
class QLineEdit;
class QPushButton;
class QShortcut;
class QSlider;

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
    /// 刷新播放统计浮层，并在播放画面上方定位；隐藏时不占布局空间。
    void updateDebugOverlay();
    /// 在普通窗口边缘给 QWindowKit 留出原生命中区域。
    void updateResizeMargins();
    /// 在播放器中显示状态或错误信息。
    void showNotice(const QString &message);
    /// 显示并激活播放设置窗口。
    void openSettings();
    /// 将全屏控制栏定位到画面底部。
    void positionFullscreenPanel();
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
    QGridLayout *mPlayerLayout = nullptr;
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
};

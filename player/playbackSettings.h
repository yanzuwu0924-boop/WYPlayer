#pragma once
#include <QDialog>
class QSettings;
class QLineEdit;
class QComboBox;
class QCheckBox;
class QPushButton;
class QLabel;

/// 使用 Qt 表单布局管理播放选项和统计显示，行为由主窗口连接。
class playbackSettings final : public QDialog {
  public:
    /// 创建设置界面并读取初始显示偏好，不操作播放会话。
    playbackSettings(QSettings &settings, QWidget *parent);
    /// 返回视频路径输入框。
    QLineEdit *path() const;
    /// 返回解码方式选择框，由协调层提供可用后端。
    QComboBox *decoder() const;
    /// 返回与解码方式配对的渲染选择框。
    QComboBox *renderer() const;
    /// 返回全速播放开关。
    QCheckBox *fullSpeed() const;
    /// 返回播放信息显示开关。
    QCheckBox *showDebug() const;
    /// 返回按输入路径打开视频的按钮。
    QPushButton *openButton() const;
    /// 返回实时帧率显示标签。
    QLabel *frameRate() const;
    /// 返回文件读取速度显示标签。
    QLabel *readSpeed() const;
    /// 返回分辨率显示标签。
    QLabel *resolution() const;
    /// 返回位深和色彩信息显示标签。
    QLabel *color() const;
    /// 返回内封字幕选择框，字幕渲染层由外部管理。
    QComboBox *subtitleChoice() const;

  private:
    QLineEdit *mPath;
    QComboBox *mDecoder;
    QComboBox *mRenderer;
    QCheckBox *mFullSpeed;
    QCheckBox *mShowDebug;
    QPushButton *mPlay;
    QLabel *mFps;
    QLabel *mReadSpeed;
    QLabel *mResolution;
    QLabel *mColor;
    QComboBox *mSubtitleChoice;
};

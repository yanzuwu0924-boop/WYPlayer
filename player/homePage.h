#pragma once
#include <QWidget>
#include <QStringList>
class QPushButton;
class QLabel;
class QTreeWidget;
/// 负责首页的 Qt 布局、最近播放列表和打开入口，不创建播放会话。
class homePage final : public QWidget {
    Q_OBJECT
  public:
    /// 创建首页控件及布局。
    explicit homePage(QWidget *parent = nullptr);
    /// 更新最近播放项目，保留源路径用于双击打开。
    void setRecent(const QStringList &paths);
    /// 更新上次播放入口与路径提示。
    void setLastFile(const QString &path);
  signals:
    /// 请求打开指定文件。
    void playFile(QString path);
    /// 请求显示文件选择对话框。
    void browseFiles();

  private:
    QPushButton *mLastFile;
    QLabel *mEmptyHistory;
    QTreeWidget *mHistory;
    QString mCurrent;
};

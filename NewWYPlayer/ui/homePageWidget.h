#pragma once

#include <QStringList>
#include <QWidget>
#include <QScopedPointer>

namespace Ui { class homePageWidget; }

/// 显示打开入口、上次选择和最近播放记录。
class homePageWidget final : public QWidget {
    Q_OBJECT
public:
    /// 加载 Designer 表单并连接选片入口。
    explicit homePageWidget(QWidget *parent = nullptr);
    /// 释放界面描述对象。
    ~homePageWidget() override;
    /// 用最新的路径列表刷新首页历史。
    void setRecentFiles(const QStringList &paths);
    /// 设置“播放上次视频”按钮的路径和文案。
    void setLastFile(const QString &path);
    /// 在首页显示选片失败提示，空消息会收起提示。
    void setNotice(const QString &message);

signals:
    /// 用户请求打开文件选择器。
    void browseRequested();
    /// 用户从最近记录或上次选择打开文件。
    void fileRequested(const QString &path);
    /// 用户请求打开主界面设置。
    void settingsRequested();

private:
    QScopedPointer<Ui::homePageWidget> mUi;
    QString mLastFile;
};

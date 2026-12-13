#pragma once

#include <QIcon>
#include <QWidget>
#include <QScopedPointer>

namespace Ui { class titleBarWidget; }
namespace QWK { class WidgetWindowAgent; }

/// 提供自定义标题栏，并将窗口命中和系统按钮接入 QWindowKit。
class titleBarWidget final : public QWidget {
    Q_OBJECT
public:
    /// 加载标题栏和三个系统按钮。
    explicit titleBarWidget(QWidget *parent = nullptr);
    /// 释放界面描述和窗口代理。
    ~titleBarWidget() override;
    /// 为所属主窗口注册标题栏，并连接窗口操作。
    void attachToWindow(QWidget *host);
    /// 更新文件名，并按是否有文件显示返回按钮。
    void setCurrentFile(const QString &path);

signals:
    /// 用户点击返回按钮，请求回到首页。
    void backRequested();

protected:
    /// 将落在标题文字或空白处的左键拖动交给窗口系统。
    void mousePressEvent(QMouseEvent *event) override;
    /// 主窗口状态改变时更新“最大化”或“还原”的显示。
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    /// 更新最大化按钮的图标与无障碍名称。
    void setMaximized(bool maximized);

    QScopedPointer<Ui::titleBarWidget> mUi;
    QScopedPointer<QWK::WidgetWindowAgent> mAgent;
    QIcon mMaximizeIcon;
    QIcon mRestoreIcon;
};

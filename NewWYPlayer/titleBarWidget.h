#pragma once

#include <QIcon>
#include <QWidget>
#include <memory>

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

protected:
    /// 主窗口状态改变时更新“最大化”或“还原”的显示。
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    /// 更新最大化按钮的图标与无障碍名称。
    void setMaximized(bool maximized);

    std::unique_ptr<Ui::titleBarWidget> mUi;
    std::unique_ptr<QWK::WidgetWindowAgent> mAgent;
    QIcon mMaximizeIcon;
    QIcon mRestoreIcon;
};

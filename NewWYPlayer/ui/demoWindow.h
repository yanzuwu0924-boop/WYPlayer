#pragma once
#include <QWidget>
#include <memory>
namespace Ui {
class demoWindow;
}

/// 承载各个独立的预览控件，并协调全屏和跨控件交互。
class demoWindow final : public QWidget {
    Q_OBJECT
  public:
    /// 加载包含提升控件的 Designer 界面，并连接各控件的信号。
    explicit demoWindow(QWidget *parent = nullptr);
    /// 释放界面描述对象；控件由 Qt 父子关系管理。
    ~demoWindow() override;

  protected:
    /// 在窗口状态改变后同步标题栏可见性和全屏按钮。
    void changeEvent(QEvent *event) override;

  private:
    /// 切换全屏状态，保留全屏前的最大化状态。
    void toggleFullscreen();
    std::unique_ptr<Ui::demoWindow> mUi;
};

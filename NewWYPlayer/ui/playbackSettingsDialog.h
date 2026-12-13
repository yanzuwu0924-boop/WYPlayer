#pragma once

#include <QDialog>
#include <QScopedPointer>

class QSettings;
namespace Ui { class playbackSettingsDialog; }

/// 保存默认硬解方式，展示统一的 Qt 渲染后端。
class playbackSettingsDialog final : public QDialog {
    Q_OBJECT
public:
    /// 恢复已保存的解码与渲染组合，并监听硬解选择。
    explicit playbackSettingsDialog(QSettings &settings, QWidget *parent = nullptr);
    /// 释放设置窗的界面描述。
    ~playbackSettingsDialog() override;

protected:
    /// 显示时读取当前保存的解码与渲染组合。
    void showEvent(QShowEvent *event) override;

private:
    /// 恢复硬解选项。
    void loadBackend();

    QSettings &mSettings;
    QScopedPointer<Ui::playbackSettingsDialog> mUi;
};

#pragma once

#include <QWidget>
#include <memory>

namespace Ui { class subtitlePlaceholderWidget; }

/// 使用普通 Qt 控件展示字幕在布局中的位置和底板效果。
class subtitlePlaceholderWidget final : public QWidget {
    Q_OBJECT
public:
    /// 加载固定字幕样例及可调底板。
    explicit subtitlePlaceholderWidget(QWidget *parent = nullptr);
    /// 释放界面描述。
    ~subtitlePlaceholderWidget() override;
    /// 设置字幕底板的 Alpha，取值范围为 0 到 255。
    void setBackdropOpacity(int opacity);

private:
    std::unique_ptr<Ui::subtitlePlaceholderWidget> mUi;
};

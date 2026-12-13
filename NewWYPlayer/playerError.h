#pragma once

#include <QByteArray>
#include <QException>
#include <QString>

/// 携带可显示文本的项目异常，维护 UTF-8 错误信息。
class playerError final : public QException {
public:
    /// 保存错误信息供调用者读取。
    explicit playerError(const QString &message);
    /// 返回与异常对象同生命周期的 UTF-8 文本。
    const char *what() const noexcept override;
    /// 复制异常并保留具体类型。
    playerError *clone() const override;
    /// 重新抛出当前类型的异常。
    void raise() const override;
private:
    QByteArray mMessage;
};

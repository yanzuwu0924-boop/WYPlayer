#pragma once
class QWidget;
/// 通过 QWindowKit 的 Qt 接口注册标题栏及系统按钮，隔离窗口装饰接入。
void installPlayerWindowFrame(QWidget *host, QWidget *header);

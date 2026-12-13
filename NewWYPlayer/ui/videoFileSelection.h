#pragma once

#include <QString>

class QDropEvent;
class QFileDialog;
class QWidget;

namespace videoFileSelection {
/// 创建由调用窗口持有的文件选择器，从最近文件所在目录开始。
QFileDialog *createDialog(QWidget *parent, const QString &lastFile);
/// 返回拖入的单个本地文件路径，其他拖入内容返回空字符串。
QString droppedPath(const QDropEvent &event);
}

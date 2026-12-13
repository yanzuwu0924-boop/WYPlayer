#pragma once
#include <QDialog>
#include <QList>
#include <QProcess>
#include <QScopedPointer>
#include <QTimer>

class QLabel;
class QRadioButton;
class QSettings;
namespace Ui { class playbackSettingsDialog; }

/// 管理默认播放方案及各类 SDR 样帧的环境检测结果。
class playbackSettingsDialog final : public QDialog {
    Q_OBJECT
public:
    /// 关联单选按钮、持久化设置及异步检测进程。
    explicit playbackSettingsDialog(QSettings &settings, QWidget *parent = nullptr);
    /// 结束尚未完成的检测并释放界面。
    ~playbackSettingsDialog() override;
protected:
    /// 每次打开时恢复其他窗口保存的方案。
    void showEvent(QShowEvent *event) override;
private:
    /// 同一播放方案的单选按钮及按检测顺序排列的结果单元格。
    struct schemeRow {
        QRadioButton *button;
        QList<QLabel *> cells;
    };
    /// 从持久化编号恢复单选状态。
    void loadBackend();
    /// 清除上次结果，按界面顺序逐项检测。
    void startDetection();
    /// 为下一个方案启动隔离进程或恢复检测按钮。
    void probeNext();
    /// 区分检测故障与解码或渲染不通过。
    void finishProbe(const QString &error);
    /// 更新检测状态、颜色、辅助说明及错误提示。
    void setStatus(QLabel *label, const QString &text, const QString &reason = {});
    /// 设置窗口关闭时取消剩余任务。
    void cancelDetection();

    QSettings &mSettings;
    QScopedPointer<Ui::playbackSettingsDialog> mUi;
    QList<schemeRow> mRows;
    QProcess mProcess;
    QTimer mTimeout;
    int mCurrent = -1;
    bool mTimedOut = false;
    bool mHasErrors = false;
};

#pragma once

#include <QCache>
#include <QFrame>
#include <QImage>
#include <QMap>
#include <QScopedPointer>
#include <QTimer>

namespace Ui { class timelinePreviewWidget; }

/// 显示鼠标所在时间及预览图，管理当前播放页的小图缓存。
class timelinePreviewWidget final : public QFrame {
    Q_OBJECT
public:
    /// 初始化鼠标穿透的预览浮层以及请求节流计时器。
    explicit timelinePreviewWidget(QWidget *parent = nullptr);
    /// 释放表单和预览缓存。
    ~timelinePreviewWidget() override;
    /// 在轨道上方显示当前时间，按秒合并同一位置的取图请求。
    void present(const QRect &track, int x, qint64 positionMs, const QString &time);
    /// 按关键帧时间缓存图片，仅在鼠标仍位于对应时间范围内时显示。
    void setThumbnail(qint64 positionMs, qint64 keyMs, qint64 endMs, const QImage &image);
signals:
    /// 请求指定时刻的小图，负值表示取消未完成的取图。
    void thumbnailRequested(qint64 positionMs);
protected:
    /// 离开进度条或隐藏播放页时停止预览。
    void hideEvent(QHideEvent *event) override;
private:
    /// 限制浮层在轨道左右边界内，时间始终位于鼠标上方。
    void alignPreview();
    /// 将可用图片置于时间上方，未命中或失败时仅显示时间。
    void showImage(const QImage *image);
    QScopedPointer<Ui::timelinePreviewWidget> mUi;
    QCache<qint64, QImage> mCache;
    QMap<qint64, qint64> mRangeEnds;
    QTimer mRequestTimer;
    QRect mTrack;
    int mX = 0;
    qint64 mTarget = -1;
    qint64 mDisplayedKey = -1;
};

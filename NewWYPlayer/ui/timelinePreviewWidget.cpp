#include "timelinePreviewWidget.h"
#include "playerTheme.h"
#include "ui_timelinePreviewWidget.h"

timelinePreviewWidget::timelinePreviewWidget(QWidget *parent)
    : QFrame(parent), mUi(new Ui::timelinePreviewWidget), mCache(8 * 1024 * 1024) {
    mUi->setupUi(this);
    setAttribute(Qt::WA_TransparentForMouseEvents);
    applyTimelinePreviewTheme(this);
    mUi->thumbnail->hide();
    mRequestTimer.setSingleShot(true);
    mRequestTimer.setInterval(75);
    connect(&mRequestTimer, &QTimer::timeout, this, [this] {
        if (mTarget >= 0 && isVisible()) emit thumbnailRequested(mTarget);
    });
}

timelinePreviewWidget::~timelinePreviewWidget() = default;

void timelinePreviewWidget::present(const QRect &track, int x, qint64 positionMs, const QString &time) {
    mTrack = track;
    mX = x;
    const qint64 target = positionMs / 1000 * 1000;
    if (mUi->timestamp->text() != time) mUi->timestamp->setText(time);
    if (mTarget != target) {
        mTarget = target;
        auto range = mRangeEnds.upperBound(target);
        const bool inRange = range != mRangeEnds.begin() && target < (--range).value();
        const auto *cached = inRange ? mCache.object(range.key()) : nullptr;
        if (cached) {
            mRequestTimer.stop();
            if (mDisplayedKey != range.key()) {
                mDisplayedKey = range.key();
                showImage(cached);
                emit thumbnailRequested(-1);
            }
        } else {
            mDisplayedKey = -1;
            showImage(nullptr);
            if (!mRequestTimer.isActive()) mRequestTimer.start();
        }
    }
    alignPreview();
    if (isHidden()) show();
}

void timelinePreviewWidget::setThumbnail(qint64 positionMs, qint64 keyMs, qint64 endMs, const QImage &image) {
    if (!image.isNull()) {
        mCache.insert(keyMs, new QImage(image), image.sizeInBytes());
        mRangeEnds.insert(keyMs, qMax(endMs, mRangeEnds.value(keyMs)));
        if (mRangeEnds.size() > mCache.size())
            mRangeEnds.removeIf([this](auto it) { return !mCache.contains(it.key()); });
    }
    if (!isVisible() || (mTarget != positionMs &&
        (image.isNull() || mTarget < keyMs || mTarget >= endMs))) return;
    mRequestTimer.stop();
    mDisplayedKey = image.isNull() ? -1 : keyMs;
    showImage(image.isNull() ? nullptr : &image);
    alignPreview();
}

void timelinePreviewWidget::showImage(const QImage *image) {
    if (image) {
        const qreal ratio = devicePixelRatioF();
        auto pixels = image->scaled(image->size() * ratio, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        pixels.setDevicePixelRatio(ratio);
        mUi->thumbnail->setPixmap(QPixmap::fromImage(pixels));
    }
    mUi->thumbnail->setVisible(image != nullptr);
    mUi->previewLayout->activate();
    adjustSize();
}

void timelinePreviewWidget::alignPreview() {
    const int offset = qBound(0, mX - width() / 2, qMax(0, mTrack.width() - width()));
    move(mTrack.left() + offset, qMax(0, mTrack.top() - height() - 6));
}

void timelinePreviewWidget::hideEvent(QHideEvent *event) {
    mRequestTimer.stop();
    mTarget = -1;
    emit thumbnailRequested(-1);
    QFrame::hideEvent(event);
}

#include "videoSurfaceWidget.h"
#include "ui_videoSurfaceWidget.h"
#include "playbackSession.h"
#include "d3d11VideoProcessor.h"
#include <QMouseEvent>
#include <rhi/qrhi.h>
#include <rhi/qrhi_platform.h>

videoSurfaceWidget::videoSurfaceWidget(QWidget *parent) : QRhiWidget(parent) {
    Ui::videoSurfaceWidget ui;
    ui.setupUi(this);
    setApi(Api::Direct3D11);
    connect(this, &QRhiWidget::frameSubmitted, this, [this] {
        if (!mSession || !mDrawnTicket) return;
        mSession->exchange().acknowledge(mDrawnTicket);
        if (mCurrent.ticket == mDrawnTicket) mCurrent.ticket = 0;
        mDrawnTicket = 0;
    });
    connect(this, &QRhiWidget::renderFailed, this, [this] { fail(tr("Qt 无法初始化 D3D11 渲染")); });
}

videoSurfaceWidget::~videoSurfaceWidget() = default;

void videoSurfaceWidget::bindSession(playbackSession &session) {
    mSession = &session;
    connect(&session.exchange(), &videoFrameExchange::refreshRequested,
            this, &videoSurfaceWidget::scheduleFrame, Qt::QueuedConnection);
}

void videoSurfaceWidget::initialize(QRhiCommandBuffer *) {
    mNewTarget = true;
    if (!mSession || mFailed) return;
    if (!rhi() || rhi()->backend() != QRhi::D3D11) return fail(tr("Qt 未能启用 D3D11"));
    const auto *handles = static_cast<const QRhiD3D11NativeHandles *>(rhi()->nativeHandles());
    if (!handles || !handles->dev) return fail(tr("无法获取 Qt 图形设备"));
    auto *device = handles->dev;
    if (mDevice && device != mDevice) return fail(tr("显示设备已更换，请重新打开视频"));
    try {
        if (!mProcessor) mProcessor.reset(new d3d11VideoProcessor(device));
        mDevice = device;
        mSession->startPlayback(device);
    } catch (const QString &error) {
        fail(error);
    }
}

void videoSurfaceWidget::scheduleFrame() {
    if (!mSession || mFailed) return;
    auto frame = mSession->exchange().pending();
    if (!frame.ticket) return;
    mCurrent = std::move(frame);
    const auto format = mCurrent.tenBit ? TextureFormat::RGB10A2 : TextureFormat::RGBA8;
    if (colorBufferFormat() != format) setColorBufferFormat(format);
    update();
}

void videoSurfaceWidget::render(QRhiCommandBuffer *cb) {
    if (mSession && mCurrent.ticket && !mSession->exchange().isCurrent(mCurrent.generation))
        mCurrent = {};
    if (!mProcessor || !mCurrent.surface || mFailed) {
        if (renderTarget()) {
            cb->beginPass(renderTarget(), Qt::black, {1, 0});
            cb->endPass();
        }
        return;
    }
    if (!mNewTarget && (!mCurrent.ticket || mDrawnTicket == mCurrent.ticket)) return;
    cb->beginExternal();
    try {
        mProcessor->draw(mCurrent, colorTexture()->nativeTexture().object);
        mNewTarget = false;
        mDrawnTicket = mCurrent.ticket;
    } catch (const QString &error) {
        cb->endExternal();
        return fail(error);
    }
    cb->endExternal();
}

void videoSurfaceWidget::releaseResources() {
    mProcessor.reset();
    mNewTarget = true;
}

void videoSurfaceWidget::fail(const QString &message) {
    mFailed = true;
    if (mSession) mSession->renderFailed(message);
}

void videoSurfaceWidget::hideEvent(QHideEvent *event) {
    if (mSession) mSession->exchange().setHidden(true);
    QRhiWidget::hideEvent(event);
}

void videoSurfaceWidget::showEvent(QShowEvent *event) {
    mNewTarget = true;
    QRhiWidget::showEvent(event);
    if (mSession) mSession->exchange().setHidden(false);
}

void videoSurfaceWidget::mouseDoubleClickEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton) {
        emit fullscreenRequested();
        event->accept();
        return;
    }
    QRhiWidget::mouseDoubleClickEvent(event);
}

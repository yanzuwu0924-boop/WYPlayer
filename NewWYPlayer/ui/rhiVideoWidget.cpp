#include "rhiVideoWidget.h"
#include "playbackSession.h"
#include "videoRenderer.h"
#include <rhi/qrhi.h>
#include <rhi/qrhi_platform.h>

rhiVideoWidget::rhiVideoWidget(QWidget *parent) : QRhiWidget(parent) {
    connect(this, &QRhiWidget::frameSubmitted, this, [this] {
        if (!mSession || !mDrawnTicket) return;
        mSession->exchange().acknowledge(mDrawnTicket);
        if (mCurrent.ticket == mDrawnTicket) mCurrent.ticket = 0;
        mDrawnTicket = 0;
    });
    connect(this, &QRhiWidget::renderFailed, this, [this] { fail(tr("Qt 无法初始化视频渲染设备")); });
}

rhiVideoWidget::~rhiVideoWidget() = default;

void rhiVideoWidget::bindSession(playbackSession &session) {
    mSession = &session;
    mD3d12 = usesD3d12(session.backend());
    setApi(mD3d12 ? Api::Direct3D12 : Api::Direct3D11);
}

void rhiVideoWidget::initialize(QRhiCommandBuffer *) {
    mNewTarget = true;
    if (!mSession || mFailed) return;
    if (!rhi() || rhi()->backend() != (mD3d12 ? QRhi::D3D12 : QRhi::D3D11) || !rhi()->nativeHandles())
        return fail(tr("Qt 未能启用所选渲染后端"));
    void *device = nullptr;
    void *queue = nullptr;
    if (mD3d12) {
        const auto *handles = static_cast<const QRhiD3D12NativeHandles *>(rhi()->nativeHandles());
        device = handles->dev;
        queue = handles->commandQueue;
    } else {
        device = static_cast<const QRhiD3D11NativeHandles *>(rhi()->nativeHandles())->dev;
    }
    if (!device || (mD3d12 && !queue)) return fail(tr("无法获取 Qt 图形设备"));
    if (mDevice && device != mDevice) return fail(tr("显示设备已更换，请重新打开视频"));
    try {
        const int framesInFlight = rhi()->resourceLimit(QRhi::FramesInFlight);
        if (!mProcessor) mProcessor.reset(videoRenderer::create(mSession->backend(), device, queue, framesInFlight));
        mDevice = device;
        mSession->startPlayback(device, framesInFlight);
    } catch (const QString &error) {
        fail(error);
    }
}

void rhiVideoWidget::scheduleFrame() {
    if (!mSession || mFailed) return;
    auto frame = mSession->exchange().pending();
    if (!frame.ticket) return;
    mCurrent = std::move(frame);
    const auto format = mCurrent.tenBit ? TextureFormat::RGB10A2 : TextureFormat::RGBA8;
    if (colorBufferFormat() != format) setColorBufferFormat(format);
    update();
}

void rhiVideoWidget::render(QRhiCommandBuffer *cb) {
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
    try {
        mProcessor->render(mCurrent, *rhi(), *cb, renderTarget(), colorTexture());
        mNewTarget = false;
        mDrawnTicket = mCurrent.ticket;
    } catch (const QString &error) {
        return fail(error);
    }
}

void rhiVideoWidget::releaseResources() {
    mProcessor.reset();
    mNewTarget = true;
}

void rhiVideoWidget::fail(const QString &message) {
    mFailed = true;
    if (mSession) mSession->renderFailed(message);
}

void rhiVideoWidget::showEvent(QShowEvent *event) {
    mNewTarget = true;
    QRhiWidget::showEvent(event);
}

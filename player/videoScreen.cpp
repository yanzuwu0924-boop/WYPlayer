#include "videoScreen.h"
#include <QWindow>
#include <QSurfaceFormat>

void videoScreen::fit() {
    if (!mContainer) return;
    int w = width(), h = height();
    if (!mFillVideoArea) {
        h = qRound(w / mAspect);
        if (h > height()) { h = height(); w = qRound(h * mAspect); }
    }
    // A monitor-sized WGL drawable can bypass desktop composition on Windows.
    // Leave a fixed gutter only when the GL picture would fill the entire screen.
    if (mFullscreen && mSurface && mSurface->surfaceType() == QSurface::OpenGLSurface &&
        w == width() && h == height() && h > 1) {
        --h;
        if (!mFillVideoArea) w = qBound(1, qRound(h * mAspect), w);
    }
    mContainer->setGeometry((width() - w) / 2, (height() - h) / 2, w, h);
}

void videoScreen::resizeEvent(QResizeEvent *) {
    fit();
}

videoScreen::videoScreen() {
    setObjectName("videoScreen");
    setStyleSheet("background: #101318;");
    setMinimumSize(320, 180);
}

QWindow *videoScreen::open(bool useOpenGl) {
    clear();
    auto *window = new QWindow;
    mSurface = window;
    window->setCursor(cursor());
    if (useOpenGl) {
        QSurfaceFormat format;
        format.setRenderableType(QSurfaceFormat::OpenGL);
        format.setVersion(3, 3);
        format.setProfile(QSurfaceFormat::CoreProfile);
        format.setSwapInterval(0);
        window->setSurfaceType(QSurface::OpenGLSurface);
        window->setFormat(format);
    }
    mContainer = QWidget::createWindowContainer(window, this);
    fit();
    mContainer->show();
    window->winId();
    return window;
}

void videoScreen::setAspect(double value) {
    mAspect = value; fit();
}

void videoScreen::setFullscreenVideo(bool fullscreen) {
    mFullscreen = fullscreen;
    fit();
}

void videoScreen::setFillVideoArea(bool enabled) {
    mFillVideoArea = enabled;
    fit();
}

void videoScreen::hidePointer(bool hidden) {
    if ((cursor().shape() == Qt::BlankCursor) == hidden) return;
    if (hidden) setCursor(Qt::BlankCursor); else unsetCursor();
    if (mSurface) mSurface->setCursor(cursor());
}

void videoScreen::clear() {
    delete mContainer; mContainer = nullptr;
}

QRect videoScreen::videoRect() const {
    return mContainer ? QRect(mContainer->mapToGlobal(QPoint(0,0)),mContainer->size()) : QRect();
}

#include "subtitleOverlay.h"
#include "subtitleEngine.h"
#include <QWidget>
#include <QOpenGLContext>
#include <QOpenGLFunctions_3_3_Core>
#include <QOpenGLShaderProgram>
#include <chrono>
#include <stdexcept>
#include <windows.h>
#include <dwmapi.h>

namespace {
// Owns GL resources only on the subtitle worker; no video texture/context is shared.
class subtitleGpu final {
public:
    explicit subtitleGpu(QWindow &window) : mWindow(window) {
        mContext.setFormat(window.format());
        if (!mContext.create() || !mContext.makeCurrent(&window) || !mFunctions.initializeOpenGLFunctions())
            throw std::runtime_error("创建独立字幕 OpenGL 上下文失败");
        if (!mProgram.addShaderFromSourceCode(QOpenGLShader::Vertex,
            "#version 330 core\nlayout(location=0) in vec2 p;uniform vec4 rect;uniform vec2 canvas;out vec2 uv;"
            "void main(){uv=p;vec2 xy=rect.xy+p*rect.zw;gl_Position=vec4(xy.x/canvas.x*2.-1.,1.-xy.y/canvas.y*2.,0.,1.);}") ||
            !mProgram.addShaderFromSourceCode(QOpenGLShader::Fragment,
            "#version 330 core\nin vec2 uv;uniform sampler2D mask;uniform vec4 color;out vec4 frag;"
            "void main(){float a=texture(mask,uv).r*color.a;frag=vec4(color.rgb*a,a);}") || !mProgram.link())
            throw std::runtime_error("编译字幕 OpenGL 着色器失败");
        const float vertices[]{0,0,1,0,0,1,1,1};
        mFunctions.glGenVertexArrays(1,&mVao); mFunctions.glBindVertexArray(mVao);
        mFunctions.glGenBuffers(1,&mVbo); mFunctions.glBindBuffer(GL_ARRAY_BUFFER,mVbo);
        mFunctions.glBufferData(GL_ARRAY_BUFFER,sizeof(vertices),vertices,GL_STATIC_DRAW);
        mFunctions.glEnableVertexAttribArray(0); mFunctions.glVertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,0,nullptr);
        mFunctions.glGetIntegerv(GL_MAX_TEXTURE_SIZE,&mMaxTexture);
    }
    ~subtitleGpu() {
        mContext.makeCurrent(&mWindow);
        if (!mTextures.empty()) mFunctions.glDeleteTextures(GLsizei(mTextures.size()),mTextures.data());
        mFunctions.glDeleteBuffers(1,&mVbo); mFunctions.glDeleteVertexArrays(1,&mVao);
        // Both program and versioned function table must be destroyed before their context.
    }
    void draw(const std::vector<subtitleBitmap> &images, QSize size) {
        if (!mContext.makeCurrent(&mWindow)) throw std::runtime_error("字幕 OpenGL 表面不可用");
        mFunctions.glViewport(0,0,size.width(),size.height());
        mFunctions.glClearColor(0,0,0,0); mFunctions.glClear(GL_COLOR_BUFFER_BIT);
        mFunctions.glEnable(GL_BLEND); mFunctions.glBlendFunc(GL_ONE,GL_ONE_MINUS_SRC_ALPHA);
        mFunctions.glBindVertexArray(mVao); mProgram.bind();
        mProgram.setUniformValue("canvas",QVector2D(float(size.width()),float(size.height())));
        mProgram.setUniformValue("mask",0); mFunctions.glActiveTexture(GL_TEXTURE0); mFunctions.glPixelStorei(GL_UNPACK_ALIGNMENT,1);
        if (mTextures.size() > images.size()) {
            // Retaining old trailing masks would defeat the per-frame bitmap memory bound.
            mFunctions.glDeleteTextures(GLsizei(mTextures.size()-images.size()),mTextures.data()+images.size());
            mTextures.resize(images.size());
        }
        if (mTextures.size() < images.size()) {
            const auto old=mTextures.size(); mTextures.resize(images.size());
            mFunctions.glGenTextures(GLsizei(images.size()-old),mTextures.data()+old);
        }
        for (size_t i=0;i<images.size();++i) {
            const auto &image=images[i]; const auto &r=image.rect;
            if (r.width()>mMaxTexture || r.height()>mMaxTexture) throw std::runtime_error("字幕字形超过显卡纹理尺寸上限");
            mFunctions.glBindTexture(GL_TEXTURE_2D,mTextures[i]);
            mFunctions.glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
            mFunctions.glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
            mFunctions.glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
            mFunctions.glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
            mFunctions.glTexImage2D(GL_TEXTURE_2D,0,GL_R8,r.width(),r.height(),0,GL_RED,GL_UNSIGNED_BYTE,image.mask.constData());
            mProgram.setUniformValue("rect",QVector4D(float(r.x()),float(r.y()),float(r.width()),float(r.height())));
            const auto c=image.color;
            mProgram.setUniformValue("color",QVector4D(float((c>>24)&255)/255,float((c>>16)&255)/255,float((c>>8)&255)/255,float(255-(c&255))/255));
            mFunctions.glDrawArrays(GL_TRIANGLE_STRIP,0,4);
        }
        mProgram.release(); mContext.swapBuffers(&mWindow);
    }
private:
    QWindow &mWindow;
    QOpenGLContext mContext;
    QOpenGLFunctions_3_3_Core mFunctions;
    QOpenGLShaderProgram mProgram;
    GLuint mVao=0,mVbo=0;
    GLint mMaxTexture=0;
    std::vector<GLuint> mTextures;
};
}

subtitleOverlay::subtitleOverlay(QWidget *owner, std::shared_ptr<subtitleChannel> channel) : mChannel(std::move(channel)) {
    setObjectName("playbackSubtitleOverlay");
    setFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus);
    setTransientParent(owner->windowHandle());
    setSurfaceType(QSurface::OpenGLSurface);
    QSurfaceFormat format;
    format.setRenderableType(QSurfaceFormat::OpenGL); format.setVersion(3,3);
    format.setProfile(QSurfaceFormat::CoreProfile); format.setAlphaBufferSize(8); format.setSwapInterval(0);
    setFormat(format); create();
    HRGN region=CreateRectRgn(0,0,-1,-1);
    DWM_BLURBEHIND blur{}; blur.dwFlags=DWM_BB_ENABLE|DWM_BB_BLURREGION; blur.fEnable=TRUE; blur.hRgnBlur=region;
    const auto result=DwmEnableBlurBehindWindow(reinterpret_cast<HWND>(winId()),&blur);
    DeleteObject(region);
    if (FAILED(result)) throw std::runtime_error("无法启用透明字幕窗口的桌面合成");
    mThread=std::thread(&subtitleOverlay::run,this);
}

subtitleOverlay::~subtitleOverlay() {
    mChannel->stop();
    if (mThread.joinable()) mThread.join();
}

bool subtitleOverlay::hasContent() const { return mHasContent.load(); }

bool subtitleOverlay::event(QEvent *event) {
    const bool result=QWindow::event(event);
    if (event->type()==QEvent::Expose || event->type()==QEvent::ScreenChangeInternal) {
        std::lock_guard<std::mutex> guard(mChannel->mMutex);
        ++mRepaintSerial; ++mChannel->mRevision; mChannel->mWake.notify_all();
    }
    return result;
}

void subtitleOverlay::synchronize(QRect rect, bool visible) {
    visible = visible && !rect.isEmpty();
    if (visible) {
        if (geometry()!=rect) setGeometry(rect);
        if (!isVisible()) show();
    }
    {
        std::lock_guard<std::mutex> guard(mChannel->mMutex);
        const QSize pixels(qRound(width()*devicePixelRatio()),qRound(height()*devicePixelRatio()));
        if (pixels!=mPixelSize || visible!=mDrawable) {
            mPixelSize=pixels; mDrawable=visible;
            ++mChannel->mRevision; mChannel->mWake.notify_all();
        }
    }
    if (!visible && isVisible()) hide();
}

void subtitleOverlay::run() {
    std::unique_ptr<subtitleGpu> gpu;
    try {
        std::unique_ptr<subtitleEngine> engine;
        std::shared_ptr<const subtitleSource> source;
        std::vector<subtitleBitmap> images;
        quint64 previous=~quint64(0);
        quint64 oldDiscontinuity=~quint64(0);
        quint64 oldRepaint=~quint64(0);
        auto nextFrame=std::chrono::steady_clock::now();
        QSize oldSize,oldVideo;
        int oldSelected=-3;
        bool oldValid=false, oldDrawable=false;
        for (;;) {
            std::deque<std::shared_ptr<AVPacket>> packets;
            QSize size,video;
            bool valid,drawable;
            int selected;
            qint64 position;
            quint64 revision,discontinuity,repaint;
            std::shared_ptr<const subtitleSource> current;
            {
                std::unique_lock<std::mutex> lock(mChannel->mMutex);
                mChannel->mWake.wait_for(lock,std::chrono::milliseconds(33),[&]{return mChannel->mStopped || mChannel->mRevision!=previous;});
                if (mChannel->mStopped) break;
                // Coalesce full-speed updates instead of shaping once per decoded video frame.
                mChannel->mWake.wait_until(lock,nextFrame,[&]{return mChannel->mStopped;});
                if (mChannel->mStopped) break;
                nextFrame=std::chrono::steady_clock::now()+std::chrono::milliseconds(16);
                if (!mChannel->mError.isEmpty()) throw std::runtime_error(mChannel->mError.toUtf8().constData());
                revision=mChannel->mRevision;
                discontinuity=mChannel->mDiscontinuity;
                repaint=mRepaintSerial;
                if (revision==previous && (!mChannel->mValid || mChannel->mPaused || mChannel->mFullSpeed)) continue;
                previous=revision; current=mChannel->mSource;
                packets.swap(mChannel->mPackets); mChannel->mQueuedBytes=0;
                size=mPixelSize; video=mChannel->mVideoSize; drawable=mDrawable;
                valid=mChannel->mValid; position=mChannel->clockMs(); selected=mChannel->mSelected;
            }
            bool force=size!=oldSize || video!=oldVideo || valid!=oldValid || selected!=oldSelected || drawable!=oldDrawable || discontinuity!=oldDiscontinuity || repaint!=oldRepaint;
            if (current!=source) {
                engine.reset(); source=current;
                if (source && !source->tracks.isEmpty()) engine=std::make_unique<subtitleEngine>(source);
                force=true;
            }
            if (engine) for (const auto &packet:packets) engine->submit(*packet);
            if (!drawable || size.isEmpty()) { oldDrawable=false; continue; }
            if (!gpu) gpu=std::make_unique<subtitleGpu>(*this);
            bool changed=false;
            if (engine && valid && selected>=0) changed=engine->render(selected,position,size,video,force,images);
            else if (force || !images.empty()) { images.clear(); changed=true; }
            if (changed || force) {
                // Recheck discontinuities after potentially expensive font shaping: never present an old selection/seek.
                {
                    std::lock_guard<std::mutex> guard(mChannel->mMutex);
                    if (mChannel->mStopped) break;
                    if (discontinuity!=mChannel->mDiscontinuity || valid!=mChannel->mValid || size!=mPixelSize || !mDrawable) { previous=~quint64(0); continue; }
                }
                gpu->draw(images,size); mHasContent=!images.empty();
            }
            oldSize=size;oldVideo=video;oldSelected=selected;oldValid=valid;oldDrawable=drawable;oldDiscontinuity=discontinuity;oldRepaint=repaint;
        }
    } catch (const std::exception &error) {
        QSize size;
        { std::lock_guard<std::mutex> guard(mChannel->mMutex); size=mPixelSize; }
        if (gpu) { try { gpu->draw({},size); } catch (...) {} }
        mHasContent=false;
        emit unavailable(QString::fromUtf8(error.what()));
    }
    // All GL and libass objects, including context destruction, stay on this thread.
}

QT += widgets opengl
HEADERS += player/playbackPage.h player/playbackSettings.h player/homePage.h player/windowFrame.h player/playerTheme.h
SOURCES += player/playbackPage.cpp player/playbackSettings.cpp player/homePage.cpp player/windowFrame.cpp player/playerTheme.cpp
HEADERS += player/subtitleChannel.h player/subtitleEngine.h player/subtitleOverlay.h
SOURCES += player/subtitleChannel.cpp player/subtitleEngine.cpp player/subtitleOverlay.cpp
ASS_DIR = $$PWD/third_party/libass
!exists("$$ASS_DIR/include/ass/ass.h")|!exists("$$ASS_DIR/lib/ass.lib")|!exists("$$ASS_DIR/bin/libass-9.dll"): error("Missing bundled libass x64 development files")
INCLUDEPATH += "$$ASS_DIR/include"
LIBS += -L"$$ASS_DIR/lib" -lass -ldwmapi -lgdi32
HEADERS += player/softwareD3d11Renderer.h
SOURCES += player/softwareD3d11Renderer.cpp
HEADERS += player/debugOverlay.h
SOURCES += player/debugOverlay.cpp
HEADERS += player/videoDecoderQueue.h player/audioPipeline.h
SOURCES += player/videoDecoderQueue.cpp player/audioPipeline.cpp
CONFIG += c++17 windows
TARGET = WYPlayer
!win32-msvc*: error("Use a Windows MSVC x64 Qt kit")
QWK_DIR = $$PWD/third_party/qwindowkit
include($$QWK_DIR/share/QWindowKit/qmake/QWKWidgets.pri)
QMAKE_CXXFLAGS += /utf-8
DEFINES += NOMINMAX WIN32_LEAN_AND_MEAN
FFMPEG_DIR = $$(FFMPEG_DIR)
isEmpty(FFMPEG_DIR): FFMPEG_DIR = $$PWD/third_party/ffmpeg-7.1
CUDA_DIR = $$(CUDA_PATH)
!exists("$$FFMPEG_DIR/bin/avcodec-61.dll")|!exists("$$FFMPEG_DIR/include/libavutil/hwcontext_d3d12va.h"): error("Set FFMPEG_DIR to an FFmpeg 7.1 x64 shared development package")
!exists("$$CUDA_DIR/include/cuda.h"): error("Set CUDA_PATH to the CUDA Toolkit directory")
SDL_DIR = $$(SDL_DIR)
isEmpty(SDL_DIR): SDL_DIR = C:/codeRes/sdl
INCLUDEPATH += "$$FFMPEG_DIR/include" "$$CUDA_DIR/include" "$$SDL_DIR/include"
LIBS += -L"$$FFMPEG_DIR/lib" -lavformat -lavcodec -lavutil -lswresample -L"$$SDL_DIR/lib/x64" -lSDL2 \
        -L"$$CUDA_DIR/lib/x64" -lcuda -ldelayimp -ld3d11 -ld3d12 -ld3dcompiler -ld3d9 -ldxva2 -ldxgi -lopengl32 -luser32
LIBS += -lavfilter
QMAKE_LFLAGS += /DELAYLOAD:nvcuda.dll
SOURCES += player/audio.cpp \
           player/cudaGlRenderer.cpp \
           player/d3d12Renderer.cpp \
           player/direct3d.cpp \
           player/fileinput.cpp \
           player/homeBanner.cpp \
           player/library.cpp \
           player/main.cpp \
           player/mediaResources.cpp \
           player/playback.cpp \
           player/playerWindow.cpp \
           player/renderer.cpp \
           player/timelineSlider.cpp \
           player/videoScreen.cpp
HEADERS += player/audio.h \
           player/cudaGlRenderer.h \
           player/d3d12Renderer.h \
           player/direct3d.h \
           player/fileinput.h \
           player/homeBanner.h \
           player/library.h \
           player/mediaResources.h \
           player/playback.h \
           player/playerWindow.h \
           player/renderer.h \
           player/timelineSlider.h \
           player/videoScreen.h
RESOURCES += UIResources/covers.qrc
QMAKE_POST_LINK += for %F in ("$(DESTDIR_TARGET)") do copy /Y $$shell_quote($$shell_path($$SDL_DIR/lib/x64/SDL2.dll)) "%~dpFSDL2.dll"
FFMPEG_DLLS = $$files("$$FFMPEG_DIR/bin/*.dll")
for(file, FFMPEG_DLLS) {
    QMAKE_POST_LINK += $$escape_expand(\\n\\t) for %F in ("$(DESTDIR_TARGET)") do copy /Y $$shell_quote($$shell_path($$file)) "%~dpF."
}
exists("$$FFMPEG_DIR/LICENSE.txt") {
    QMAKE_POST_LINK += $$escape_expand(\\n\\t) for %F in ("$(DESTDIR_TARGET)") do copy /Y $$shell_quote($$shell_path($$FFMPEG_DIR/LICENSE.txt)) "%~dpFLICENSE-FFmpeg.txt"
}
CONFIG(debug, debug|release): QWK_SUFFIX = d
QWK_DEPLOY = $$QWK_DIR/bin/QWKCore$${QWK_SUFFIX}.dll $$QWK_DIR/bin/QWKWidgets$${QWK_SUFFIX}.dll $$QWK_DIR/LICENSE-QWindowKit.txt
for(file, QWK_DEPLOY) {
    QMAKE_POST_LINK += $$escape_expand(\\n\\t) for %F in ("$(DESTDIR_TARGET)") do copy /Y $$shell_quote($$shell_path($$file)) "%~dpF."
}
SUBTITLE_DLLS = $$files("$$PWD/third_party/libass/bin/*.dll")
for(file, SUBTITLE_DLLS) {
    QMAKE_POST_LINK += $$escape_expand(\\n\\t) for %F in (\"$(DESTDIR_TARGET)\") do copy /Y \"$$shell_path($$file)\" \"%~dpF.\"
}
QMAKE_POST_LINK += $$escape_expand(\\n\\t) for %F in (\"$(DESTDIR_TARGET)\") do xcopy /E /I /Y \"$$shell_path($$PWD/third_party/libass/licenses)\" \"%~dpFlicenses-subtitles\" >NUL

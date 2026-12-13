INCLUDEPATH += $$PWD
QT += gui-private
RESOURCES += $$PWD/probes/probes.qrc
HEADERS += $$PWD/audioTrackInfo.h $$PWD/subtitleTrackInfo.h $$PWD/subtitlePresentation.h
CORE_UNITS = playbackSession videoDecoder videoFrameQueue videoFrameAdapter videoFrameExchange dxvaBridge d3d11VideoProcessor mediaResources fileinput audio audioPipeline subtitlePipeline thumbnailReader
CORE_UNITS += cudaBridge videoRenderer videoShader d3d11PlaneRenderer d3d12VideoRenderer playbackProbe
CORE_UNITS += softwareVideoConverter
for(unit, CORE_UNITS) {
    SOURCES += $$PWD/$${unit}.cpp
    HEADERS += $$PWD/$${unit}.h
}

FFMPEG_DIR = $$(FFMPEG_DIR)
isEmpty(FFMPEG_DIR): FFMPEG_DIR = $$clean_path($$PWD/../../third_party/ffmpeg-7.1)
SDL_DIR = $$(SDL_DIR)
isEmpty(SDL_DIR): SDL_DIR = C:/codeRes/sdl
!exists("$$SDL_DIR/include/SDL_audio.h"): error("Set SDL_DIR to the SDL2 x64 development directory")
INCLUDEPATH += "$$FFMPEG_DIR/include" "$$SDL_DIR/include"
DEFINES += NOMINMAX WIN32_LEAN_AND_MEAN
LIBS += -L"$$FFMPEG_DIR/lib" -lavformat -lavcodec -lavutil -lavfilter -lswresample -lswscale -L"$$SDL_DIR/lib/x64" -lSDL2 -ld3d11 -ld3d9 -ldxva2
LIBS += -ld3d12 -ld3dcompiler -ldxgi
CUDA_DIR = $$clean_path($$(CUDA_PATH))
exists("$$CUDA_DIR/include/cudaD3D11.h"):exists("$$CUDA_DIR/lib/x64/cuda.lib") {
    DEFINES += WY_HAS_CUDA
    INCLUDEPATH += "$$CUDA_DIR/include"
    LIBS += -L"$$CUDA_DIR/lib/x64" -lcuda -ldelayimp
    QMAKE_LFLAGS += /DELAYLOAD:nvcuda.dll
}
CORE_RUNTIME = $$files("$$FFMPEG_DIR/bin/*.dll") "$$SDL_DIR/lib/x64/SDL2.dll" "$$FFMPEG_DIR/LICENSE.txt"
for(file, CORE_RUNTIME) {
    QMAKE_POST_LINK += $$escape_expand(\\n\\t) for %F in (\"$(DESTDIR_TARGET)\") do copy /Y \"$$shell_path($$file)\" \"%~dpF.\"
}

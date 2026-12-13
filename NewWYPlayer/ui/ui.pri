!versionAtLeast(QT_VERSION, 6.9.0): error("Select Desktop Qt 6.9.0 MSVC2022 64bit.")
QT += widgets gui-private
INCLUDEPATH += $$PWD

SOURCES += \
    $$PWD/demoWindow.cpp \
    $$PWD/homeBannerWidget.cpp \
    $$PWD/homePageWidget.cpp \
    $$PWD/playbackPageWidget.cpp \
    $$PWD/playbackSessionManager.cpp \
    $$PWD/playbackWindow.cpp \
    $$PWD/playbackSettingsDialog.cpp \
    $$PWD/playerTheme.cpp \
    $$PWD/titleBarWidget.cpp \
    $$PWD/videoFileSelection.cpp \
    $$PWD/videoSurfaceWidget.cpp \
    $$PWD/rhiVideoWidget.cpp \
    $$PWD/painterVideoWidget.cpp \
    $$PWD/playbackInfoWidget.cpp \
    $$PWD/subtitleWidget.cpp \
    $$PWD/playbackControlsWidget.cpp

HEADERS += \
    $$PWD/demoWindow.h \
    $$PWD/homeBannerWidget.h \
    $$PWD/homePageWidget.h \
    $$PWD/playbackPageWidget.h \
    $$PWD/playbackSessionManager.h \
    $$PWD/playbackWindow.h \
    $$PWD/playbackSettingsDialog.h \
    $$PWD/playerTheme.h \
    $$PWD/titleBarWidget.h \
    $$PWD/videoFileSelection.h \
    $$PWD/videoSurfaceWidget.h \
    $$PWD/rhiVideoWidget.h \
    $$PWD/painterVideoWidget.h \
    $$PWD/playbackInfoWidget.h \
    $$PWD/subtitleWidget.h \
    $$PWD/playbackControlsWidget.h

FORMS += \
    $$PWD/forms/demoWindow.ui \
    $$PWD/forms/homePageWidget.ui \
    $$PWD/forms/playbackPageWidget.ui \
    $$PWD/forms/playbackWindow.ui \
    $$PWD/forms/playbackSettingsDialog.ui \
    $$PWD/forms/titleBarWidget.ui \
    $$PWD/forms/videoSurfaceWidget.ui \
    $$PWD/forms/painterSurface.ui \
    $$PWD/forms/playbackInfoWidget.ui \
    $$PWD/forms/subtitleWidget.ui \
    $$PWD/forms/playbackControlsWidget.ui

HEADERS += $$PWD/timelineSlider.h
SOURCES += $$PWD/timelineSlider.cpp
HEADERS += $$PWD/timelinePreviewWidget.h
SOURCES += $$PWD/timelinePreviewWidget.cpp
FORMS += $$PWD/forms/timelinePreviewWidget.ui

win32: RC_ICONS = $$PWD/resources/icons/WYPlayer.ico

RESOURCES += \
    $$PWD/resources/designer.qrc \
    $$PWD/resources/home.qrc \
    $$PWD/resources/titleBar.qrc \
    $$PWD/resources/playbackControls.qrc

QWK_DIR = $$(QWK_DIR)
isEmpty(QWK_DIR) {
    win32-g++: error("The bundled QWindowKit uses MSVC2022 64-bit. Select the MSVC kit or set QWK_DIR to your MinGW build of QWindowKit.")
    QWK_DIR = $$clean_path($$PWD/../../third_party/qwindowkit)
}
!exists("$$QWK_DIR/share/QWindowKit/qmake/QWKWidgets.pri"): error("Set QWK_DIR to a QWindowKit installation for this Qt kit")
include("$$QWK_DIR/share/QWindowKit/qmake/QWKWidgets.pri")
win32 {
    CONFIG(debug, debug|release): QWK_SUFFIX = d
    QWK_RUNTIME = $$QWK_DIR/bin/QWKCore$${QWK_SUFFIX}.dll $$QWK_DIR/bin/QWKWidgets$${QWK_SUFFIX}.dll $$QWK_DIR/LICENSE-QWindowKit.txt
    for(file, QWK_RUNTIME) {
        QMAKE_POST_LINK += $$escape_expand(\\n\\t) for %F in (\"$(DESTDIR_TARGET)\") do copy /Y \"$$shell_path($$file)\" \"%~dpF.\"
    }
}

lessThan(QT_MAJOR_VERSION, 6): error("The bundled QWindowKit requires Qt 6. Select Desktop Qt 6.9.0 MSVC2022 64bit.")
QT += widgets
INCLUDEPATH += $$PWD

SOURCES += \
    $$PWD/demoWindow.cpp \
    $$PWD/titleBarWidget.cpp \
    $$PWD/videoSurfaceWidget.cpp \
    $$PWD/playbackInfoWidget.cpp \
    $$PWD/subtitlePlaceholderWidget.cpp \
    $$PWD/playbackControlsWidget.cpp \
    $$PWD/previewSettingsWidget.cpp

HEADERS += \
    $$PWD/demoWindow.h \
    $$PWD/titleBarWidget.h \
    $$PWD/videoSurfaceWidget.h \
    $$PWD/playbackInfoWidget.h \
    $$PWD/subtitlePlaceholderWidget.h \
    $$PWD/playbackControlsWidget.h \
    $$PWD/previewSettingsWidget.h

FORMS += \
    $$PWD/forms/demoWindow.ui \
    $$PWD/forms/titleBarWidget.ui \
    $$PWD/forms/videoSurfaceWidget.ui \
    $$PWD/forms/playbackInfoWidget.ui \
    $$PWD/forms/subtitlePlaceholderWidget.ui \
    $$PWD/forms/playbackControlsWidget.ui \
    $$PWD/forms/previewSettingsWidget.ui

RESOURCES += \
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

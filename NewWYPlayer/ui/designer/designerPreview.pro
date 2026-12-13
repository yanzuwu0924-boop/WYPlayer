CONFIG += c++17 console
TARGET = designerPreview
win32-msvc*: QMAKE_CXXFLAGS += /utf-8
INCLUDEPATH += ../..
SOURCES += main.cpp ../../playerError.cpp
include(../ui.pri)
include(../../playerCore/playerCore.pri)
DEFINES += PREVIEW_DIR=\\\"$$PWD/../resources/designer\\\"

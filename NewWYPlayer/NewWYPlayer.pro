CONFIG += c++17
TARGET = NewWYPlayer
win32-msvc*: QMAKE_CXXFLAGS += /utf-8
SOURCES += main.cpp

include($$PWD/ui/ui.pri)
include($$PWD/playerCore/playerCore.pri)

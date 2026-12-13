CONFIG += c++17
TARGET = NewWYPlayer
win32-msvc*: QMAKE_CXXFLAGS += /utf-8
SOURCES += main.cpp playerError.cpp
HEADERS += playerError.h

include($$PWD/ui/ui.pri)
include($$PWD/playerCore/playerCore.pri)

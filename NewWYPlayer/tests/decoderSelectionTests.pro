TEMPLATE = app
TARGET = decoderSelectionTests
CONFIG += c++17 console testcase
QT = core gui
win32-msvc*: QMAKE_CXXFLAGS += /utf-8
INCLUDEPATH += ..
SOURCES += decoderSelectionTests.cpp ../playerError.cpp
include(../playerCore/playerCore.pri)

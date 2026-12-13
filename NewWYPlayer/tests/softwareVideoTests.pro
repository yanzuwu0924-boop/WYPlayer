TEMPLATE = app
TARGET = softwareVideoTests
CONFIG += c++17 console testcase
QT = core gui
win32-msvc*: QMAKE_CXXFLAGS += /utf-8
INCLUDEPATH += ..
SOURCES += softwareVideoTests.cpp ../playerError.cpp
include(../playerCore/playerCore.pri)

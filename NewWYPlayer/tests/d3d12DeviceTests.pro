TEMPLATE = app
TARGET = d3d12DeviceTests
CONFIG += c++17 console testcase
QT = core gui
win32-msvc*: QMAKE_CXXFLAGS += /utf-8
INCLUDEPATH += ..
SOURCES += d3d12DeviceTests.cpp ../playerError.cpp
include(../playerCore/playerCore.pri)

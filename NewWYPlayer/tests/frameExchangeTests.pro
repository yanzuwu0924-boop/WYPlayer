TEMPLATE = app
TARGET = frameExchangeTests
CONFIG += c++17 console testcase
QT = core gui testlib
win32-msvc*: QMAKE_CXXFLAGS += /utf-8
INCLUDEPATH += ../playerCore
HEADERS += ../playerCore/videoFrameExchange.h
SOURCES += frameExchangeTests.cpp ../playerCore/videoFrameExchange.cpp

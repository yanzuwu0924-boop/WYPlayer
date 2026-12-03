include(WYPlayer.pro)
QT += testlib
CONFIG += console
CONFIG -= windows
TARGET = uiTests
SOURCES -= player/main.cpp
SOURCES += tests/uiTests.cpp
QMAKE_POST_LINK =

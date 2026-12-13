include(WYPlayer.pro)
QT += testlib
CONFIG += console
CONFIG -= windows
SOURCES -= player/main.cpp
SOURCES += tests/subtitleTests.cpp
TARGET = subtitleTests
QMAKE_POST_LINK =

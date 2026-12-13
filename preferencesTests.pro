include(WYPlayer.pro)
QT += testlib
CONFIG += console
CONFIG -= windows
TARGET = preferencesTests
SOURCES -= player/main.cpp
SOURCES += tests/preferencesTests.cpp
QMAKE_POST_LINK =

include(WYPlayer.pro)
QT += testlib
CONFIG += console
CONFIG -= windows
TARGET = threadTests
SOURCES -= player/main.cpp
SOURCES += tests/threadTests.cpp
QMAKE_POST_LINK =

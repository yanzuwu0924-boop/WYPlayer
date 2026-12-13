include(WYPlayer.pro)
QT += testlib
CONFIG += console
CONFIG -= windows
TARGET = softwareD3d11Tests
SOURCES -= player/main.cpp
SOURCES += tests/softwareD3d11Tests.cpp
LIBS += -lswscale -lgdi32
QMAKE_POST_LINK =

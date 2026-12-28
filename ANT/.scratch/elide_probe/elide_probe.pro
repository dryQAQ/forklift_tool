TEMPLATE = app
TARGET = elide_probe
QT += core gui widgets
CONFIG += console c++1z
CONFIG -= app_bundle
SOURCES += main.cpp
QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8

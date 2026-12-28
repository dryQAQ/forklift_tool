TEMPLATE = app
TARGET = perception_bridge_core_smoke
QT += core
CONFIG += console c++1z
CONFIG -= app_bundle

PKG = $$PWD/../..
INCLUDEPATH += $$PKG/include
INCLUDEPATH += $$PWD/../../../forklift_nav_deploy/include
SOURCES += \
    perception_bridge_core_smoke.cpp \
    $$PWD/../../../forklift_nav_deploy/src/bus/perception_bridge.cpp
HEADERS += $$PWD/../../../forklift_nav_deploy/include/forklift_nav_deploy/bus/perception_bridge.h
QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8

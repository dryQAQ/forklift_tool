TEMPLATE = app
TARGET = perception_contract_smoke
QT += core gui
CONFIG += console c++1z
CONFIG -= app_bundle

PKG = $$PWD/../..
INCLUDEPATH += $$PKG/include
SOURCES += \
    perception_contract_smoke.cpp \
    $$PKG/src/perception/perception_types.cpp \
    $$PKG/src/perception/perception_protocol.cpp \
    $$PKG/src/perception/perception_controller.cpp \
    $$PKG/src/perception/perception_local_store.cpp \
    $$PKG/src/storage/remote_fs.cpp
HEADERS += \
    $$PKG/include/ant_ui/perception/perception_types.h \
    $$PKG/include/ant_ui/perception/perception_protocol.h \
    $$PKG/include/ant_ui/perception/perception_controller.h \
    $$PKG/include/ant_ui/perception/perception_local_store.h
QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8

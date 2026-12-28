TEMPLATE = app
TARGET = perception_config_bundle_smoke
QT += core gui gui-private
CONFIG += console c++1z
CONFIG -= app_bundle

PKG = $$PWD/../..
INCLUDEPATH += $$PKG/include
SOURCES += \
    perception_config_bundle_smoke.cpp \
    $$PKG/src/perception/perception_config_bundle.cpp \
    $$PKG/src/storage/zip_archive.cpp \
    $$PKG/src/storage/remote_fs.cpp
HEADERS += \
    $$PKG/include/ant_ui/perception/perception_config_bundle.h \
    $$PKG/include/ant_ui/storage/zip_archive.h \
    $$PKG/include/ant_ui/storage/remote_fs.h
QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8

TEMPLATE = app
TARGET = zip_utf8_test

QT += core gui gui-private
CONFIG += console c++1z
CONFIG -= app_bundle

PKG = $$PWD/../../src/ant_ui
INCLUDEPATH += $$PKG/include

HEADERS += \
    $$PKG/include/ant_ui/storage/zip_archive.h

SOURCES += \
    main.cpp \
    $$PKG/src/storage/zip_archive.cpp

QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8

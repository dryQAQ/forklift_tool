TEMPLATE = app
TARGET = profile_probe
QT += core
CONFIG += console c++1z
CONFIG -= app_bundle

PKG = $$PWD/../../src/ant_ui
INCLUDEPATH += $$PKG/include $$PKG/third_party/yaml-cpp/include
LIBS += "$$PKG/third_party/yaml-cpp/lib/libyaml-cpp.a"
PRE_TARGETDEPS += "$$PKG/third_party/yaml-cpp/lib/libyaml-cpp.a"

SOURCES += \
    main.cpp \
    $$PKG/src/perception/perception_types.cpp \
    $$PKG/src/perception/perception_profile_store.cpp \
    $$PKG/src/storage/remote_fs.cpp
HEADERS += \
    $$PKG/include/ant_ui/perception/perception_types.h \
    $$PKG/include/ant_ui/perception/perception_profile_store.h \
    $$PKG/include/ant_ui/storage/remote_fs.h
QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8

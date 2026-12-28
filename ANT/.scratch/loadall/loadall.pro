TEMPLATE = app
TARGET = loadall
QT += core
CONFIG += console c++1z
CONFIG -= app_bundle
PKG = ../../src/ant_ui
INCLUDEPATH += $$PKG/include $$PKG/third_party/yaml-cpp/include
LIBS += "$$PKG/third_party/yaml-cpp/lib/libyaml-cpp.a"
SOURCES += loadall.cpp \
    $$PKG/src/perception/perception_types.cpp \
    $$PKG/src/perception/perception_profile_store.cpp \
    $$PKG/src/storage/remote_fs.cpp
QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8

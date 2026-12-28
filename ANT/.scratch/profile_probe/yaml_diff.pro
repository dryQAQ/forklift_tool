TEMPLATE = app
TARGET = yaml_diff
QT += core
CONFIG += console c++1z
CONFIG -= app_bundle

PKG = $$PWD/../../src/ant_ui
INCLUDEPATH += $$PKG/include $$PKG/third_party/yaml-cpp/include
LIBS += "$$PKG/third_party/yaml-cpp/lib/libyaml-cpp.a"
PRE_TARGETDEPS += "$$PKG/third_party/yaml-cpp/lib/libyaml-cpp.a"

SOURCES += yaml_diff.cpp
QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8

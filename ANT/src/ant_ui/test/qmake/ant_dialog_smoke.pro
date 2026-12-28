# ============================================================================
# AntDialog 独立冒烟工程（不依赖 GTest / CMake）
#
# 用法：
#   qmake ant_dialog_smoke.pro && mingw32-make
#   release\ant_dialog_smoke.exe [宿主+overlay 合成截图.png]
# ============================================================================
TEMPLATE = app
TARGET = ant_dialog_smoke

QT += widgets
CONFIG += console c++1z
CONFIG -= app_bundle

PKG = $$PWD/../..
INCLUDEPATH += $$PKG/include

SOURCES += \
    ant_dialog_smoke.cpp \
    $$PKG/src/ui/ant_dialog.cpp

HEADERS += \
    $$PKG/include/ant_ui/ui/ant_dialog.h

QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8

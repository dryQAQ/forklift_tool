# ============================================================================
# Esc 紧急停止冒烟工程（不依赖 GTest / CMake）
#
# 用法：
#   qmake teleop_emergency_smoke.pro CONFIG+=release
#   mingw32-make -f Makefile.Release
#   release\teleop_emergency_smoke.exe
# ============================================================================
TEMPLATE = app
TARGET = teleop_emergency_smoke

QT += widgets
CONFIG += console c++1z
CONFIG -= app_bundle

PKG = $$PWD/../..
INCLUDEPATH += $$PKG/include

SOURCES += \
    teleop_emergency_smoke.cpp \
    $$PKG/src/teleop/teleop_controller.cpp \
    $$PKG/src/teleop/teleop_encoder.cpp \
    $$PKG/src/teleop/teleop_solver.cpp

HEADERS += \
    $$PKG/include/ant_ui/teleop/teleop_controller.h \
    $$PKG/include/ant_ui/teleop/teleop_encoder.h \
    $$PKG/include/ant_ui/teleop/teleop_solver.h \
    $$PKG/include/ant_ui/teleop/teleop_types.h

QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8

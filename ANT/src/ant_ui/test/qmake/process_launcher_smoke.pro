# ============================================================================
# 进程启动器（platform/process_launcher）的冒烟工程，不依赖 GTest。
# 与 CMake 目标 ant_ui_process_launcher_smoke 等价（该目标当前未注册进 CMake）。
#
# 用法：
#   qmake process_launcher_smoke.pro && mingw32-make
#   release\process_launcher_smoke.exe        # 退出码 0 = 通过
# ============================================================================
TEMPLATE = app
TARGET = process_launcher_smoke

QT += core
CONFIG += console c++1z
CONFIG -= app_bundle

PKG = $$PWD/../..

INCLUDEPATH += $$PKG/include

SOURCES += \
    smoke.cpp \
    $$PKG/src/platform/process_launcher.cpp

HEADERS += \
    $$PKG/include/ant_ui/platform/process_launcher.h

QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8

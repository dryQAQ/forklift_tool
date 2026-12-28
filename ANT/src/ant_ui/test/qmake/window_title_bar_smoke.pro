# ============================================================================
# 自绘标题栏冒烟工程（不依赖 GTest / CMake / 显示器）
#
# 用法：
#   qmake window_title_bar_smoke.pro CONFIG+=release && mingw32-make
#   set QT_QPA_PLATFORM=offscreen && release\window_title_bar_smoke.exe
# ============================================================================
TEMPLATE = app
TARGET = window_title_bar_smoke

QT += widgets
CONFIG += console c++1z
CONFIG -= app_bundle

PKG = $$PWD/../..
INCLUDEPATH += $$PKG/include

SOURCES += \
    window_title_bar_smoke.cpp \
    $$PKG/src/ui/window_title_bar.cpp

HEADERS += \
    $$PKG/include/ant_ui/ui/window_title_bar.h

QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8

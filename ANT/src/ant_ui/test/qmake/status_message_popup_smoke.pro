# ============================================================================
# 非模态状态消息弹窗冒烟工程（不依赖 GTest / CMake）
#
# 用法：
#   qmake status_message_popup_smoke.pro CONFIG+=release
#   mingw32-make -f Makefile.Release
#   set QT_QPA_PLATFORM=offscreen
#   release\status_message_popup_smoke.exe
# ============================================================================
TEMPLATE = app
TARGET = status_message_popup_smoke

QT += widgets
CONFIG += console c++1z
CONFIG -= app_bundle

PKG = $$PWD/../..
INCLUDEPATH += $$PKG/include

SOURCES += \
    status_message_popup_smoke.cpp \
    $$PKG/src/ui/status_message_popup.cpp

HEADERS += \
    $$PKG/include/ant_ui/ui/status_message_popup.h

QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8

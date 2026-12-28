# ============================================================================
# AntMessage 画布状态消息条冒烟工程（不依赖 GTest / CMake）
#
# 用法：
#   qmake ant_message_smoke.pro CONFIG+=release && mingw32-make
#   release\ant_message_smoke.exe [截图.png]
#
# 验证：类型图标、目标底部居中、向上堆叠、最多 3 条、重复文案去重、
# 底部边距提供者（主窗口状态栏上方定位）、清空、超时清理、目标 resize 后保持居中。
# 退出码 0 = 通过。
# ============================================================================
TEMPLATE = app
TARGET = ant_message_smoke

QT += widgets
CONFIG += console c++1z
CONFIG -= app_bundle

PKG = $$PWD/../..
INCLUDEPATH += $$PKG/include

SOURCES += \
    ant_message_smoke.cpp \
    $$PKG/src/ui/ant_message.cpp \
    $$PKG/src/ui/ant_message_manager.cpp

HEADERS += \
    $$PKG/include/ant_ui/ui/ant_message.h \
    $$PKG/include/ant_ui/ui/ant_message_manager.h

RESOURCES += $$PKG/ant_ui.qrc

QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8

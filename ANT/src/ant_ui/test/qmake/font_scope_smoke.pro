# ============================================================================
# 字体配置作用域的冒烟工程（不依赖 GTest / CMake / 显示器）
#
# 用法：
#   qmake font_scope_smoke.pro && mingw32-make
#   release\font_scope_smoke.exe        # 退出码 0 = 通过
#
# 只编译纯逻辑（font_settings + config_store），可在任何有 Qt5 Widgets 的机器上跑。
# ============================================================================
TEMPLATE = app
TARGET = font_scope_smoke

QT += widgets
CONFIG += console c++1z
CONFIG -= app_bundle

PKG = $$PWD/../..

# shims/compat：config_store.cpp 依赖 header-only 的 ros/marker_array_sink.h
INCLUDEPATH += $$PKG/include $$PKG/shims/compat

SOURCES += \
    font_scope_smoke.cpp \
    $$PKG/src/view/font_settings.cpp \
    $$PKG/src/storage/config_store.cpp \
    $$PKG/src/protocol/json_text.cpp

QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8

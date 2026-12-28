# ============================================================================
# 区域站点窗口冒烟工程（不依赖 GTest / CMake / 工具可移植层）
#
# 用法（在仓库外的构建目录）：
#   qmake zone_station_dialog_smoke.pro CONFIG+=release && mingw32-make
#   set QT_QPA_PLATFORM=offscreen && release\zone_station_dialog_smoke.exe
#   （可选）zone_station_dialog_smoke.exe 区域站点窗口.png
# ============================================================================
TEMPLATE = app
TARGET = zone_station_dialog_smoke

QT += widgets
CONFIG += console c++1z
CONFIG -= app_bundle

PKG = $$PWD/../..
INCLUDEPATH += $$PKG/include

SOURCES += \
    zone_station_dialog_smoke.cpp \
    $$PKG/src/ui/zone_station_dialog.cpp \
    $$PKG/src/ui/ant_toggle_button.cpp \
    $$PKG/src/ui/ant_button.cpp \
    $$PKG/src/ui/ant_base_input.cpp \
    $$PKG/src/ui/ant_input.cpp \
    $$PKG/src/ui/ant_combo_box.cpp \
    $$PKG/src/ui/ant_dialog.cpp

HEADERS += \
    $$PKG/include/ant_ui/ui/ant_style.h \
    $$PKG/include/ant_ui/ui/ant_button.h \
    $$PKG/include/ant_ui/ui/ant_base_input.h \
    $$PKG/include/ant_ui/ui/ant_input.h \
    $$PKG/include/ant_ui/ui/ant_combo_box.h \
    $$PKG/include/ant_ui/ui/ant_dialog.h \
    $$PKG/include/ant_ui/ui/ant_toggle_button.h \
    $$PKG/include/ant_ui/ui/zone_station_dialog.h

QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8

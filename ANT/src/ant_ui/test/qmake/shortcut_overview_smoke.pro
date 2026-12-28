# ============================================================================
# 快捷键一览窗口冒烟工程（不依赖 GTest / CMake）
#
# 用法（在仓库外的构建目录）：
#   qmake shortcut_overview_smoke.pro && mingw32-make
#   set QT_QPA_PLATFORM=offscreen && release\shortcut_overview_smoke.exe
#   （可选）shortcut_overview_smoke.exe 一览窗口.png
#
# 只编译 catalog + 一览窗口与它依赖的通用弹窗外壳；窗口自带 Q_OBJECT，
# 头文件必须列入 HEADERS，否则 moc 不生成元对象（链接缺信号实现）。
# ============================================================================
TEMPLATE = app
TARGET = shortcut_overview_smoke

QT += widgets
CONFIG += console c++1z
CONFIG -= app_bundle

PKG = $$PWD/../..
INCLUDEPATH += $$PKG/include

SOURCES += \
    shortcut_overview_smoke.cpp \
    $$PKG/src/ui/shortcut_catalog.cpp \
    $$PKG/src/ui/shortcut_overview_dialog.cpp \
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
    $$PKG/include/ant_ui/ui/shortcut_catalog.h \
    $$PKG/include/ant_ui/ui/shortcut_overview_dialog.h

QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8

# 冒烟工程只登记本组件依赖；不引 HPSocket / yaml-cpp，保持可独立编译。

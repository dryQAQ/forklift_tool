# ============================================================================
# 设置窗口冒烟工程（不依赖 GTest / CMake）
#
# 用法：
#   qmake settings_dialog_smoke.pro && mingw32-make
#   release\settings_dialog_smoke.exe
#
# 只编译 ui/settings_dialog.cpp 与它依赖的通用弹窗外壳；对话框自带 Q_OBJECT，
# 必须把对应头文件列入 HEADERS，否则 moc 不生成元对象（链接缺信号实现）。
# ============================================================================
TEMPLATE = app
TARGET = settings_dialog_smoke

QT += widgets network
CONFIG += console c++1z
CONFIG -= app_bundle

PKG = $$PWD/../..
INCLUDEPATH += $$PKG/include $$PKG/shims/compat

SOURCES += \
    settings_dialog_smoke.cpp \
    $$PKG/src/protocol/json_text.cpp \
    $$PKG/src/storage/config_store.cpp \
    $$PKG/src/ui/ant_button.cpp \
    $$PKG/src/ui/ant_base_input.cpp \
    $$PKG/src/ui/ant_base_double_spin_box.cpp \
    $$PKG/src/ui/ant_combo_box.cpp \
    $$PKG/src/ui/ant_dialog.cpp \
    $$PKG/src/ui/settings_dialog.cpp \
    $$PKG/src/ui/material_progress_bar.cpp \
    $$PKG/src/ui/point_cloud_transfer_progress_dialog.cpp

HEADERS += \
    $$PKG/include/ant_ui/ui/ant_style.h \
    $$PKG/include/ant_ui/ui/ant_button.h \
    $$PKG/include/ant_ui/ui/ant_base_input.h \
    $$PKG/include/ant_ui/ui/ant_base_double_spin_box.h \
    $$PKG/include/ant_ui/ui/ant_combo_box.h \
    $$PKG/include/ant_ui/ui/ant_dialog.h \
    $$PKG/include/ant_ui/ui/settings_dialog.h \
    $$PKG/include/ant_ui/ui/material_progress_bar.h \
    $$PKG/include/ant_ui/ui/point_cloud_transfer_progress_dialog.h

QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8

# ============================================================================
# 「版本帮助」版本信息窗口独立冒烟工程（不依赖 GTest / CMake）
#
# 用法（在仓库外的构建目录）：
#   qmake about_dialog_smoke.pro && mingw32-make
#   set QT_QPA_PLATFORM=offscreen && release\about_dialog_smoke.exe
#   （可选）release\about_dialog_smoke.exe 版本帮助窗口.png
#
# 只编译 AboutDialog 及其依赖的 AntDialog / AntButton；AboutDialog 带 Q_OBJECT，
# 头文件必须列入 HEADERS 供 moc 生成元对象。
# ============================================================================
TEMPLATE = app
TARGET = about_dialog_smoke

QT += widgets
CONFIG += console c++1z
CONFIG -= app_bundle

PKG = $$PWD/../..
INCLUDEPATH += $$PKG/include

SOURCES += \
    about_dialog_smoke.cpp \
    $$PKG/src/ui/about_dialog.cpp \
    $$PKG/src/ui/ant_button.cpp \
    $$PKG/src/ui/ant_dialog.cpp

HEADERS += \
    $$PKG/include/ant_ui/ui/ant_style.h \
    $$PKG/include/ant_ui/ui/ant_button.h \
    $$PKG/include/ant_ui/ui/ant_dialog.h \
    $$PKG/include/ant_ui/ui/app_about.h \
    $$PKG/include/ant_ui/ui/app_version.h \
    $$PKG/include/ant_ui/ui/about_dialog.h

QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8

# 冒烟工程只登记本组件依赖；不引 HPSocket / yaml-cpp，保持可独立编译。

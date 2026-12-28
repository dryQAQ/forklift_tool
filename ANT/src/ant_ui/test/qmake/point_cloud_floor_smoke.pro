# ============================================================================
# 点云按楼层挑选/合并的冒烟工程（不依赖 GTest、不需要显示器、不需要 CMake）。
#
# 用法：
#   qmake point_cloud_floor_smoke.pro && mingw32-make
#   release\point_cloud_floor_smoke.exe        # 退出码 0 = 通过
#
# 只编译纯逻辑（view/point_cloud.cpp），因此可以在任何有 Qt5 Core 的机器上跑。
# ============================================================================
TEMPLATE = app
TARGET = point_cloud_floor_smoke

QT += core
CONFIG += console c++1z
CONFIG -= app_bundle

PKG = $$PWD/../..

INCLUDEPATH += $$PKG/include

SOURCES += \
    point_cloud_floor_smoke.cpp \
    $$PKG/src/view/point_cloud.cpp

QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8

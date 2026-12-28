# ============================================================================
# 点云 → XY 障碍栅格（PNG + JSON）冒烟工程
#
# 不依赖 GTest / 显示器 / CMake：
#   qmake point_cloud_grid_export_smoke.pro && mingw32-make
#   release\point_cloud_grid_export_smoke.exe
#       退出码 0 = 通过（合成点云 + 对话框默认值）
#   release\point_cloud_grid_export_smoke.exe <input.pcd> <output.png> [maxHeight] [resolution]
#       额外把真实 PCD 转成 PNG/JSON，便于现场核对。
#
# 运行前无需设置 QT_QPA_PLATFORM；程序自己切到 offscreen。
# ============================================================================
TEMPLATE = app
TARGET = point_cloud_grid_export_smoke

QT += core gui widgets
CONFIG += console c++1z
CONFIG -= app_bundle

PKG = $$PWD/../..

INCLUDEPATH += $$PKG/include
INCLUDEPATH += $$PKG/third_party/pcd2grid/include

HEADERS += \
    $$PKG/include/ant_ui/ui/ant_dialog.h \
    $$PKG/include/ant_ui/ui/point_cloud_export_dialog.h

SOURCES += \
    point_cloud_grid_export_smoke.cpp \
    $$PKG/src/view/point_cloud.cpp \
    $$PKG/src/view/point_cloud_grid_export.cpp \
    $$PKG/src/ui/ant_dialog.cpp \
    $$PKG/src/ui/point_cloud_export_dialog.cpp \
    $$PKG/third_party/pcd2grid/src/config.cpp \
    $$PKG/third_party/pcd2grid/src/pcd.cpp \
    $$PKG/third_party/pcd2grid/src/pmf.cpp \
    $$PKG/third_party/pcd2grid/src/ground.cpp \
    $$PKG/third_party/pcd2grid/src/raster.cpp \
    $$PKG/third_party/pcd2grid/src/convert.cpp \
    $$PKG/third_party/pcd2grid/src/metadata_json.cpp

QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8

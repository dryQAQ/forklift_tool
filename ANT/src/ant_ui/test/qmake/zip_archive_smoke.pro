# ============================================================================
# 地图 ZIP 归档冒烟工程（六个 JSON 条目 → 内存 zip → 读回 → 解包）
#
# 不依赖 GTest / CMake / 显示器：
#   qmake zip_archive_smoke.pro && mingw32-make
#   release\zip_archive_smoke.exe
#       退出码 0 = 通过；失败时把中文原因写到 stderr 并返回 1。
#
# 需要 QtGui 私有头（QZipReader / QZipWriter），因此 QT += gui-private；
# Ubuntu 对应包为 qtbase5-private-dev。
# ============================================================================
TEMPLATE = app
TARGET = zip_archive_smoke

QT += core gui gui-private
CONFIG += console c++1z
CONFIG -= app_bundle

PKG = $$PWD/../..

INCLUDEPATH += $$PKG/include

HEADERS += \
    $$PKG/include/ant_ui/storage/zip_archive.h

SOURCES += \
    zip_archive_smoke.cpp \
    $$PKG/src/storage/zip_archive.cpp

QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8

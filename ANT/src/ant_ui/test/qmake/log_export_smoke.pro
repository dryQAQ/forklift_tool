# ============================================================================
# 日志导出冒烟工程（配置 → 默认命名 → 后台输出缓冲 → TXT → ZIP 读回）
#
# 不依赖 GTest / CMake / 显示器：
#   qmake log_export_smoke.pro && mingw32-make
#   release\log_export_smoke.exe
#       退出码 0 = 通过；失败时把中文原因写到 stderr 并返回 1。
#
# 与 ant_ui_zip 一样需要 QtGui 私有头（QZipReader/QZipWriter），QT += gui-private。
# ============================================================================
TEMPLATE = app
TARGET = log_export_smoke

QT += core gui gui-private
CONFIG += console c++1z
CONFIG -= app_bundle

PKG = $$PWD/../..

INCLUDEPATH += $$PKG/include

HEADERS += \
    $$PKG/include/ant_ui/storage/log_export.h \
    $$PKG/include/ant_ui/storage/zip_archive.h

SOURCES += \
    log_export_smoke.cpp \
    $$PKG/src/storage/log_export.cpp \
    $$PKG/src/storage/zip_archive.cpp \
    $$PKG/src/protocol/json_text.cpp

QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8

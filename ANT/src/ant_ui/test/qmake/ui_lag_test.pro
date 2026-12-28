# ============================================================================
# GUI 卡顿观测（QCoreApplication + 定时器）的独立 qmake 工程。
# 与 CMake 目标 ant_ui_ui_lag_test 编译同一批源文件。
#
# 用法：
#   set GTEST_ROOT=<gtest 安装前缀>
#   qmake ui_lag_test.pro && mingw32-make
# ============================================================================
TEMPLATE = app
TARGET = ui_lag_test

QT += core
CONFIG += console c++1z
CONFIG -= app_bundle

PKG = $$PWD/../..

isEmpty(GTEST_ROOT) {
  GTEST_ROOT = $$(GTEST_ROOT)
}
isEmpty(GTEST_ROOT) {
  error("未设置 GTEST_ROOT：请指向 gtest 安装前缀（含 include/gtest 与 lib/libgtest.a）")
}
!exists($$GTEST_ROOT/include/gtest/gtest.h) {
  error("GTEST_ROOT 下缺 include/gtest/gtest.h：$$GTEST_ROOT")
}

INCLUDEPATH += $$PKG/include $$GTEST_ROOT/include
LIBS += -L$$GTEST_ROOT/lib -lgtest

SOURCES += \
    $$PKG/test/unit/ui_lag_monitor_test.cpp \
    $$PKG/src/ui/ui_lag_monitor.cpp

HEADERS += \
    $$PKG/include/ant_ui/ui/ui_lag_monitor.h

QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8

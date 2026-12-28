# ============================================================================
# 收帧流水线（队列 → 邮箱 → 路由）的独立 qmake 工程。
# 与 CMake 目标 ant_ui_frame_pipeline_test 编译同一批源文件。
#
# 用法：
#   set GTEST_ROOT=<gtest 安装前缀>
#   qmake frame_pipeline_test.pro && mingw32-make
# ============================================================================
TEMPLATE = app
TARGET = frame_pipeline_test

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
    $$PKG/test/unit/frame_pipeline_test.cpp \
    $$PKG/src/protocol/frame_queue.cpp \
    $$PKG/src/ui/ui_mailbox.cpp \
    $$PKG/src/ui/ui_router.cpp

QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8

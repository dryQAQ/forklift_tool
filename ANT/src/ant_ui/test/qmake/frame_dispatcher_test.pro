# ============================================================================
# 收帧解析线程的独立 qmake 工程（不经过 CMake）。
#
# 用途：在没有 CMake / 没有 GTest 系统包的机器上单独构建、运行这一条测试。
# 与 CMake 目标 ant_ui_frame_dispatcher_test 编译同一批源文件。
#
# 用法（Windows，PATH 里要有 Qt 5.12.8 mingw73_64 与 MinGW）：
#   set GTEST_ROOT=<gtest 安装前缀>       # 含 include/gtest 与 lib/libgtest.a
#   qmake frame_dispatcher_test.pro && mingw32-make
#
# GTEST_ROOT 也可用 -DGTEST_ROOT=... 传入。
# ============================================================================
TEMPLATE = app
TARGET = frame_dispatcher_test

QT += core
CONFIG += console c++1z
CONFIG -= app_bundle

# 包根目录：test/qmake -> test -> <pkg>
PKG = $$PWD/../..

isEmpty(GTEST_ROOT) {
  GTEST_ROOT = $$(GTEST_ROOT)
}
isEmpty(GTEST_ROOT) {
  error("未设置 GTEST_ROOT：请指向 gtest 安装前缀（含 include/gtest 与 lib/libgtest.a），或用 qmake GTEST_ROOT=... 传入")
}
!exists($$GTEST_ROOT/include/gtest/gtest.h) {
  error("GTEST_ROOT 下缺 include/gtest/gtest.h：$$GTEST_ROOT")
}

INCLUDEPATH += $$PKG/include $$GTEST_ROOT/include
LIBS += -L$$GTEST_ROOT/lib -lgtest

SOURCES += \
    $$PKG/test/unit/frame_dispatcher_test.cpp \
    $$PKG/src/perception/perception_protocol.cpp \
    $$PKG/src/perception/perception_types.cpp \
    $$PKG/src/protocol/frame_queue.cpp \
    $$PKG/src/protocol/frame_dispatcher.cpp \
    $$PKG/src/protocol/topic_router.cpp \
    $$PKG/src/protocol/protocol_config.cpp \
    $$PKG/src/protocol/json_text.cpp \
    $$PKG/src/debug/debug_frame_store.cpp \
    $$PKG/src/ui/ui_mailbox.cpp \
    $$PKG/src/ui/debug_mailbox.cpp

HEADERS += \
    $$PKG/include/ant_ui/protocol/frame_dispatcher.h

QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8

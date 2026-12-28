# ============================================================================
# Marker 样式冒烟工程（需求 7/8/9/15；不依赖 GTest / CMake）
#
# 用法：
#   qmake marker_style_smoke.pro && mingw32-make
#   set QT_QPA_PLATFORM=offscreen && release\marker_style_smoke.exe
#
# 只编译 Marker 生成器 + 文档模型 + 配置默认值；不链接画布/ROS，
# 因此可在无桌面、无 ROS 的交付机上运行，退出码 0 = 全部通过。
# ============================================================================
TEMPLATE = app
TARGET = marker_style_smoke

QT += widgets
CONFIG += console c++1z
CONFIG -= app_bundle

PKG = $$PWD/../..
TOOL = $$PWD/../../../forklift_nav_deploy

# shims/compat：ConfigStore 与 Marker 生成器共用 ros::param 兼容层。
INCLUDEPATH += $$PKG/include $$PKG/shims/compat $$TOOL/include

SOURCES += \
    marker_style_smoke.cpp \
    $$PKG/src/storage/config_store.cpp \
    $$PKG/src/protocol/json_text.cpp \
    $$PKG/src/view/marker_store.cpp \
    $$PKG/src/view/marker_conversion.cpp \
    $$TOOL/src/json/json_rviz_marker_builder.cpp \
    $$TOOL/src/json/json_map_document.cpp

HEADERS += \
    $$PKG/include/ant_ui/storage/config_store.h \
    $$PKG/include/ant_ui/view/marker_store.h \
    $$PKG/include/ant_ui/view/marker_conversion.h \
    $$PKG/include/ant_ui/view/marker_types.h \
    $$TOOL/include/forklift_nav_deploy/json/json_rviz_marker_builder.h \
    $$TOOL/include/forklift_nav_deploy/json/json_map_document.h

QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8

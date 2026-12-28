# ============================================================================
# 主题保存即应用的冒烟工程（不依赖 GTest / CMake / 显示器）
#
# 用法：
#   qmake theme_live_smoke.pro && mingw32-make
#   release\theme_live_smoke.exe        # 退出码 0 = 通过
#
# 只编译 GlMapView 调色板所需的最小依赖：ConfigStore + 视图几何/文字/相机。
# 对应 CMake/GTest 里的 ant_ui_map_view_smoke（MapViewSmoke.ReloadCanvasPalette*）。
# ============================================================================
TEMPLATE = app
TARGET = theme_live_smoke

QT += widgets
CONFIG += console c++1z
CONFIG -= app_bundle

PKG = $$PWD/../..

# shims/compat：config_store.cpp 依赖 header-only 的 ros/marker_array_sink.h
INCLUDEPATH += $$PKG/include $$PKG/shims/compat

SOURCES += \
    theme_live_smoke.cpp \
    $$PKG/src/view/gl_map_view.cpp \
    $$PKG/src/view/viewport_export_plan.cpp \
    $$PKG/src/view/marker_store.cpp \
    $$PKG/src/view/text_layout.cpp \
    $$PKG/src/view/stl_mesh.cpp \
    $$PKG/src/view/vehicle_image.cpp \
    $$PKG/src/view/camera.cpp \
    $$PKG/src/view/point_cloud.cpp \
    $$PKG/src/view/font_settings.cpp \
    $$PKG/src/storage/config_store.cpp \
    $$PKG/src/protocol/json_text.cpp

# 车体默认 png：默认配置会读取 qrc 里的 :/agv-6.png。
RESOURCES += $$PKG/ant_ui.qrc

# Q_OBJECT 头必须列入 HEADERS，否则 moc 不生成元对象（链接缺 vtable/信号实现）。
HEADERS += \
    $$PKG/include/ant_ui/view/map_view.h \
    $$PKG/include/ant_ui/view/gl_map_view.h

QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8

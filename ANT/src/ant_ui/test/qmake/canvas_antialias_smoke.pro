# ============================================================================
# 画布线条抗锯齿的真实帧缓冲冒烟工程（需要桌面 / GL 会话）
#
# 用法：
#   qmake canvas_antialias_smoke.pro && mingw32-make
#   release\canvas_antialias_smoke.exe        # 退出码 0 = 通过/跳过
#
# 用 grabFramebuffer() 和导出的 FBO 读真实像素，校验斜线边缘的 MSAA 灰阶，
# 能抓住“QPainter 关掉 GL_MULTISAMPLE 后没有恢复”和“导出 FBO 采样数为 0”两个回归。
# 无桌面/GL 时打印 SKIP 并退出 0，不阻塞无显示器 CI。
# ============================================================================
TEMPLATE = app
TARGET = canvas_antialias_smoke

QT += widgets
CONFIG += console c++1z
CONFIG -= app_bundle

PKG = $$PWD/../..

# shims/compat：config_store.cpp 依赖 header-only 的 ros/marker_array_sink.h
INCLUDEPATH += $$PKG/include $$PKG/shims/compat

SOURCES += \
    canvas_antialias_smoke.cpp \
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

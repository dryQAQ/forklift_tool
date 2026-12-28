# ============================================================================
# 点云导出冒烟工程（需要桌面 / GL 会话）
#
# 用法：
#   qmake viewport_export_smoke.pro && mingw32-make
#   release\viewport_export_smoke.exe
#       退出码 0 = 全部通过或环境不支持（SKIP）
#
# 覆盖：俯视按 1 m=80 px 记录范围导出、冻结范围后改实时相机不影响成图、俯视旋转
# 导出、逐瓦片 GL 渲染与 NDC 裁剪、PNG 后台原子写盘、站名/站点标记/点云图重绘、
# 画布外内容裁剪、取消不留文件、透视回退、车体导出开关（默认忽略车体）。
# ============================================================================
TEMPLATE = app
TARGET = viewport_export_smoke

QT += widgets
CONFIG += console c++1z
CONFIG -= app_bundle

PKG = $$PWD/../..
INCLUDEPATH += $$PKG/include $$PKG/shims/compat

SOURCES += \
    viewport_export_smoke.cpp \
    $$PKG/src/view/gl_map_view.cpp \
    $$PKG/src/view/viewport_export_plan.cpp \
    $$PKG/src/view/viewport_image_export_job.cpp \
    $$PKG/src/view/marker_store.cpp \
    $$PKG/src/view/text_layout.cpp \
    $$PKG/src/view/stl_mesh.cpp \
    $$PKG/src/view/vehicle_image.cpp \
    $$PKG/src/view/camera.cpp \
    $$PKG/src/view/point_cloud.cpp \
    $$PKG/src/view/font_settings.cpp \
    $$PKG/src/storage/config_store.cpp \
    $$PKG/src/protocol/json_text.cpp

RESOURCES += $$PKG/ant_ui.qrc

# Q_OBJECT 头必须列入 HEADERS，否则 moc 不生成元对象（链接缺 vtable/信号实现）。
HEADERS += \
    $$PKG/include/ant_ui/view/map_view.h \
    $$PKG/include/ant_ui/view/gl_map_view.h \
    $$PKG/include/ant_ui/view/viewport_image_export_job.h

QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8

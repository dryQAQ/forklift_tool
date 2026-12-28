# 日志服务器窗口无显示器 UI→HTTP 冒烟（当前窗口只显示日志下载；留存配置已隐藏）：
# 用 QApplication(offscreen) + 真实 LogServerDialog + 本机假日志服务，覆盖
# 仅一个日志下载页签且不创建留存页对象、登录→选车→目录→勾选→prepare→状态→
# 文件→落盘校验/断流续传/直存；留存实现另单独实例化验证管理员拒绝→读取策略→
# 提交核心四项→轮询确认→提交全部可选字段→核对 payload/生效（不属于窗口入口）。
TEMPLATE = app
TARGET = log_service_ui_smoke

QT += core gui widgets network
CONFIG += console c++1z
CONFIG -= app_bundle

PKG = $$PWD/../..

INCLUDEPATH += $$PKG/include

HEADERS += \
    $$PKG/include/ant_ui/protocol/log_service_api.h \
    $$PKG/include/ant_ui/protocol/log_service_client.h \
    $$PKG/include/ant_ui/ui/log_service_connection_widget.h \
    $$PKG/include/ant_ui/ui/log_server_settings.h \
    $$PKG/include/ant_ui/ui/log_server_dialog.h \
    $$PKG/include/ant_ui/ui/log_download_dialog.h \
    $$PKG/include/ant_ui/ui/log_retention_dialog.h

SOURCES += \
    log_service_ui_smoke.cpp \
    $$PKG/src/protocol/log_service_api.cpp \
    $$PKG/src/protocol/log_service_client.cpp \
    $$PKG/src/protocol/json_text.cpp \
    $$PKG/src/ui/log_service_connection_widget.cpp \
    $$PKG/src/ui/log_server_dialog.cpp \
    $$PKG/src/ui/log_download_dialog.cpp \
    $$PKG/src/ui/log_retention_dialog.cpp

QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8

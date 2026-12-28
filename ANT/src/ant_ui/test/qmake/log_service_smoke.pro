# 行车日志 HTTP 接口纯逻辑冒烟（不依赖 GTest/CMake/显示器）。
#   qmake log_service_smoke.pro && mingw32-make
#   release\log_service_smoke.exe
TEMPLATE = app
TARGET = log_service_smoke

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
    log_service_smoke.cpp \
    $$PKG/src/protocol/log_service_api.cpp \
    $$PKG/src/protocol/log_service_client.cpp \
    $$PKG/src/protocol/json_text.cpp \
    $$PKG/src/ui/log_service_connection_widget.cpp \
    $$PKG/src/ui/log_server_dialog.cpp \
    $$PKG/src/ui/log_download_dialog.cpp \
    $$PKG/src/ui/log_retention_dialog.cpp

QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8

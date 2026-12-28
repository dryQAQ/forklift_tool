# 行车日志 HTTP 客户端冒烟：用本机 QTcpServer 假日志服务验证 Cookie、路径前缀、
# query 编码、JSON 请求体与文件响应头。不依赖 GTest / CMake / 显示器。
TEMPLATE = app
TARGET = log_service_http_smoke

QT += core network
CONFIG += console c++1z
CONFIG -= app_bundle

PKG = $$PWD/../..

INCLUDEPATH += $$PKG/include

HEADERS += \
    $$PKG/include/ant_ui/protocol/log_service_api.h \
    $$PKG/include/ant_ui/protocol/log_service_client.h

SOURCES += \
    log_service_http_smoke.cpp \
    $$PKG/src/protocol/log_service_api.cpp \
    $$PKG/src/protocol/log_service_client.cpp

QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8

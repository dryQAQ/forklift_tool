# ============================================================================
# 区域成员字段（node_group / polygon）与名称/子类型校验独立冒烟：
# 不依赖 GTest / CMake；用法（在仓库外的构建目录）：
#   qmake zone_field_smoke.pro CONFIG+=release && mingw32-make
#   .\release\zone_field_smoke.exe
# ============================================================================
TEMPLATE = app
TARGET = zone_field_smoke
QT += core gui widgets
CONFIG += console c++1z
CONFIG -= app_bundle

TOOL = $$PWD/../../../forklift_nav_deploy
INCLUDEPATH += $$TOOL/include
DEFINES += _USE_MATH_DEFINES

SOURCES += \
    zone_field_smoke.cpp \
    $$TOOL/src/json/json_map_document.cpp \
    $$TOOL/src/json/json_map_service.cpp \
    $$TOOL/src/json/json_map_workspace.cpp \
    $$TOOL/src/json/json_curve_fit.cpp \
    $$TOOL/src/json/json_durable_io.cpp

HEADERS += \
    $$TOOL/include/forklift_nav_deploy/json/json_map_document.h \
    $$TOOL/include/forklift_nav_deploy/json/json_map_service.h \
    $$TOOL/include/forklift_nav_deploy/json/json_map_workspace.h

QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8 -Wa,-mbig-obj

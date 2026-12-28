QT += widgets
CONFIG += c++1z console
TARGET = host_check
INCLUDEPATH += . "D:/ant/1224-18.00/ANT(1)/ANT/ANT/src/ant_ui/shims/compat" "D:/ant/1224-18.00/ANT(1)/ANT/ANT/src/forklift_nav_deploy/include"
SOURCES += host.cpp "D:/ant/1224-18.00/ANT(1)/ANT/ANT/src/forklift_nav_deploy/src/ui/editor_protocol_host.cpp"
HEADERS += mock.h "D:/ant/1224-18.00/ANT(1)/ANT/ANT/src/forklift_nav_deploy/include/forklift_nav_deploy/ui/editor_protocol_host.h"
QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8

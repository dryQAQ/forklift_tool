QT = core
CONFIG += console c++17
CONFIG -= app_bundle
TEMPLATE = app
TARGET = vehicle_log_receive_smoke
ROOT = $$clean_path($$PWD/../..)
INCLUDEPATH += $$ROOT/include
HEADERS += $$ROOT/include/ant_ui/protocol/vehicle_client.h \
           $$ROOT/include/ant_ui/protocol/vehicle_log_receiver.h
SOURCES += $$PWD/vehicle_log_receive_smoke.cpp \
           $$ROOT/src/protocol/frame_codec.cpp \
           $$ROOT/src/protocol/frame_queue.cpp \
           $$ROOT/src/protocol/json_text.cpp \
           $$ROOT/src/protocol/protocol_config.cpp \
           $$ROOT/src/protocol/tcp_socket.cpp \
           $$ROOT/src/protocol/vehicle_client.cpp \
           $$ROOT/src/protocol/vehicle_log_receiver.cpp
win32 {
    DEFINES -= UNICODE _UNICODE
    QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8
    HPSOCKET = $$ROOT/third_party/hp-socket
    INCLUDEPATH += $$HPSOCKET/include
    LIBS += $$shell_quote($$HPSOCKET/lib/HPSocket4C.lib)
} else {
    HPSOCKET = $$(HPSOCKET_ROOT)
    !isEmpty(HPSOCKET) {
        INCLUDEPATH += $$HPSOCKET/include
        LIBS += -L$$HPSOCKET/lib
    }
    LIBS += -lhpsocket4c
}

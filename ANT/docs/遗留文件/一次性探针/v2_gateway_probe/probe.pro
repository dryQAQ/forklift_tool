QT = core network
CONFIG += console c++17
CONFIG -= app_bundle
TEMPLATE = app
TARGET = v2_gateway_probe

win32 {
  # 与主工程一致：链接的是 HP-Socket ANSI 版，必须去掉 mkspec 默认的 UNICODE。
  DEFINES -= UNICODE _UNICODE
  DEFINES += NOMINMAX WIN32_LEAN_AND_MEAN
}

win32-g++ {
  QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8
}

INCLUDEPATH += $$PWD/../../../include $$PWD/../../../third_party/hp-socket/include

SOURCES += main.cpp \
           $$PWD/../../../src/protocol/vehicle_client.cpp \
           $$PWD/../../../src/protocol/tcp_socket.cpp \
           $$PWD/../../../src/protocol/frame_codec.cpp \
           $$PWD/../../../src/protocol/protocol_config.cpp

HEADERS += $$PWD/../../../include/ant_ui/protocol/vehicle_client.h

win32 {
  LIBS += -L$$PWD/../../../third_party/hp-socket/lib -lHPSocket4C \
          -lws2_32 -lole32 -loleaut32 -luuid -limm32 -lwinmm -lversion
  QMAKE_POST_LINK += $$QMAKE_COPY $$shell_quote($$shell_path($$PWD/../../../third_party/hp-socket/bin/HPSocket4C.dll)) $$shell_quote($$shell_path($$OUT_PWD/release)) $$escape_expand(\\n\\t)
}

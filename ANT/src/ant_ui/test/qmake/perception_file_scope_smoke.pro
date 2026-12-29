TEMPLATE = app
TARGET = perception_file_scope_smoke
QT += core gui widgets gui-private
CONFIG += console c++1z
CONFIG -= app_bundle

PKG = $$PWD/../..
INCLUDEPATH += $$PKG/include $$PKG/third_party/yaml-cpp/include
RESOURCES += $$PKG/ant_ui.qrc
LIBS += "$$PKG/third_party/yaml-cpp/lib/libyaml-cpp.a"
PRE_TARGETDEPS += "$$PKG/third_party/yaml-cpp/lib/libyaml-cpp.a"
SOURCES += \
    perception_file_scope_smoke.cpp \
    $$PKG/src/perception/perception_types.cpp \
    $$PKG/src/perception/perception_protocol.cpp \
    $$PKG/src/perception/perception_controller.cpp \
    $$PKG/src/perception/perception_local_store.cpp \
    $$PKG/src/perception/perception_config_bundle.cpp \
    $$PKG/src/perception/perception_profile_store.cpp \
    $$PKG/src/perception/perception_cloud_stream.cpp \
    $$PKG/src/perception/perception_scene_widget.cpp \
    $$PKG/src/perception/perception_box_editor.cpp \
    $$PKG/src/perception/perception_preview.cpp \
    $$PKG/src/perception/perception_page.cpp \
    $$PKG/src/storage/remote_fs.cpp \
    $$PKG/src/storage/zip_archive.cpp \
    $$PKG/src/view/stl_mesh.cpp \
    $$PKG/src/view/vehicle_model_state.cpp
HEADERS += \
    perception_profile_fixture.h \
    $$PKG/include/ant_ui/perception/perception_types.h \
    $$PKG/include/ant_ui/perception/perception_protocol.h \
    $$PKG/include/ant_ui/perception/perception_controller.h \
    $$PKG/include/ant_ui/perception/perception_local_store.h \
    $$PKG/include/ant_ui/perception/perception_config_bundle.h \
    $$PKG/include/ant_ui/perception/perception_profile_store.h \
    $$PKG/include/ant_ui/perception/perception_scene_widget.h \
    $$PKG/include/ant_ui/perception/perception_box_editor.h \
    $$PKG/include/ant_ui/perception/perception_page.h \
    $$PKG/include/ant_ui/storage/remote_fs.h \
    $$PKG/include/ant_ui/storage/zip_archive.h \
    $$PKG/include/ant_ui/view/stl_mesh.h \
    $$PKG/include/ant_ui/view/vehicle_model_state.h
win32-g++: LIBS += -lopengl32
QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8

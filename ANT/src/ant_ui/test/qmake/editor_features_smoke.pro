# 在独立构建目录执行 qmake editor_features_smoke.pro && mingw32-make。
# 使用主程序完整的页面、菜单和资源，替换入口以便离线操作真实窗口。
include(../../ant_ui.pro)
TARGET = editor_features_smoke
CONFIG -= windows
CONFIG += console
SOURCES -= $$clean_path($$PWD/../../src/main.cpp)
SOURCES += $$PWD/editor_features_smoke.cpp

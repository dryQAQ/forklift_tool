# ============================================================================
# ant_ui —— qmake 工程（QtCreator 的 qmake kit）
#
# 目标平台：Windows 10 / 11 x64，Qt 5.12.8 mingw73_64（GCC 7.3 64 位）。
# Linux 上也可用于纯 Qt 自检，但不是交付目标。
#
# 打开方式（QtCreator）：
#   1) 方式 A（推荐）：打开 CMakeLists.txt，选 Desktop Qt 5.12.8 MinGW 64-bit
#   2) 方式 B：打开本文件 ant_ui.pro，同一 kit
#
# 依赖默认随源码包提供（third_party/），可用同名 qmake 变量覆盖：
#   qmake ANT_UI_TOOL_ROOT=... HPSOCKET_ROOT=... ant_ui.pro
#
# 源文件清单与 CMake 构建共用一份事实来源：
#   ant_ui_tool.pri 由 tools/gen_qmake_pri.py 从 cmake/ToolSources.cmake 生成。
# ============================================================================

TEMPLATE = app
TARGET = ant_ui

QT += core gui widgets network
# 地图压缩包（单个 .zip）用到 QtGui 的私有类 QZipReader / QZipWriter：
# Qt 5.12.8 的 Qt5Gui.dll 已导出这些符号，qmake 需要 gui-private 才带出私有头。
# 对应的 CMake 写法见 CMakeLists.txt 的 ant_ui_zip（Qt5Gui_PRIVATE_INCLUDE_DIRS），
# Ubuntu 需要额外安装 qtbase5-private-dev。
QT += gui-private

CONFIG += c++1z
CONFIG += warn_on

# ---------------------------------------------------------------- 依赖路径 --
isEmpty(ANT_UI_TOOL_ROOT):      ANT_UI_TOOL_ROOT = $$clean_path($$PWD/../forklift_nav_deploy)
isEmpty(HPSOCKET_ROOT):         HPSOCKET_ROOT = $$PWD/third_party/hp-socket
isEmpty(ANT_UI_YAML_CPP_ROOT):  ANT_UI_YAML_CPP_ROOT = $$PWD/third_party/yaml-cpp
isEmpty(ANT_UI_LIBYAML_ROOT):   ANT_UI_LIBYAML_ROOT = $$PWD/third_party/libyaml

# 构建产物集中在构建目录（QtCreator 的 shadow build 或命令行 qmake 的工作目录）。
# 不要写死到源码树：qmake 不会为绝对路径创建目录，也无法保证源码目录可写。

# ------------------------------------------------------------- include 路径 --
# 顺序有意义：tool_shim_win / tool_shim 必须在工具源码目录之前，
# 否则信号配置对话框会取到 POSIX 实现；compat 必须在工具之前，
# 否则 <ros/...>、<sys/file.h> 会去找系统头。
INCLUDEPATH += $$PWD/include
win32: INCLUDEPATH += $$PWD/shims/tool_shim_win
INCLUDEPATH += $$PWD/shims/tool_shim $$PWD/shims/compat $$ANT_UI_TOOL_ROOT/include
INCLUDEPATH += $$PWD/third_party/pcd2grid/include
INCLUDEPATH += $$HPSOCKET_ROOT/include
INCLUDEPATH += $$ANT_UI_YAML_CPP_ROOT/include $$ANT_UI_LIBYAML_ROOT/include

DEFINES += ANT_UI_HAVE_TOOL ANT_UI_DEPLOY_PAGE

# ------------------------------------------------------------------- 源文件 --
SOURCES += $$files($$PWD/src/*.cpp, true)
HEADERS += $$files($$PWD/include/ant_ui/*.h, true)

# 注：src/ 根目录曾放有 HP-Socket 上游实现片段（HPSocket.cpp / HPSocket4C.cpp：
# 缺少 stdafx.h、TcpServer.h 等内部头，且与导入库重复定义，不参与构建）。
# 这两个文件已归档到 docs/遗留文件/HPSocket源码片段/，不再被 $$files() 扫描。

# 窗体图标（:/logo.ico；:/logo.png 在缺 imageformats/qico.dll 时兜底）与 UI 图标资源
RESOURCES += $$PWD/ant_ui.qrc

SOURCES += $$files($$PWD/shims/tool_shim/*.cpp, true)
HEADERS += $$files($$PWD/shims/tool_shim/*.h, true)

# $$files() 只在 qmake 运行时展开：新增源文件不会改变 .pro 时间戳，QtCreator 会跳过
# qmake，导致 Makefile/object_script 里没有新目标（链接期 undefined reference）。
# 部署工具页站点/路线属性页、全局字体归一化显式列出，新增同类文件时也按此方式补一行。
SOURCES += $$PWD/src/tool/station_property_panel.cpp
HEADERS += $$PWD/include/ant_ui/tool/station_property_panel.h
# 画布底部状态消息条（部署工具页使用；$$files() 也会扫到，显式列出避免
# QtCreator 未重跑 qmake 时漏编译新文件）。
SOURCES += $$PWD/src/ui/ant_message.cpp
HEADERS += $$PWD/include/ant_ui/ui/ant_message.h
SOURCES += $$PWD/src/ui/ant_message_manager.cpp
HEADERS += $$PWD/include/ant_ui/ui/ant_message_manager.h
# 非模态状态消息弹窗：项目状态消息必须点「关闭」才消失（状态消息条保留给活动错误码）。
SOURCES += $$PWD/src/ui/status_message_popup.cpp
HEADERS += $$PWD/include/ant_ui/ui/status_message_popup.h
SOURCES += $$PWD/src/ui/material_progress_bar.cpp
HEADERS += $$PWD/include/ant_ui/ui/material_progress_bar.h
SOURCES += $$PWD/src/ui/point_cloud_transfer_progress_dialog.cpp
HEADERS += $$PWD/include/ant_ui/ui/point_cloud_transfer_progress_dialog.h
# 主窗口自绘标题栏（系统无边框窗口）。
SOURCES += $$PWD/src/ui/window_title_bar.cpp
HEADERS += $$PWD/include/ant_ui/ui/window_title_bar.h
# 操作日志窗口（AntDialog 浅色卡片 + AntInput/AntComboBox/AntButton）。
SOURCES += $$PWD/src/ui/operation_log_dialog.cpp
HEADERS += $$PWD/include/ant_ui/ui/operation_log_dialog.h
# 区域站点窗口（搜索/区域类型与子类型筛选/四列列表/高亮开关）。
SOURCES += $$PWD/src/ui/zone_station_dialog.cpp
HEADERS += $$PWD/include/ant_ui/ui/zone_station_dialog.h
SOURCES += $$PWD/src/tool/route_property_panel.cpp
HEADERS += $$PWD/include/ant_ui/tool/route_property_panel.h
SOURCES += $$PWD/src/tool/teleop_control_panel.cpp
HEADERS += $$PWD/include/ant_ui/tool/teleop_control_panel.h
SOURCES += $$PWD/src/view/font_settings.cpp
HEADERS += $$PWD/include/ant_ui/view/font_settings.h
SOURCES += $$PWD/src/ui/ant_dialog.cpp
HEADERS += $$PWD/include/ant_ui/ui/ant_dialog.h
# Ant 风格基础控件（设置窗口使用）：本地移植，去 DesignSystem / QtSvg 依赖。
SOURCES += $$PWD/src/ui/ant_button.cpp
HEADERS += $$PWD/include/ant_ui/ui/ant_button.h
SOURCES += $$PWD/src/ui/ant_base_input.cpp
HEADERS += $$PWD/include/ant_ui/ui/ant_base_input.h
# AntInput：带放大镜按钮的搜索输入框（参考 QtAntWidgets，自绘图标、无 DesignSystem/QtSvg）。
SOURCES += $$PWD/src/ui/ant_input.cpp
HEADERS += $$PWD/include/ant_ui/ui/ant_input.h
SOURCES += $$PWD/src/ui/ant_base_double_spin_box.cpp
HEADERS += $$PWD/include/ant_ui/ui/ant_base_double_spin_box.h
SOURCES += $$PWD/src/ui/ant_combo_box.cpp
HEADERS += $$PWD/include/ant_ui/ui/ant_combo_box.h
# Ant 开关（参考 QtAntWidgets 的 AntToggleButton 本地移植）。
SOURCES += $$PWD/src/ui/ant_toggle_button.cpp
HEADERS += $$PWD/include/ant_ui/ui/ant_toggle_button.h
HEADERS += $$PWD/include/ant_ui/ui/ant_style.h
HEADERS += $$PWD/include/ant_ui/ui/app_theme.h
# 感知控制台：数据/协议/会话、页面、框编辑器、本地训练与 OpenGL 场景。
# $$files() 虽会递归扫描，但显式列出可让 .pro 时间戳变化，Qt Creator 会在
# 新增模块后重新运行 qmake，避免旧 Makefile 漏掉 perception/*.o 导致链接失败。
SOURCES += $$PWD/src/perception/perception_types.cpp \
           $$PWD/src/perception/perception_protocol.cpp \
           $$PWD/src/perception/perception_controller.cpp \
           $$PWD/src/perception/perception_local_store.cpp \
           $$PWD/src/perception/perception_config_bundle.cpp \
           $$PWD/src/perception/perception_profile_store.cpp \
           $$PWD/src/perception/perception_cloud_stream.cpp \
           $$PWD/src/perception/perception_scene_widget.cpp \
           $$PWD/src/perception/perception_box_editor.cpp \
           $$PWD/src/perception/perception_preview.cpp \
           $$PWD/src/perception/perception_page.cpp
HEADERS += $$PWD/include/ant_ui/perception/perception_types.h \
           $$PWD/include/ant_ui/perception/perception_protocol.h \
           $$PWD/include/ant_ui/perception/perception_controller.h \
           $$PWD/include/ant_ui/perception/perception_local_store.h \
           $$PWD/include/ant_ui/perception/perception_config_bundle.h \
           $$PWD/include/ant_ui/perception/perception_profile_store.h \
           $$PWD/include/ant_ui/perception/perception_cloud_stream.h \
           $$PWD/include/ant_ui/perception/perception_scene_widget.h \
           $$PWD/include/ant_ui/perception/perception_box_editor.h \
           $$PWD/include/ant_ui/perception/perception_page.h
SOURCES += $$PWD/src/ui/settings_dialog.cpp
HEADERS += $$PWD/include/ant_ui/ui/settings_dialog.h
# 菜单栏「快捷键 → 快捷键一览…」：只读清单 + 单一数据源（docs/shortcuts.md §7）。
SOURCES += $$PWD/src/ui/shortcut_catalog.cpp
HEADERS += $$PWD/include/ant_ui/ui/shortcut_catalog.h
SOURCES += $$PWD/src/ui/shortcut_overview_dialog.cpp
HEADERS += $$PWD/include/ant_ui/ui/shortcut_overview_dialog.h
# 全局菜单栏的版本帮助窗口。
SOURCES += $$PWD/src/ui/about_dialog.cpp
HEADERS += $$PWD/include/ant_ui/ui/about_dialog.h
HEADERS += $$PWD/include/ant_ui/ui/app_about.h
SOURCES += $$PWD/src/ui/vehicle_file_browser_dialog.cpp
HEADERS += $$PWD/include/ant_ui/ui/vehicle_file_browser_dialog.h
# ZIP 归档（地图压缩包）：基于 Qt 私有 QZipReader/QZipWriter 的独立模块。
SOURCES += $$PWD/src/storage/zip_archive.cpp
HEADERS += $$PWD/include/ant_ui/storage/zip_archive.h
# 日志导出：logging 配置、默认命名、后台输出采集、TXT→ZIP。
SOURCES += $$PWD/src/storage/log_export.cpp
HEADERS += $$PWD/include/ant_ui/storage/log_export.h
SOURCES += $$PWD/src/protocol/vehicle_log_receiver.cpp \
           $$PWD/src/ui/vehicle_log_progress_dialog.cpp
HEADERS += $$PWD/include/ant_ui/protocol/vehicle_log_receiver.h \
           $$PWD/include/ant_ui/ui/vehicle_log_progress_dialog.h
# 未连接车体提示窗与提示控制器（启动/断开后立即提示，之后按配置间隔重复）。
SOURCES += $$PWD/src/ui/vehicle_connection_prompt_dialog.cpp
HEADERS += $$PWD/include/ant_ui/ui/vehicle_connection_prompt_dialog.h
SOURCES += $$PWD/src/ui/vehicle_connection_prompt.cpp
HEADERS += $$PWD/include/ant_ui/ui/vehicle_connection_prompt.h
SOURCES += $$PWD/src/ui/init_vehicle_pose_dialog.cpp
HEADERS += $$PWD/include/ant_ui/ui/init_vehicle_pose_dialog.h
# 车体实时信息弹窗（声光控制实时状态）与车体图标调整弹出面板。
SOURCES += $$PWD/src/ui/vehicle_realtime_info_dialog.cpp
HEADERS += $$PWD/include/ant_ui/ui/vehicle_realtime_info_dialog.h
SOURCES += $$PWD/src/ui/vehicle_icon_adjust_popup.cpp
HEADERS += $$PWD/include/ant_ui/ui/vehicle_icon_adjust_popup.h
SOURCES += $$PWD/src/tool/ndt_init_pose.cpp
HEADERS += $$PWD/include/ant_ui/tool/ndt_init_pose.h
# 橡皮擦：屏幕笔刷 → 点图像素擦除 + 局部纹理补丁 + 逐笔撤销。
SOURCES += $$PWD/src/tool/raster_eraser.cpp
HEADERS += $$PWD/include/ant_ui/tool/raster_eraser.h
SOURCES += $$PWD/src/view/vehicle_model_state.cpp
HEADERS += $$PWD/include/ant_ui/view/vehicle_model_state.h
# 车体显示模式（stl / png）：配置解析、图片加载与屏幕放置（qrc 里的 :/agv-6.png）。
SOURCES += $$PWD/src/view/vehicle_image.cpp
HEADERS += $$PWD/include/ant_ui/view/vehicle_image.h
# 点云栅格导出（pcd2grid）与导出对话框：显式列出，避免 QtCreator 未重跑
# qmake 时漏编译新文件。
SOURCES += $$PWD/src/view/point_cloud_grid_export.cpp \
           $$PWD/src/view/point_cloud_grid_export_worker.cpp
HEADERS += $$PWD/include/ant_ui/view/point_cloud_grid_export.h \
           $$PWD/include/ant_ui/view/point_cloud_grid_export_worker.h
SOURCES += $$PWD/src/ui/point_cloud_export_dialog.cpp
HEADERS += $$PWD/include/ant_ui/ui/point_cloud_export_dialog.h
# 当前视野超高清导出：尺寸规划（纯数学）与分片任务。
SOURCES += $$PWD/src/view/viewport_export_plan.cpp \
           $$PWD/src/view/viewport_image_export_job.cpp
HEADERS += $$PWD/include/ant_ui/view/viewport_export_plan.h \
           $$PWD/include/ant_ui/view/viewport_image_export_job.h
HEADERS += $$PWD/include/ant_ui/ui/app_version.h
HEADERS += $$PWD/include/ant_ui/ui/page_settings.h

# 工具可移植层（与 CMake 构建同一份清单）
include($$PWD/ant_ui_tool.pri)
SOURCES += $$ANT_UI_TOOL_PORTABLE_SOURCES
HEADERS += $$ANT_UI_TOOL_PORTABLE_HEADERS

# pcd2grid 核心库（third_party/pcd2grid，GPL-2.0-only；说明见 VENDORED.md）。
# 不使用上游 pcd2grid.pri：其中的 CONFIG += c++14 会与项目的 c++1z 冲突。
PCD2GRID_ROOT = $$PWD/third_party/pcd2grid
SOURCES += \
    $$PCD2GRID_ROOT/src/config.cpp \
    $$PCD2GRID_ROOT/src/pcd.cpp \
    $$PCD2GRID_ROOT/src/pmf.cpp \
    $$PCD2GRID_ROOT/src/ground.cpp \
    $$PCD2GRID_ROOT/src/raster.cpp \
    $$PCD2GRID_ROOT/src/convert.cpp \
    $$PCD2GRID_ROOT/src/metadata_json.cpp
HEADERS += \
    $$PCD2GRID_ROOT/include/pcd2grid/pcd2grid.h \
    $$PCD2GRID_ROOT/include/pcd2grid/version.h \
    $$PCD2GRID_ROOT/include/pcd2grid/errors.h \
    $$PCD2GRID_ROOT/include/pcd2grid/types.h \
    $$PCD2GRID_ROOT/include/pcd2grid/config.h \
    $$PCD2GRID_ROOT/include/pcd2grid/pcd.h \
    $$PCD2GRID_ROOT/include/pcd2grid/pmf.h \
    $$PCD2GRID_ROOT/include/pcd2grid/ground.h \
    $$PCD2GRID_ROOT/include/pcd2grid/raster.h \
    $$PCD2GRID_ROOT/include/pcd2grid/convert.h \
    $$PCD2GRID_ROOT/include/pcd2grid/metadata_json.h \
    $$PCD2GRID_ROOT/include/pcd2grid/qt/QtAdapter.h

# ------------------------------------------------------------ Windows 适配 --
win32 {
  # POSIX 实现换成桩：音频试听（pipe + 外部浏览器）、部署检查（st_mtim）
  SOURCES -= $$ANT_UI_TOOL_POSIX_SOURCES
  HEADERS -= $$ANT_UI_TOOL_POSIX_HEADERS

  DEFINES += ANT_UI_AUDIO_PREVIEW_UNAVAILABLE ANT_UI_DEPLOYMENT_CHECK_UNAVAILABLE
  DEFINES += NOMINMAX WIN32_LEAN_AND_MEAN

  SOURCES += $$PWD/shims/tool_shim_win/signal_audio_web_dialog_stub.cpp \
             $$PWD/shims/tool_shim_win/signal_deployment_check_stub.cpp
  HEADERS += $$PWD/shims/tool_shim_win/forklift_nav_deploy/ui/dialogs/signal_audio_web_dialog.h \
             $$PWD/shims/tool_shim_win/forklift_nav_deploy/ui/signal_deployment_check.h

  # GUI 子系统：双击不弹黑框。--selftest 的输出由 main.cpp 主动 AttachConsole。
  CONFIG += windows

  # 可执行文件图标：资源管理器、桌面快捷方式、任务栏固定项读的是 exe 里嵌的
  # RT_GROUP_ICON（不是运行期 setWindowIcon 那个），资源仍是 resources/logo.ico。
  # qmake 会给 windres 传 --include-dir=<.rc 所在目录>，所以 .rc 里写相对路径。
  # 换图标后 windres 不会自动重跑（RC 规则只依赖 .rc），tools/gen_app_icon.py
  # 生成完会 touch 一下 ant_ui.rc 触发重编。
  RC_FILE = $$PWD/resources/ant_ui.rc

  # 去掉 Qt mkspec 默认的 UNICODE：本项目链接的是 HP-Socket ANSI 版
  # （HPSocket4C.dll），C API 没有 A/W 后缀，定义 UNICODE 会把宽字符串传给
  # 窄实现（HP_Server_Start 返回 SE_INVALID_ADDRESS）。CMake 构建同样未定义。
  DEFINES -= UNICODE _UNICODE

  # 只接受 x64 工具链：现场误装 32 位 Qt 时在 qmake 阶段就失败。
  !contains(QT_ARCH, x86_64) {
    error("本项目只支持 64 位：请使用 Qt 5.12.8 mingw73_64（Windows 10/11 x64）。当前 QT_ARCH=$$QT_ARCH")
  }

  LIBS += "$$HPSOCKET_ROOT/lib/HPSocket4C.lib"
  LIBS += "$$ANT_UI_YAML_CPP_ROOT/lib/libyaml-cpp.a"
  LIBS += "$$ANT_UI_LIBYAML_ROOT/lib/libyaml.a"
  LIBS += -lws2_32 -lole32 -loleaut32 -luuid -limm32 -lwinmm -lversion

  # 静态库只写进 LIBS 时，qmake 不会把它放进 make 的依赖图：换掉 third_party 里的
  # .a 之后 QtCreator 只报 "Nothing to be done for 'first'"，不会重新链接，
  # 于是修复已经装好、可执行文件却还是旧的。显式声明依赖，换库后自动重链。
  PRE_TARGETDEPS += "$$HPSOCKET_ROOT/lib/HPSocket4C.lib"
  PRE_TARGETDEPS += "$$ANT_UI_YAML_CPP_ROOT/lib/libyaml-cpp.a"
  PRE_TARGETDEPS += "$$ANT_UI_LIBYAML_ROOT/lib/libyaml.a"

  # 运行时依赖：HPSocket4C.dll 是「加载期导入」（导入表第一条），缺了它进程
  # 根本进不到 main()，Windows 直接以 0xC0000135（STATUS_DLL_NOT_FOUND）退出，
  # QtCreator 的表现就是「程序异常结束 / crashed」。
  # QtCreator 的 Run 环境只有 Qt 和 MinGW 的 bin，不含 third_party/hp-socket/bin，
  # 所以链接后把 DLL 拷到可执行文件旁边。CMake 构建有等价的 POST_BUILD 拷贝，
  # 两条构建路径保持一致。
  debug_and_release {
    CONFIG(debug, debug|release): ANT_UI_RUNDIR = $$OUT_PWD/debug
    else:                         ANT_UI_RUNDIR = $$OUT_PWD/release
  } else {
    ANT_UI_RUNDIR = $$OUT_PWD
  }
  # 注意：cmd 的 copy 不接受正斜杠路径，必须用 shell_path 转成反斜杠。
  QMAKE_POST_LINK += $$QMAKE_COPY $$shell_quote($$shell_path($$HPSOCKET_ROOT/bin/HPSocket4C.dll)) $$shell_quote($$shell_path($$ANT_UI_RUNDIR)) $$escape_expand(\\n\\t)
}

win32-g++ {
  # 源码含中文注释与中文字面量
  QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8
  # 工具源码使用 M_PI；-std=c++17 下 MinGW 会因 __STRICT_ANSI__ 隐藏它
  QMAKE_CXXFLAGS += -D_USE_MATH_DEFINES
  # json_editor_widget.cpp 等超大翻译单元会超过 COFF 段数上限
  QMAKE_CXXFLAGS += -Wa,-mbig-obj
  # windows.h 的宏会撞工具枚举（DELETE/ERROR/ADD）与 std::min/max
  QMAKE_CXXFLAGS += -include $$shell_quote($$PWD/shims/compat/portable_prelude.h)
  # 目标机不需要 libstdc++-6.dll / libgcc_s_seh-1.dll
  QMAKE_LFLAGS += -static-libgcc -static-libstdc++
}

win32-msvc* {
  QMAKE_CXXFLAGS += /utf-8 /bigobj /permissive-
  QMAKE_CXXFLAGS += /D_USE_MATH_DEFINES
  QMAKE_CXXFLAGS += /FI$$shell_quote($$PWD/shims/compat/portable_prelude.h)
  # 注意：third_party/ 里的静态库是 MinGW 产物，MSVC 需自行提供依赖。
}

# ------------------------------------------------------------ Linux 纯 Qt --
unix:!macx {
  LIBS += -lhpsocket4c -lyaml-cpp -lyaml
}

# ------------------------------------------------------------ 去重 --
# tool_shim 的实现既在 .pri 的清单里（与 CMake 共用），又被上面的 $$files 覆盖到，
# 不去重会重复编译同一个 .cpp → 链接期 "multiple definition"。
SOURCES = $$unique(SOURCES)
HEADERS = $$unique(HEADERS)

# ------------------------------------------------------------ 输出提示 --
message("ant_ui: tool=$$ANT_UI_TOOL_ROOT")
message("ant_ui: hp-socket=$$HPSOCKET_ROOT")
message("ant_ui: yaml-cpp=$$ANT_UI_YAML_CPP_ROOT")
message("ant_ui: libyaml=$$ANT_UI_LIBYAML_ROOT")

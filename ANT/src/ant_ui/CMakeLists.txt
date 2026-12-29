cmake_minimum_required(VERSION 3.5)
project(ant_ui CXX)

# Windows：exe 文件图标由 .rc 资源编进 exe（资源文件是 resources/ant_ui.rc，
# 图标本体 resources/logo.ico）。RC 语言在建立任何 target 之前启用最稳妥：
# MinGW 用 windres，MSVC 用 rc.exe。
if(WIN32)
  enable_language(RC)
endif()

# ============================================================================
# ant_ui —— 平台无关的视图壳
#
# 同一份源码支持两种构建：
#   1) Ubuntu 开发期：在 catkin 工作区内 catkin_make --pkg ant_ui
#      （catkin 被发现时自动启用，ROS 话题名查询随之开启）
#   2) Windows / 纯 Qt：cmake -S . -B build [-G "Visual Studio 16 2019"]
#      catkin 不存在时不启用 ROS，壳只依赖 Qt + HP-Socket
# ============================================================================

# ---------------------------------------------------------------- 构建选项 --
# 交叉编译（在 Ubuntu 上产出 Windows exe）时必须跳过 catkin：
# 它是 Linux ROS 的构建系统，且会在交叉环境下尝试生成 devel/env.sh 而失败。
if(NOT CMAKE_CROSSCOMPILING)
  find_package(catkin QUIET COMPONENTS roscpp)
endif()

if(catkin_FOUND)
  set(_ant_ui_with_ros_default ON)
else()
  set(_ant_ui_with_ros_default OFF)
endif()
option(ANT_UI_WITH_ROS
  "启用 ROS 话题名查询（需要 roscpp；纯 Qt 构建请关闭）" ${_ant_ui_with_ros_default})

# ROS 关闭时即使找到了 catkin 也不能用其安装宏（catkin_install_python 依赖
# catkin_package() 初始化的上下文），因此所有 catkin 集成统一走这个条件。
if(catkin_FOUND AND ANT_UI_WITH_ROS)
  set(_ant_ui_catkin ON)
else()
  set(_ant_ui_catkin OFF)
endif()

option(ANT_UI_BUILD_TESTS "构建协议单元测试" ON)
option(ANT_UI_MSVC_STATIC_RUNTIME
  "MSVC 下静态链接 C 运行时（/MT，绿色部署无需 VC++ 运行库）" ON)

# 部署工具的可移植源码（附录 L / W0）。关闭后 ant_ui 仍是纯壳，
# 便于在工具源码尚未就位（例如单独发布壳）时构建。
option(ANT_UI_WITH_TOOL "把部署工具的可移植源码编入 ant_ui" ON)
set(ANT_UI_TOOL_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../forklift_nav_deploy"
    CACHE PATH "部署工具源码根目录（forklift_nav_deploy）")

# 随包的 Windows x64 依赖（third_party/）优先于系统包：源码包拷到 Windows 后
# 打开 CMake 即可构建，不必再配路径。现场仍可用 -D 或同名环境变量覆盖。
# 只在 MinGW 目标下启用：这些 .a 是 MinGW 静态库，Linux 本机构建与 MSVC 都不能用。
set(_ant_ui_tp_dir "${CMAKE_CURRENT_SOURCE_DIR}/third_party")
set(_ant_ui_yaml_cpp_default "")
set(_ant_ui_libyaml_default "")
if(WIN32 AND MINGW)
  if(EXISTS "${_ant_ui_tp_dir}/yaml-cpp/include/yaml-cpp/yaml.h")
    set(_ant_ui_yaml_cpp_default "${_ant_ui_tp_dir}/yaml-cpp")
  endif()
  if(EXISTS "${_ant_ui_tp_dir}/libyaml/include/yaml.h")
    set(_ant_ui_libyaml_default "${_ant_ui_tp_dir}/libyaml")
  endif()
endif()

set(ANT_UI_YAML_CPP_ROOT "${_ant_ui_yaml_cpp_default}" CACHE PATH
  "yaml-cpp 安装前缀（含 include/yaml-cpp 与 lib/libyaml-cpp.a）；默认 third_party/yaml-cpp，留空则用系统包")
set(ANT_UI_LIBYAML_ROOT "${_ant_ui_libyaml_default}" CACHE PATH
  "libyaml 安装前缀（含 include/yaml.h 与 lib/libyaml.a）；默认 third_party/libyaml，留空则用系统包")

set(ANT_UI_EMBED_BACKEND "auto" CACHE STRING
  "窗口嵌入后端：auto / x11 / none")
set_property(CACHE ANT_UI_EMBED_BACKEND PROPERTY STRINGS auto x11 none)

# -------------------------------------------------------- 编译器与标准 --
if(MSVC)
  # 源文件含中文注释，不加 /utf-8 会触发 C4819 并可能乱码。
  add_compile_options(/utf-8)
  # 工具源码使用 M_PI；MSVC 需要显式打开数学常量。
  add_compile_options(/D_USE_MATH_DEFINES)
  # /permissive- 让 MSVC 更贴近标准 C++，便于及早发现可移植性问题。
  add_compile_options(/permissive-)
  # 含大量模板实例化的翻译单元（moc、视图层）容易超过默认 65535 段上限。
  add_compile_options(/bigobj)
  # windows.h 的 min/max 宏会破坏 std::min/std::max（项目里 30+ 处）。
  add_compile_options(/DNOMINMAX /DWIN32_LEAN_AND_MEAN)
  # 与 MinGW 的 -static-libgcc/-static-libstdc++ 对齐：静态链接 CRT，
  # 目标机无需安装 VC++ Redistributable。
  if(ANT_UI_MSVC_STATIC_RUNTIME)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    message(STATUS "MSVC: 静态 CRT（绿色部署，无需 VC++ 运行库）")
  endif()
elseif(MINGW)
  add_compile_options(-std=c++17)
  # 工具源码使用 M_PI；-std=c++17 会进入 __STRICT_ANSI__，MinGW 默认隐藏 M_PI。
  add_compile_options(-D_USE_MATH_DEFINES)
  # 源码含中文注释与中文字面量：显式声明输入/执行字符集为 UTF-8，
  # 避免不同 locale 下生成乱码。
  add_compile_options(-finput-charset=UTF-8 -fexec-charset=UTF-8)
  # json_editor_widget.cpp 等超大翻译单元会超过 COFF 的 32767 段上限
  # （MSVC 等同 /bigobj）。Qt 5.12 自带的 MinGW 7.3 需要这个开关。
  add_compile_options(-Wa,-mbig-obj)
  # 静态链接 GCC 运行时，目标机不需要 libstdc++-6.dll / libgcc_s_seh-1.dll。
  set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -static-libgcc -static-libstdc++")
else()
  add_compile_options(-std=c++17)
endif()
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 交付目标只有 Windows 10/11 x64：误用 32 位 Qt / 32 位工具链时直接失败，
# 避免产出 exe 后在现场才暴露"缺 32 位 DLL"或"内存不足"。
if(WIN32 AND NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR
    "本项目只支持 64 位 Windows（Win10/Win11 x64）。当前工具链是 "
    "${CMAKE_SIZEOF_VOID_P} 字节指针，请改用 Qt 5.12.8 mingw73_64 或 x86_64 MinGW。")
endif()

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_INCLUDE_CURRENT_DIR ON)

find_package(Qt5 REQUIRED COMPONENTS Core Gui Widgets Network OpenGL)

# --------------------------------------------------------------- pcd2grid --
# 点云 → XY 障碍栅格（PNG + JSON）。随源码编入 third_party/pcd2grid
# （GPL-2.0-only，说明见该目录 VENDORED.md）；核心库不依赖 Qt，
# Qt 适配层是 header-only 的 <pcd2grid/qt/QtAdapter.h>。
set(ANT_UI_PCD2GRID_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/third_party/pcd2grid")
set(ANT_UI_PCD2GRID_SOURCES
  ${ANT_UI_PCD2GRID_ROOT}/src/config.cpp
  ${ANT_UI_PCD2GRID_ROOT}/src/pcd.cpp
  ${ANT_UI_PCD2GRID_ROOT}/src/pmf.cpp
  ${ANT_UI_PCD2GRID_ROOT}/src/ground.cpp
  ${ANT_UI_PCD2GRID_ROOT}/src/raster.cpp
  ${ANT_UI_PCD2GRID_ROOT}/src/convert.cpp
  ${ANT_UI_PCD2GRID_ROOT}/src/metadata_json.cpp)
add_library(ant_ui_pcd2grid STATIC ${ANT_UI_PCD2GRID_SOURCES})
add_library(ant_ui::pcd2grid ALIAS ant_ui_pcd2grid)
target_include_directories(ant_ui_pcd2grid PUBLIC ${ANT_UI_PCD2GRID_ROOT}/include)
target_compile_features(ant_ui_pcd2grid PUBLIC cxx_std_14)
set_target_properties(ant_ui_pcd2grid PROPERTIES
  CXX_STANDARD 14
  CXX_STANDARD_REQUIRED ON
  CXX_EXTENSIONS OFF)

# 交叉编译到 Windows 时，Qt 包里的 moc.exe / uic.exe / rcc.exe 是 Windows 程序，
# 无法在 Linux 上执行。moc 生成的是纯 C++ 文本、且与 Qt 版本一一对应，
# 因此用宿主机同版本的 moc 代替（本机必须装 qtbase5-dev，版本需一致）。
# 注意：目标平台是 Windows 时 WIN32 为真，所以不能用 NOT WIN32 判断宿主。
if(CMAKE_CROSSCOMPILING AND NOT CMAKE_HOST_WIN32)
  foreach(_tool moc uic rcc)
    find_program(HOST_${_tool} NAMES ${_tool})
    if(NOT HOST_${_tool})
      message(FATAL_ERROR
        "交叉编译需要宿主机 ${_tool}（apt install qtbase5-dev），未找到。")
    endif()
  endforeach()
  execute_process(COMMAND ${HOST_moc} -v OUTPUT_VARIABLE _moc_version)
  message(STATUS "宿主机 moc: ${HOST_moc}  (${_moc_version})")

  foreach(_pair "moc;moc" "uic;uic" "rcc;rcc")
    list(GET _pair 0 _name)
    list(GET _pair 1 _target)
    if(TARGET Qt5::${_target})
      set_property(TARGET Qt5::${_target} PROPERTY IMPORTED_LOCATION "${HOST_${_name}}")
      set_property(TARGET Qt5::${_target} PROPERTY IMPORTED_LOCATION_RELEASE "${HOST_${_name}}")
      set_property(TARGET Qt5::${_target} PROPERTY IMPORTED_LOCATION_DEBUG "${HOST_${_name}}")
      get_property(_now TARGET Qt5::${_target} PROPERTY IMPORTED_LOCATION)
      message(STATUS "Qt5::${_target} -> ${_now}")
    endif()
  endforeach()
endif()

# --------------------------------------------------------------- ZIP 归档 --
# 地图压缩包（本机与车体都只落盘一个 .zip）。实现基于 QtGui 的私有类
# QZipReader / QZipWriter：Qt 5.12.8 的 Qt5Gui.dll 已导出这些符号。
#
# 私有头需要 Qt 的 private include 目录（Qt5Gui_PRIVATE_INCLUDE_DIRS）；Ubuntu
# 上由 qtbase5-private-dev 提供（只用 qtbase5-dev 时缺 qzipreader_p.h）。
# qmake 侧对应 `QT += gui-private`（见 ant_ui.pro）。
set(ANT_UI_ZIP_SOURCES
  src/storage/zip_archive.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/storage/zip_archive.h)
if(NOT Qt5Gui_PRIVATE_INCLUDE_DIRS)
  message(FATAL_ERROR
    "QtGui 私有头不可用（Qt5Gui_PRIVATE_INCLUDE_DIRS 为空）。\n"
    "地图压缩包需要 QZipReader/QZipWriter：\n"
    "  Ubuntu：apt install qtbase5-private-dev\n"
    "  Windows：使用官方 Qt 5.12.8 mingw73_64（自带私有头）")
endif()
# 私有头的实际路径是 <QtGui/5.12.8>/QtGui/private/qzipreader_p.h：
# Qt5Gui_PRIVATE_INCLUDE_DIRS 里既有 <...>/include/QtGui/5.12.8，也有
# <...>/include/QtGui/5.12.8/QtGui，因此按带前缀的相对路径查找。
find_path(ANT_UI_QZIPREADER_HEADER QtGui/private/qzipreader_p.h
  HINTS ${Qt5Gui_PRIVATE_INCLUDE_DIRS}
  NO_DEFAULT_PATH)
find_path(ANT_UI_QZIPWRITER_HEADER QtGui/private/qzipwriter_p.h
  HINTS ${Qt5Gui_PRIVATE_INCLUDE_DIRS}
  NO_DEFAULT_PATH)
if(NOT ANT_UI_QZIPREADER_HEADER OR NOT ANT_UI_QZIPWRITER_HEADER)
  message(FATAL_ERROR
    "未找到 Qt 私有头 qzipreader_p.h / qzipwriter_p.h。\n"
    "Ubuntu：apt install qtbase5-private-dev；"
    "Windows：请使用官方 Qt 5.12.8 mingw73_64。")
endif()
add_library(ant_ui_zip STATIC ${ANT_UI_ZIP_SOURCES})
add_library(ant_ui::zip ALIAS ant_ui_zip)
target_include_directories(ant_ui_zip PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_include_directories(ant_ui_zip PRIVATE ${Qt5Gui_PRIVATE_INCLUDE_DIRS})
target_link_libraries(ant_ui_zip PUBLIC Qt5::Gui)
set_target_properties(ant_ui_zip PROPERTIES AUTOMOC ON)
message(STATUS "ZIP 归档: QZipReader=${ANT_UI_QZIPREADER_HEADER}")

# ------------------------------------------------------------ HP-Socket --
# 查找顺序：显式 -DHPSOCKET_ROOT > 环境变量 HPSOCKET_ROOT > third_party/hp-socket
if(NOT HPSOCKET_ROOT)
  if(DEFINED ENV{HPSOCKET_ROOT})
    set(HPSOCKET_ROOT "$ENV{HPSOCKET_ROOT}")
  else()
    set(HPSOCKET_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/third_party/hp-socket")
  endif()
endif()
set(HPSOCKET_ROOT "${HPSOCKET_ROOT}" CACHE PATH "HP-Socket 根目录")

# MinGW 的 find_library 默认只找 .a/.dll.a；HP-Socket 官方 Windows SDK 是 .lib，
# 但导入库格式与 COFF 兼容，MinGW 可以直接链接。
if(MINGW)
  list(APPEND CMAKE_FIND_LIBRARY_SUFFIXES .lib)
endif()

find_path(HPSOCKET_INCLUDE_DIR hpsocket/HPSocket.h
  HINTS "${HPSOCKET_ROOT}/include" /usr/local/include)
# 优先 C API（hpsocket4c）：ABI 与编译器无关，MinGW 与 MSVC 都能直接链接。
# 用独立的缓存变量查询，避免旧的 HPSOCKET_LIBRARY 缓存值（C++ 版）继续生效。
# 名称要覆盖三种命名：Linux（libhpsocket4c.so）、MinGW（libhpsocket4c.dll.a）、
# Windows SDK（HPSocket4C.lib）。
find_library(HPSOCKET4C_LIBRARY NAMES hpsocket4c HPSocket4C hpsocket4c_static
  HINTS "${HPSOCKET_ROOT}/lib"
        "${HPSOCKET_ROOT}/lib/x64"
        "${HPSOCKET_ROOT}/Lib/HPSocket4C/x64"
        /usr/local/lib)
find_library(HPSOCKET_CPP_LIBRARY NAMES hpsocket HPSocket
  HINTS "${HPSOCKET_ROOT}/lib"
        "${HPSOCKET_ROOT}/lib/x64"
        "${HPSOCKET_ROOT}/Lib/HPSocket/x64"
        /usr/local/lib)

# 注意：**不要**复用/覆盖名为 HPSOCKET_LIBRARY 的缓存变量。
# 同一 catkin 构建目录里 forklift_nav_deploy 也用这个名字，但它需要 C++ 版
# （libhpsocket.so，供 CTcpServer）；ant_ui 用的是 C API（libhpsocket4c.so）。
# 共用一个缓存变量会导致工具链接到 C API 库，出现
# `undefined reference to HP_Create_TcpServer` 这类诡异错误。
if(HPSOCKET4C_LIBRARY)
  set(ANT_UI_HPSOCKET_LIBRARY "${HPSOCKET4C_LIBRARY}" CACHE FILEPATH "ant_ui 用 HP-Socket 库" FORCE)
  set(HPSOCKET_VARIANT "hpsocket4c (C API)")
elseif(HPSOCKET_CPP_LIBRARY)
  set(ANT_UI_HPSOCKET_LIBRARY "${HPSOCKET_CPP_LIBRARY}" CACHE FILEPATH "ant_ui 用 HP-Socket 库" FORCE)
  set(HPSOCKET_VARIANT "hpsocket (C++)")
endif()
set(HPSOCKET_LIBRARY "${ANT_UI_HPSOCKET_LIBRARY}")

if(NOT HPSOCKET_INCLUDE_DIR OR NOT ANT_UI_HPSOCKET_LIBRARY)
  message(FATAL_ERROR
    "未找到 HP-Socket。请设置 -DHPSOCKET_ROOT=<路径> 或环境变量 HPSOCKET_ROOT")
endif()
message(STATUS "HP-Socket: ${HPSOCKET_LIBRARY}  [${HPSOCKET_VARIANT}]")

# 仅 Linux 发行库存在 SONAME 不一致问题（文件名 libhpsocket.so，SONAME .so.6）。
# Windows 直接使用导入库 + hpsocket.dll，无需符号链接。
if(UNIX AND NOT APPLE)
  get_filename_component(HPSOCKET_LIB_DIR "${HPSOCKET_LIBRARY}" DIRECTORY)
  set(HPSOCKET_RUNTIME_DIR "${CMAKE_BINARY_DIR}/hpsocket-runtime")
  file(MAKE_DIRECTORY "${HPSOCKET_RUNTIME_DIR}")

  # 发行库文件名与 SONAME 不一致（libhpsocket4c.so vs libhpsocket4c.so.6），
  # 这里按实际文件名派生软链，不再写死。
  get_filename_component(_hps_name "${HPSOCKET_LIBRARY}" NAME)
  foreach(hpsocket_alias ${_hps_name}.6 ${_hps_name})
    if(NOT EXISTS "${HPSOCKET_RUNTIME_DIR}/${hpsocket_alias}")
      execute_process(COMMAND ${CMAKE_COMMAND} -E create_symlink
        "${HPSOCKET_LIBRARY}" "${HPSOCKET_RUNTIME_DIR}/${hpsocket_alias}"
        ERROR_QUIET)
    endif()
  endforeach()
endif()

# -------------------------------------------------------- 嵌入后端选择 --
if(ANT_UI_EMBED_BACKEND STREQUAL "auto")
  if(WIN32)
    # Win32 后端尚未实现：先走占位降级，保证 Windows 能编译运行。
    set(_ant_ui_embed "none")
  else()
    find_package(X11)
    if(X11_FOUND)
      set(_ant_ui_embed "x11")
    else()
      set(_ant_ui_embed "none")
    endif()
  endif()
else()
  set(_ant_ui_embed "${ANT_UI_EMBED_BACKEND}")
endif()
message(STATUS "嵌入后端: ${_ant_ui_embed}")

# catkin_package() 必须在声明任何 add_executable/add_library 之前调用，
# 否则 devel 空间的输出目录不会被配置，产物会落到 build/ 而非 devel/lib/<pkg>/。
if(_ant_ui_catkin)
  catkin_package()
endif()

# -------------------------------------------------------------- 源文件 --
# 协议层：零平台依赖，Windows / Linux 共用。
set(ANT_UI_PROTOCOL_SOURCES
  src/protocol/frame_codec.cpp
  src/protocol/frame_queue.cpp
  src/protocol/frame_dispatcher.cpp
  src/protocol/topic_router.cpp
  src/protocol/file_payload.cpp
  src/protocol/file_service_client.cpp
  src/protocol/message_dispatcher.cpp
  src/protocol/protocol_config.cpp
  src/protocol/json_text.cpp
  src/protocol/tcp_socket.cpp
  src/protocol/vehicle_server.cpp
  src/protocol/vehicle_client.cpp
  src/protocol/vehicle_log_receiver.cpp
  src/protocol/link_health.cpp
  src/protocol/topic_filter.cpp
  src/protocol/remote_file_cache.cpp
  src/protocol/remote_file_fetcher.cpp
  # 行车日志 HTTP 接口（下载 / 留存配置）：纯逻辑 + 异步 QNetworkAccessManager 客户端。
  src/protocol/log_service_api.cpp
  src/protocol/log_service_client.cpp
)

# 平台层
set(ANT_UI_PLATFORM_SOURCES
  src/platform/process_launcher.cpp
  src/platform/window_embedder.cpp
  # x11_window_finder 在非 X11 平台内部走 #if 回退分支，始终参与编译。
  src/platform/x11_window_finder.cpp
)

# 视图层
set(ANT_UI_UI_SOURCES
  src/main.cpp
  src/main_window.cpp
  src/teleop/teleop_solver.cpp
  src/teleop/teleop_encoder.cpp
  src/teleop/teleop_controller.cpp
  src/ui/ant_message.cpp
  src/ui/ant_message_manager.cpp
  # 项目状态消息：非模态悬浮弹窗，必须点关闭才消失；ant_message 保留给活动错误码。
  src/ui/status_message_popup.cpp
  src/ui/material_progress_bar.cpp
  src/ui/point_cloud_transfer_progress_dialog.cpp
  src/ui/vehicle_log_progress_dialog.cpp
  # 主窗口自绘标题栏（系统无边框窗口）。
  src/ui/window_title_bar.cpp
  # 操作日志窗口（AntDialog 浅色卡片 + 搜索/过滤/复制/清空）。
  src/ui/operation_log_dialog.cpp
  # 区域站点窗口（搜索/类型与子类型筛选/四列列表/高亮开关）。
  src/ui/zone_station_dialog.cpp
  src/ui/ant_toggle_button.cpp
  src/ui/ant_button.cpp
  src/ui/ant_base_input.cpp
  src/ui/ant_input.cpp
  src/ui/ant_base_double_spin_box.cpp
  src/ui/ant_combo_box.cpp
  src/ui/module_window.cpp
  src/ui/deployment_page.cpp
  src/ui/ant_dialog.cpp
  src/ui/settings_dialog.cpp
  # 菜单栏「快捷键 → 快捷键一览…」：只读清单 + 单一数据源（docs/shortcuts.md §7）
  src/ui/shortcut_catalog.cpp
  src/ui/shortcut_overview_dialog.cpp
  # 全局菜单栏的版本帮助窗口
  src/ui/about_dialog.cpp
  src/ui/vehicle_file_browser_dialog.cpp
  # 未连接车体的提示窗与提示控制器（启动/断开后立即提示，之后按配置间隔重复）
  src/ui/vehicle_connection_prompt_dialog.cpp
  src/ui/vehicle_connection_prompt.cpp
  # 行车日志：入口/登录公共控件、下载窗口、留存配置窗口（主动调用 HTTP，不走网关）。
  src/ui/log_service_connection_widget.cpp
  src/ui/log_server_dialog.cpp
  src/ui/log_download_dialog.cpp
  src/ui/log_retention_dialog.cpp
  src/ui/ui_mailbox.cpp
  src/ui/debug_mailbox.cpp
  src/ui/ui_router.cpp
  src/ui/ui_lag_monitor.cpp
  src/debug/debug_frame_store.cpp
  src/ui/tool1_debug_page.cpp
  src/ui/point_cloud_export_dialog.cpp
)

# 视图层：相机与 Marker 状态与 GL 无关，可单独单测。
set(ANT_UI_VIEW_SOURCES
  src/view/camera.cpp
  src/view/marker_store.cpp
  src/view/text_layout.cpp
  src/view/ruler_ticks.cpp
  src/view/stl_mesh.cpp
  src/view/vehicle_image.cpp
  src/view/vehicle_model_state.cpp
  src/view/gl_map_view.cpp
  src/view/map_view_window.cpp
  src/view/point_cloud.cpp
  src/view/point_cloud_worker.cpp
  src/view/point_cloud_grid_export.cpp
  src/view/point_cloud_grid_export_worker.cpp
  src/view/viewport_export_plan.cpp
  src/view/viewport_image_export_job.cpp
  src/storage/remote_vehicle_fs.cpp
  # 日志导出：logging 配置、命名格式、后台输出缓冲与 TXT→ZIP。
  src/storage/log_export.cpp
)

# 感知控制台：纯 Qt 数据/会话 + 原生 OpenGL 场景，不引入 ROS/RViz/PCL。
# qmake 侧由 src/*.cpp 的递归通配自动包含；新增文件仍应同步更新这份清单。
set(ANT_UI_PERCEPTION_SOURCES
  src/perception/perception_types.cpp
  src/perception/perception_protocol.cpp
  src/perception/perception_controller.cpp
  src/perception/perception_cloud_stream.cpp
  src/perception/perception_scene_widget.cpp
  src/perception/perception_box_editor.cpp
  src/perception/perception_preview.cpp
  src/perception/perception_page.cpp
  src/perception/perception_local_store.cpp
  src/perception/perception_config_bundle.cpp
  src/perception/perception_profile_store.cpp
)

set(ANT_UI_SOURCES ${ANT_UI_UI_SOURCES} ${ANT_UI_PROTOCOL_SOURCES} ${ANT_UI_PLATFORM_SOURCES}
    ${ANT_UI_VIEW_SOURCES} ${ANT_UI_PERCEPTION_SOURCES})
# 窗口/任务栏图标资源（qmake 侧在 ant_ui.pro 的 RESOURCES 中列出同一文件）
list(APPEND ANT_UI_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/ant_ui.qrc)

file(GLOB ANT_UI_HEADERS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}"
  "include/ant_ui/*.h"
  "include/ant_ui/*/*.h")

# ------------------------------------------------- 工具可移植层（W0） --
# 把部署工具的地图业务层原样编进 ant_ui：不改工具一行源码，
# 只通过 compat/ 提供 ROS 数据结构的等价定义。
# 详见 plan/2026-11-16-ant_ui跨平台与集成架构方案.md 附录 L。
set(ANT_UI_TOOL_AVAILABLE OFF)
if(ANT_UI_WITH_TOOL)
  if(EXISTS "${ANT_UI_TOOL_ROOT}/include/forklift_nav_deploy/core/map_data.h")
    set(ANT_UI_TOOL_SHIM_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/shims/tool_shim)
    include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/ToolSources.cmake)

    # 部署工具页面只保留 **JSON v2** 版本：工具里的 TXT 编辑链路已废弃，不再吸收。
    # 源码可能不存在（例如只同步了部分源码），缺少时不影响构建。
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/src/tool/json_editor_page.cpp)
      set(ANT_UI_DEPLOY_PAGE_AVAILABLE ON)
      message(STATUS "部署工具页面: 工具编辑器原码（json_editor_page.cpp）")
    else()
      set(ANT_UI_DEPLOY_PAGE_AVAILABLE OFF)
      message(STATUS "部署工具页面: 跳过（json_editor_page.cpp 不存在）")
    endif()

    # Windows 上剔除 POSIX 专属实现（必须在 add_library 之前）。
    # 条件用 WIN32 而不是 CMAKE_CROSSCOMPILING：Windows 本机 MinGW/MSVC
    # 与 Linux→Windows 交叉编译必须走同一条分支。
    #   mp3_file_io.cpp —— 用 st_mtim/st_ctim（timespec）与 ffprobe，仅被音频试听调用
    set(ANT_UI_TOOL_POSIX_ONLY_SOURCES
      ${ANT_UI_TOOL_ROOT}/src/ui/mp3_file_io.cpp
      ${ANT_UI_TOOL_ROOT}/src/ui/signal_audio_web_session.cpp
      ${ANT_UI_TOOL_ROOT}/src/ui/dialogs/signal_audio_web_dialog.cpp
      # 用 struct stat 的 st_mtim/st_ctim（POSIX timespec），MinGW 没有
      ${ANT_UI_TOOL_ROOT}/src/ui/signal_deployment_check.cpp)
    if(WIN32)
      list(REMOVE_ITEM ANT_UI_TOOL_PORTABLE_SOURCES ${ANT_UI_TOOL_POSIX_ONLY_SOURCES})
      message(STATUS "Windows：已剔除 POSIX 专属源文件：mp3_file_io / signal_audio_web_* / signal_deployment_check")
    endif()

    # Windows 上部分实现要换成桩：
    #   signal_audio_web_dialog（POSIX 管道） / signal_deployment_check（st_mtim）
    # 桩头必须排在工具 include 之前，因此目录在 add_library 之前就确定。
    if(WIN32)
      set(ANT_UI_TOOL_SHIM_WIN_INCLUDE ${CMAKE_CURRENT_SOURCE_DIR}/shims/tool_shim_win)
      # 被剔除实现的 moc 头也要移除，否则 moc 生成引用 → 链接缺符号
      list(REMOVE_ITEM ANT_UI_TOOL_PORTABLE_HEADERS
        ${ANT_UI_TOOL_ROOT}/include/forklift_nav_deploy/ui/signal_audio_web_session.h
        ${ANT_UI_TOOL_ROOT}/include/forklift_nav_deploy/ui/dialogs/signal_audio_web_dialog.h
        ${ANT_UI_TOOL_ROOT}/include/forklift_nav_deploy/ui/signal_deployment_check.h)
    endif()

    # ---- emoji（非 BMP 字符）清理 ----
    # Qt5 的字形回退在 wine 的字体后端遇到 emoji 会崩溃，真 Windows 上通常也只显示
    # 方块。日志标题已改为纯文本「操作日志」，这里保留构建期清理以防后续回归。
    # 注意：副本在 configure 阶段生成，修改 editor_log_widget.cpp 后需重新 configure。
    include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/StripNonBmp.cmake)
    set(_emoji_patch_dir ${CMAKE_CURRENT_BINARY_DIR}/tool_patched)
    strip_non_bmp(
      ${ANT_UI_TOOL_ROOT}/src/ui/editor_log_widget.cpp
      ${_emoji_patch_dir}/editor_log_widget.cpp)
    list(REMOVE_ITEM ANT_UI_TOOL_PORTABLE_SOURCES
      ${ANT_UI_TOOL_ROOT}/src/ui/editor_log_widget.cpp)
    list(APPEND ANT_UI_TOOL_PORTABLE_SOURCES ${_emoji_patch_dir}/editor_log_widget.cpp)
    message(STATUS "已清理 UI 文本中的 emoji（editor_log_widget.cpp）")

    add_library(ant_ui_tool_portable STATIC
      ${ANT_UI_TOOL_PORTABLE_SOURCES}
      ${ANT_UI_TOOL_PORTABLE_HEADERS})

    # compat 必须排在工具 include 之前：让 <ros/...>、<visualization_msgs/...>
    # 解析到无 ROS 的最小定义，而不是系统里可能存在的 ROS 头文件。
    # tool_shim 提供 RvizEmbedWidget 的薄适配类（转发给 IMapView），
    # 放在工具 include 之前，使 handler 的 #include 解析到替身而非 rviz 实现。
    set(_ant_ui_tool_shim_dirs ${CMAKE_CURRENT_SOURCE_DIR}/shims/tool_shim)
    if(ANT_UI_TOOL_SHIM_WIN_INCLUDE)
      list(PREPEND _ant_ui_tool_shim_dirs ${ANT_UI_TOOL_SHIM_WIN_INCLUDE})
    endif()
    target_include_directories(ant_ui_tool_portable PUBLIC
      ${_ant_ui_tool_shim_dirs}
      ${CMAKE_CURRENT_SOURCE_DIR}/shims/compat
      ${ANT_UI_TOOL_ROOT}/include)
    # 画布/点云替身里会 include ant_ui 的视图头（GlMapView），因此需要它。
    target_include_directories(ant_ui_tool_portable PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/include)

    target_link_libraries(ant_ui_tool_portable PUBLIC Qt5::Widgets)

    # 画布替身（RvizEmbedWidget → GlMapView）与点云替身：
    # RvizEmbedWidget 的实现在这里，工具源码（json_editor_widget / handler /
    # marker 发布器）引用它的符号，所以这两个库要被同时链接：
    #   链接顺序必须是 ant_ui_tool_portable 在前。
    add_library(ant_ui_tool_canvas STATIC
      ${CMAKE_CURRENT_SOURCE_DIR}/shims/tool_shim/rviz_embed_widget_compat.cpp
      ${CMAKE_CURRENT_SOURCE_DIR}/shims/tool_shim/point_cloud_manager_compat.cpp
      ${CMAKE_CURRENT_SOURCE_DIR}/shims/tool_shim/editor_point_cloud_controller_compat.cpp
      ${CMAKE_CURRENT_SOURCE_DIR}/shims/tool_shim/forklift_nav_deploy/ui/rviz_embed_widget.h
      ${CMAKE_CURRENT_SOURCE_DIR}/shims/tool_shim/forklift_nav_deploy/ui/editor_point_cloud_controller.h
      ${CMAKE_CURRENT_SOURCE_DIR}/shims/tool_shim/forklift_nav_deploy/point_cloud/point_cloud_manager.h)
    target_include_directories(ant_ui_tool_canvas PUBLIC
      ${CMAKE_CURRENT_SOURCE_DIR}/shims/compat
      ${_ant_ui_tool_shim_dirs}
      ${CMAKE_CURRENT_SOURCE_DIR}/include
      ${ANT_UI_TOOL_ROOT}/include)
    target_link_libraries(ant_ui_tool_canvas PUBLIC Qt5::Widgets)
    if(MSVC)
      target_compile_options(ant_ui_tool_canvas PRIVATE
        /FI${CMAKE_CURRENT_SOURCE_DIR}/shims/compat/portable_prelude.h)
    else()
      target_compile_options(ant_ui_tool_canvas PRIVATE
        -include ${CMAKE_CURRENT_SOURCE_DIR}/shims/compat/portable_prelude.h)
    endif()

    # 工具的声光信号配置用 yaml-cpp。Linux 上由系统包提供；
    # Windows（本机或交叉）由 third_party/yaml-cpp 或 ANT_UI_YAML_CPP_ROOT 指向的静态库。
    if(ANT_UI_YAML_CPP_ROOT)
      target_include_directories(ant_ui_tool_portable SYSTEM PUBLIC
        "${ANT_UI_YAML_CPP_ROOT}/include")
      find_library(YAML_CPP_LIBRARY NAMES yaml-cpp libyaml-cpp
        HINTS "${ANT_UI_YAML_CPP_ROOT}/lib" NO_DEFAULT_PATH)
      if(NOT YAML_CPP_LIBRARY)
        message(FATAL_ERROR
          "在 ${ANT_UI_YAML_CPP_ROOT}/lib 未找到 yaml-cpp。\n"
          "Windows 源码包应自带 third_party/yaml-cpp/lib/libyaml-cpp.a；"
          "若已删除，请设置 -DANT_UI_YAML_CPP_ROOT=<前缀> 或 -DANT_UI_WITH_TOOL=OFF。")
      endif()
      target_link_libraries(ant_ui_tool_portable PUBLIC "${YAML_CPP_LIBRARY}")
      message(STATUS "yaml-cpp: ${YAML_CPP_LIBRARY}")
    else()
      find_package(yaml-cpp QUIET)
      if(yaml-cpp_FOUND)
        target_link_libraries(ant_ui_tool_portable PUBLIC yaml-cpp)
        message(STATUS "yaml-cpp: 系统包")
      else()
        message(FATAL_ERROR
          "未找到 yaml-cpp。工具的声光信号配置依赖它：\n"
          "  Linux      ：apt install libyaml-cpp-dev\n"
          "  Windows    ：使用源码包内的 third_party/yaml-cpp，"
          "或 -DANT_UI_YAML_CPP_ROOT=<前缀>\n"
          "  只要主壳  ：-DANT_UI_WITH_TOOL=OFF")
      endif()
    endif()

    # libyaml（C 库）：yaml_source_editor 用它生成 YAML 文本。
    if(ANT_UI_LIBYAML_ROOT)
      target_include_directories(ant_ui_tool_portable SYSTEM PUBLIC
        "${ANT_UI_LIBYAML_ROOT}/include")
      find_library(LIBYAML_LIBRARY NAMES yaml libyaml
        HINTS "${ANT_UI_LIBYAML_ROOT}/lib" NO_DEFAULT_PATH)
      if(NOT LIBYAML_LIBRARY)
        message(FATAL_ERROR
          "在 ${ANT_UI_LIBYAML_ROOT}/lib 未找到 libyaml。"
          "Windows 源码包应自带 third_party/libyaml/lib/libyaml.a。")
      endif()
      target_link_libraries(ant_ui_tool_portable PUBLIC "${LIBYAML_LIBRARY}")
      message(STATUS "libyaml: ${LIBYAML_LIBRARY}")
    else()
      find_library(LIBYAML_SYSTEM_LIBRARY NAMES yaml libyaml)
      if(LIBYAML_SYSTEM_LIBRARY)
        target_link_libraries(ant_ui_tool_portable PUBLIC "${LIBYAML_SYSTEM_LIBRARY}")
        message(STATUS "libyaml(系统): ${LIBYAML_SYSTEM_LIBRARY}")
      else()
        message(FATAL_ERROR
          "未找到 libyaml（yaml.h / libyaml）：\n"
          "  Linux      ：apt install libyaml-dev\n"
          "  Windows    ：使用源码包内的 third_party/libyaml，"
          "或 -DANT_UI_LIBYAML_ROOT=<前缀>\n"
          "  只要主壳  ：-DANT_UI_WITH_TOOL=OFF")
      endif()
    endif()
    set_property(TARGET ant_ui_tool_portable PROPERTY
      AUTOMOC ON)

    # 工具部分源文件依赖 GCC 隐式提供的 <cmath>（MSVC 不提供）。
    if(MSVC)
      target_compile_options(ant_ui_tool_portable PRIVATE
        /FI${CMAKE_CURRENT_SOURCE_DIR}/shims/compat/portable_prelude.h)
    else()
      target_compile_options(ant_ui_tool_portable PRIVATE
        -include ${CMAKE_CURRENT_SOURCE_DIR}/shims/compat/portable_prelude.h)
    endif()

    # Marker 转换层需要 visualization_msgs：有工具源码时由 compat/ 提供，
    # 因此只在工具可用时编译它。
    # Windows 上没有 POSIX 管道音频试听：用桩替代，并在编译期告知代码路径。
    # 同时移出仅被该功能使用的 POSIX 实现：
    #   mp3_file_io.cpp       —— 用 st_mtim/st_ctim（timespec）与 ffprobe，仅音频试听调用
    if(WIN32)
      list(APPEND ANT_UI_SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/shims/tool_shim_win/signal_audio_web_dialog_stub.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/shims/tool_shim_win/signal_deployment_check_stub.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/shims/tool_shim_win/forklift_nav_deploy/ui/dialogs/signal_audio_web_dialog.h
        ${CMAKE_CURRENT_SOURCE_DIR}/shims/tool_shim_win/forklift_nav_deploy/ui/signal_deployment_check.h)
      target_compile_definitions(ant_ui_tool_portable PUBLIC
        ANT_UI_AUDIO_PREVIEW_UNAVAILABLE ANT_UI_DEPLOYMENT_CHECK_UNAVAILABLE)

      message(STATUS "Windows：音频试听 / 部署检查使用桩（仅提示）")
    endif()

    # 部署工具页面（JSON v2）：数据用 JsonMapWorkspace/JsonMapService，
    # 画布用 GlMapView，快捷键复用 EditorActionSet。
    if(ANT_UI_DEPLOY_PAGE_AVAILABLE)
      list(APPEND ANT_UI_SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/src/tool/json_editor_page.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/tool/map_properties.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/tool/map_property_panel.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/tool/map_ruler_widget.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/tool/ndt_init_pose.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/tool/raster_eraser.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/tool/route_property_panel.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/tool/station_property_panel.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/tool/teleop_control_panel.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/init_vehicle_pose_dialog.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/vehicle_realtime_info_dialog.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/vehicle_icon_adjust_popup.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/tool/json_editor_page.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/tool/map_properties.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/tool/map_property_panel.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/tool/map_ruler_widget.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/tool/ndt_init_pose.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/tool/raster_eraser.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/tool/route_property_panel.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/tool/station_property_panel.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/tool/teleop_control_panel.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/ui/init_vehicle_pose_dialog.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/ui/vehicle_realtime_info_dialog.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/ui/vehicle_icon_adjust_popup.h)
    endif()
    list(APPEND ANT_UI_SOURCES
      ${CMAKE_CURRENT_SOURCE_DIR}/src/view/marker_conversion.cpp
      ${CMAKE_CURRENT_SOURCE_DIR}/src/view/marker_sink.cpp
      ${CMAKE_CURRENT_SOURCE_DIR}/src/storage/config_store.cpp
      ${CMAKE_CURRENT_SOURCE_DIR}/src/view/font_settings.cpp
      ${CMAKE_CURRENT_SOURCE_DIR}/src/storage/remote_fs.cpp
)
    set(ANT_UI_COMPAT_INCLUDE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/shims/compat)


    set(ANT_UI_TOOL_AVAILABLE ON)
    message(STATUS "工具可移植层: 启用（${ANT_UI_TOOL_ROOT}）")
  else()
    message(STATUS
      "工具可移植层: 跳过（未找到 ${ANT_UI_TOOL_ROOT}/include/forklift_nav_deploy）")
  endif()
else()
  message(STATUS "工具可移植层: 关闭（ANT_UI_WITH_TOOL=OFF）")
endif()

# -------------------------------------------------------------- 可执行 --
# Windows：exe 文件图标（资源管理器 / 快捷方式 / 任务栏固定项显示的那一个），
# 资源由 resources/ant_ui.rc 指向 resources/logo.ico，与 qmake 侧的 RC_FILE 同源。
if(WIN32)
  set(ANT_UI_WIN_ICON_RC ${CMAKE_CURRENT_SOURCE_DIR}/resources/ant_ui.rc)
endif()

add_executable(ant_ui ${ANT_UI_SOURCES} ${ANT_UI_HEADERS} ${ANT_UI_WIN_ICON_RC})

target_include_directories(ant_ui PRIVATE include ${HPSOCKET_INCLUDE_DIR})

if(WIN32)
  # .rc 里写的是相对本目录的 logo.ico，把 resources/ 交给 windres/rc.exe 当搜索
  # 目录；OBJECT_DEPENDS 让换图后 .res 重新生成（qmake 侧没有这条依赖，
  # 由 tools/gen_app_icon.py touch ant_ui.rc 代偿）。
  target_include_directories(ant_ui PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/resources)
  set_source_files_properties(${ANT_UI_WIN_ICON_RC} PROPERTIES
    OBJECT_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/resources/logo.ico)
endif()

# marker_conversion.cpp 需要 visualization_msgs：用 per-source include 目录，
# 把 compat 放在该文件的最前面，避免它去拉真 ROS 头文件。
# 不能加到整个 target —— 那会让 main.cpp 的 ros::init 解析到 compat。
if(ANT_UI_COMPAT_INCLUDE_DIR)
  # map_view_window.cpp 也包含工具头（ros/time.h、visualization_msgs），
  # 必须与 marker_conversion.cpp 用同一套解析结果，否则链接时类型不一致。
  # Windows 还要把 tool_shim_win 排在工具 include 之前：这些文件间接包含
  # signal_config_dialog.h，进而取到音频/部署检查的桩头。
  set(_ant_ui_source_shim_dirs "${ANT_UI_COMPAT_INCLUDE_DIR};${CMAKE_CURRENT_SOURCE_DIR}/shims/tool_shim")
  if(ANT_UI_TOOL_SHIM_WIN_INCLUDE)
    set(_ant_ui_source_shim_dirs
      "${_ant_ui_source_shim_dirs};${ANT_UI_TOOL_SHIM_WIN_INCLUDE}")
  endif()

  set_source_files_properties(
    ${CMAKE_CURRENT_SOURCE_DIR}/src/view/marker_conversion.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/view/marker_sink.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/storage/config_store.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/storage/remote_fs.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/view/map_view_window.cpp
    PROPERTIES INCLUDE_DIRECTORIES
      "${_ant_ui_source_shim_dirs};${CMAKE_CURRENT_SOURCE_DIR}/include")

  if(ANT_UI_DEPLOY_PAGE_AVAILABLE)
    set_source_files_properties(
      ${CMAKE_CURRENT_SOURCE_DIR}/src/tool/json_editor_page.cpp
      PROPERTIES INCLUDE_DIRECTORIES
        "${_ant_ui_source_shim_dirs};${CMAKE_CURRENT_SOURCE_DIR}/include")
  endif()
endif()
target_link_libraries(ant_ui PRIVATE
  Qt5::Widgets Qt5::Network ${HPSOCKET_LIBRARY} ant_ui_pcd2grid ant_ui_zip)

# W0：把工具可移植层编进来（当前还没有视图层调用它，符号会被链接器丢弃，
# 但编译动作本身就是 W0 的验收目标）。
#
# 注意 include 顺序：ant_ui 自身的 catkin 头路径在 target_include_directories
# 里显式声明，会排在链接接口带来的 compat/ 之前。因此 catkin 构建下
# ant_ui 自己仍用真 ROS（ros::init 等），只有 ant_ui_tool_portable 用 compat。
# 若调换顺序，main.cpp 的 ros::init 会解析到 compat 并编译失败——是"响亮失败"，
# 不会静默跑错语义。
if(ANT_UI_TOOL_AVAILABLE)
  target_link_libraries(ant_ui PRIVATE ant_ui_tool_portable ant_ui_tool_canvas)
  target_compile_definitions(ant_ui PRIVATE ANT_UI_HAVE_TOOL)
  # 只有页面源码存在时才启用「部署工具」页；否则退回协议调试页。
  if(ANT_UI_DEPLOY_PAGE_AVAILABLE)
    target_compile_definitions(ant_ui PRIVATE ANT_UI_DEPLOY_PAGE)
  endif()

  # ant_ui 自身有些文件也直接 include 工具头（部署工具页、地图视图窗口等），
  # 需要同一份可移植性前置头：Windows 下清除 DELETE/ERROR/ADD 等宏，
  # 并保证 <cmath> 可见。
  if(MSVC)
    target_compile_options(ant_ui PRIVATE
      /FI${CMAKE_CURRENT_SOURCE_DIR}/shims/compat/portable_prelude.h)
  else()
    target_compile_options(ant_ui PRIVATE
      -include ${CMAKE_CURRENT_SOURCE_DIR}/shims/compat/portable_prelude.h)
  endif()
endif()

# 感知控制台的套件库直接读写 perception/profiles 下的 YAML（perception_profile_store）。
# 工具页可移植层启用时 yaml-cpp 已随 ant_ui_tool_portable 导出；纯感知/无工具构建
# 没有那层依赖，需要在这里单独链接，否则 ANT_UI_WITH_TOOL=OFF 会在编译时找不到头文件。
if(NOT ANT_UI_TOOL_AVAILABLE)
  if(ANT_UI_YAML_CPP_ROOT)
    target_include_directories(ant_ui SYSTEM PRIVATE "${ANT_UI_YAML_CPP_ROOT}/include")
    find_library(ANT_UI_PERCEPTION_YAML_CPP_LIBRARY NAMES yaml-cpp libyaml-cpp
      HINTS "${ANT_UI_YAML_CPP_ROOT}/lib" NO_DEFAULT_PATH)
    if(NOT ANT_UI_PERCEPTION_YAML_CPP_LIBRARY)
      message(FATAL_ERROR
        "未找到感知套件库读写 YAML 所需的 yaml-cpp：${ANT_UI_YAML_CPP_ROOT}/lib")
    endif()
    target_link_libraries(ant_ui PRIVATE "${ANT_UI_PERCEPTION_YAML_CPP_LIBRARY}")
  else()
    find_package(yaml-cpp QUIET)
    if(yaml-cpp_FOUND)
      target_link_libraries(ant_ui PRIVATE yaml-cpp)
    else()
      message(FATAL_ERROR "未找到 yaml-cpp：感知套件库读写 perception/profiles YAML 需要它")
    endif()
  endif()
endif()

if(_ant_ui_catkin)
  target_compile_definitions(ant_ui PRIVATE ANT_UI_WITH_ROS)
  target_include_directories(ant_ui PRIVATE ${catkin_INCLUDE_DIRS})
  target_link_libraries(ant_ui PRIVATE ${catkin_LIBRARIES})
  message(STATUS "ROS 话题名查询: 启用")
else()
  message(STATUS "ROS 话题名查询: 关闭（纯 Qt 构建）")
endif()

if(_ant_ui_embed STREQUAL "x11")
  target_compile_definitions(ant_ui PRIVATE ANT_UI_HAVE_X11)
  target_include_directories(ant_ui PRIVATE ${X11_INCLUDE_DIR})
  target_link_libraries(ant_ui PRIVATE ${X11_LIBRARIES})
  message(STATUS "X11 窗口嵌入: 启用")
else()
  message(WARNING "窗口嵌入已禁用，运行时将走独立窗口 / 占位降级")
endif()

if(UNIX AND NOT APPLE)
  set_target_properties(ant_ui PROPERTIES
    BUILD_RPATH "${HPSOCKET_LIB_DIR};${HPSOCKET_RUNTIME_DIR}"
    INSTALL_RPATH "${HPSOCKET_LIB_DIR}")
endif()

# Windows：GUI 子系统（双击不弹黑框）。
# 需要控制台输出时（--selftest、ANT_UI_TRACE）由 main.cpp 主动 AttachConsole，
# 因此这里用 WIN32_EXECUTABLE 不会丢日志；调试构建可用 -DANT_UI_WIN_CONSOLE=ON 切回控制台。
option(ANT_UI_WIN_CONSOLE "Windows 构建保留控制台窗口（调试用）" OFF)
if(WIN32)
  if(ANT_UI_WIN_CONSOLE)
    set_target_properties(ant_ui PROPERTIES WIN32_EXECUTABLE FALSE)
  else()
    set_target_properties(ant_ui PROPERTIES WIN32_EXECUTABLE TRUE)
  endif()
endif()

# Windows：把 HP-Socket 运行库拷到 exe 旁，便于整目录拷贝部署。
if(WIN32)
  # 官方 SDK 的 DLL 通常放在 bin/，.lib 在 lib/；两处都找。
  foreach(_dll HPSocket4C.dll hpsocket4c.dll hpsocket.dll)
    foreach(_dir "${HPSOCKET_ROOT}/bin" "${HPSOCKET_ROOT}/lib"
                 "${HPSOCKET_ROOT}/Lib/HPSocket4C/x64"
                 "$<TARGET_FILE_DIR:ant_ui>")
      if(EXISTS "${_dir}/${_dll}" AND NOT "${_dir}" STREQUAL "$<TARGET_FILE_DIR:ant_ui>")
        add_custom_command(TARGET ant_ui POST_BUILD
          COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${_dir}/${_dll}" "$<TARGET_FILE_DIR:ant_ui>")
        break()
      endif()
    endforeach()
  endforeach()
endif()

# -------------------------------------------------------------- 安装 --
if(_ant_ui_catkin)
  install(TARGETS ant_ui RUNTIME DESTINATION ${CATKIN_PACKAGE_BIN_DESTINATION})
  install(FILES ant_ui.json DESTINATION ${CATKIN_PACKAGE_BIN_DESTINATION})
  catkin_install_python(PROGRAMS
    tools/send_topic.py
    tools/ros_topic_bridge.py
    tools/protocol_examples.py
    DESTINATION ${CATKIN_PACKAGE_BIN_DESTINATION})
else()
  include(GNUInstallDirs)
  install(TARGETS ant_ui RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  install(FILES ant_ui.json DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()

# -------------------------------------------------------------- 测试 --
if(ANT_UI_BUILD_TESTS)
  set(ANT_UI_TEST_SOURCES
    test/unit/protocol_test.cpp
    src/protocol/frame_codec.cpp
    src/protocol/topic_router.cpp
    src/protocol/file_payload.cpp
    src/protocol/message_dispatcher.cpp
  )

  if(_ant_ui_catkin AND CATKIN_ENABLE_TESTING)
    catkin_add_gtest(ant_ui_protocol_test ${ANT_UI_TEST_SOURCES})
    if(TARGET ant_ui_protocol_test)
      target_include_directories(ant_ui_protocol_test PRIVATE include ${catkin_INCLUDE_DIRS})
      target_link_libraries(ant_ui_protocol_test Qt5::Core ${catkin_LIBRARIES})
    endif()
  else()
    # 非 catkin 构建：用系统 gtest（Windows 可用 vcpkg / FetchContent 提供）
    find_package(GTest QUIET)
    if(GTest_FOUND)
      add_executable(ant_ui_protocol_test ${ANT_UI_TEST_SOURCES})
      target_include_directories(ant_ui_protocol_test PRIVATE include)
      target_link_libraries(ant_ui_protocol_test PRIVATE Qt5::Core GTest::gtest)
    else()
      message(STATUS "未找到 GTest，跳过协议单元测试")
    endif()
  endif()

  # ---- v2 编解码 + mock 网关（只用 Qt Network，不依赖 ROS/HP-Socket）----
  set(ANT_UI_FRAME_V2_TEST_SOURCES
    test/unit/frame_codec_v2_test.cpp
    test/unit/request_id_test.cpp
    test/unit/error_code_test.cpp
    test/support/mock_gateway_server.cpp
    src/protocol/frame_codec.cpp)
  if(_ant_ui_catkin AND CATKIN_ENABLE_TESTING)
    catkin_add_gtest(ant_ui_frame_v2_test ${ANT_UI_FRAME_V2_TEST_SOURCES})
    if(TARGET ant_ui_frame_v2_test)
      target_include_directories(ant_ui_frame_v2_test PRIVATE include test)
      target_link_libraries(ant_ui_frame_v2_test Qt5::Core Qt5::Network ${catkin_LIBRARIES})
    endif()
  elseif(GTest_FOUND)
    add_executable(ant_ui_frame_v2_test ${ANT_UI_FRAME_V2_TEST_SOURCES})
    target_include_directories(ant_ui_frame_v2_test PRIVATE include test)
    target_link_libraries(ant_ui_frame_v2_test PRIVATE Qt5::Core Qt5::Network GTest::gtest)
  else()
    message(STATUS "未找到 GTest，跳过 v2 编解码测试")
  endif()

  # ---- 收帧流水线：队列/邮箱/模块路由（无网络，纯 Qt Core）----
  set(ANT_UI_FRAME_PIPELINE_TEST_SOURCES
    test/unit/frame_pipeline_test.cpp
    src/protocol/frame_queue.cpp
    src/ui/ui_mailbox.cpp
    src/ui/ui_router.cpp)
  if(_ant_ui_catkin AND CATKIN_ENABLE_TESTING)
    catkin_add_gtest(ant_ui_frame_pipeline_test ${ANT_UI_FRAME_PIPELINE_TEST_SOURCES})
    if(TARGET ant_ui_frame_pipeline_test)
      target_include_directories(ant_ui_frame_pipeline_test PRIVATE include)
      target_link_libraries(ant_ui_frame_pipeline_test Qt5::Core)
    endif()
  elseif(GTest_FOUND)
    add_executable(ant_ui_frame_pipeline_test ${ANT_UI_FRAME_PIPELINE_TEST_SOURCES})
    target_include_directories(ant_ui_frame_pipeline_test PRIVATE include)
    target_link_libraries(ant_ui_frame_pipeline_test PRIVATE Qt5::Core GTest::gtest)
  else()
    message(STATUS "未找到 GTest，跳过收帧流水线测试")
  endif()

  # ---- 协议解析线程：一次解析、fs 解码、UI/调试投递 ----
  set(ANT_UI_FRAME_DISPATCHER_TEST_SOURCES
    test/unit/frame_dispatcher_test.cpp
    src/perception/perception_protocol.cpp
    src/perception/perception_types.cpp
    src/protocol/frame_queue.cpp
    src/protocol/frame_dispatcher.cpp
    src/protocol/topic_router.cpp
    src/protocol/protocol_config.cpp
    src/protocol/json_text.cpp
    src/debug/debug_frame_store.cpp
    src/ui/ui_mailbox.cpp
    src/ui/debug_mailbox.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/protocol/frame_dispatcher.h)
  if(_ant_ui_catkin AND CATKIN_ENABLE_TESTING)
    catkin_add_gtest(ant_ui_frame_dispatcher_test ${ANT_UI_FRAME_DISPATCHER_TEST_SOURCES})
    if(TARGET ant_ui_frame_dispatcher_test)
      target_include_directories(ant_ui_frame_dispatcher_test PRIVATE include)
      target_link_libraries(ant_ui_frame_dispatcher_test Qt5::Core)
    endif()
  elseif(GTest_FOUND)
    add_executable(ant_ui_frame_dispatcher_test ${ANT_UI_FRAME_DISPATCHER_TEST_SOURCES})
    target_include_directories(ant_ui_frame_dispatcher_test PRIVATE include)
    target_link_libraries(ant_ui_frame_dispatcher_test PRIVATE Qt5::Core GTest::gtest)
  else()
    message(STATUS "未找到 GTest，跳过协议解析线程测试")
  endif()

  # ---- GUI 卡顿观测（QCoreApplication + 定时器）----
  set(ANT_UI_UI_LAG_TEST_SOURCES
    test/unit/ui_lag_monitor_test.cpp
    src/ui/ui_lag_monitor.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/ui/ui_lag_monitor.h)
  if(_ant_ui_catkin AND CATKIN_ENABLE_TESTING)
    catkin_add_gtest(ant_ui_ui_lag_test ${ANT_UI_UI_LAG_TEST_SOURCES})
    if(TARGET ant_ui_ui_lag_test)
      target_include_directories(ant_ui_ui_lag_test PRIVATE include)
      target_link_libraries(ant_ui_ui_lag_test Qt5::Core)
    endif()
  elseif(GTest_FOUND)
    add_executable(ant_ui_ui_lag_test ${ANT_UI_UI_LAG_TEST_SOURCES})
    target_include_directories(ant_ui_ui_lag_test PRIVATE include)
    target_link_libraries(ant_ui_ui_lag_test PRIVATE Qt5::Core GTest::gtest)
  else()
    message(STATUS "未找到 GTest，跳过 GUI 卡顿观测测试")
  endif()

  # ---- 工具1 调试台：数据层（解析/分类/过滤/聚合/上限）----
  set(ANT_UI_DEBUG_STORE_TEST_SOURCES
    test/unit/debug_frame_store_test.cpp
    src/debug/debug_frame_store.cpp)
  if(_ant_ui_catkin AND CATKIN_ENABLE_TESTING)
    catkin_add_gtest(ant_ui_debug_store_test ${ANT_UI_DEBUG_STORE_TEST_SOURCES})
    if(TARGET ant_ui_debug_store_test)
      target_include_directories(ant_ui_debug_store_test PRIVATE include)
      target_link_libraries(ant_ui_debug_store_test Qt5::Core)
    endif()
  elseif(GTest_FOUND)
    add_executable(ant_ui_debug_store_test ${ANT_UI_DEBUG_STORE_TEST_SOURCES})
    target_include_directories(ant_ui_debug_store_test PRIVATE include)
    target_link_libraries(ant_ui_debug_store_test PRIVATE Qt5::Core GTest::gtest)
  else()
    message(STATUS "未找到 GTest，跳过工具1调试台数据层测试")
  endif()

  # ---- 工具1 调试台：页面冒烟（offscreen 可跑，不依赖 HP-Socket）----
  set(ANT_UI_TOOL1_PAGE_TEST_SOURCES
    test/gui/tool1_debug_page_test.cpp
    src/ui/tool1_debug_page.cpp
    src/debug/debug_frame_store.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/ui/tool1_debug_page.h)
  if(_ant_ui_catkin AND CATKIN_ENABLE_TESTING)
    catkin_add_gtest(ant_ui_tool1_page_test ${ANT_UI_TOOL1_PAGE_TEST_SOURCES})
    if(TARGET ant_ui_tool1_page_test)
      target_include_directories(ant_ui_tool1_page_test PRIVATE include)
      target_link_libraries(ant_ui_tool1_page_test Qt5::Widgets)
    endif()
  elseif(GTest_FOUND)
    add_executable(ant_ui_tool1_page_test ${ANT_UI_TOOL1_PAGE_TEST_SOURCES})
    target_include_directories(ant_ui_tool1_page_test PRIVATE include)
    target_link_libraries(ant_ui_tool1_page_test PRIVATE Qt5::Widgets GTest::gtest)
  else()
    message(STATUS "未找到 GTest，跳过工具1调试台页面测试")
  endif()

  # ---- 网关文件服务（B2）：直接链接工具实现，验证沙箱/分块/校验/备份 ----
  # topic_table.cpp 一并编译：覆盖 bus.yaml 的 signal_config 解析/校验。
  set(ANT_UI_FILE_SERVICE_TEST_SOURCES
    test/integration/file_service_test.cpp
    ${ANT_UI_TOOL_ROOT}/src/bus/file_service.cpp
    ${ANT_UI_TOOL_ROOT}/src/bus/topic_table.cpp
    ${ANT_UI_TOOL_ROOT}/include/forklift_nav_deploy/bus/topic_table.h)
  if(ANT_UI_TOOL_AVAILABLE)
    if(_ant_ui_catkin AND CATKIN_ENABLE_TESTING)
      catkin_add_gtest(ant_ui_file_service_test ${ANT_UI_FILE_SERVICE_TEST_SOURCES})
      if(TARGET ant_ui_file_service_test)
        target_include_directories(ant_ui_file_service_test PRIVATE
          ${ANT_UI_TOOL_ROOT}/include)
        # ant_ui_tool_portable 带出 yaml-cpp 的 include/link（topic_table 需要）。
        target_link_libraries(ant_ui_file_service_test Qt5::Core ant_ui_tool_portable)
      endif()
    elseif(GTest_FOUND)
      add_executable(ant_ui_file_service_test ${ANT_UI_FILE_SERVICE_TEST_SOURCES})
      target_include_directories(ant_ui_file_service_test PRIVATE ${ANT_UI_TOOL_ROOT}/include)
      target_link_libraries(ant_ui_file_service_test
        PRIVATE Qt5::Core GTest::gtest ant_ui_tool_portable)
    endif()
  endif()

  # ---- 与真实网关的集成测试（A3/A5，默认跳过）----
  # VehicleClient 带 Q_OBJECT：头文件必须参与 AUTOMOC，否则缺 staticMetaObject
  set(ANT_UI_LINK_INTEGRATION_SOURCES
    test/integration/link_integration_test.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/protocol/vehicle_client.h
    src/protocol/frame_codec.cpp
    src/protocol/frame_queue.cpp
    src/protocol/protocol_config.cpp
    src/protocol/json_text.cpp
    src/protocol/tcp_socket.cpp
    src/protocol/vehicle_client.cpp)
  if(_ant_ui_catkin AND CATKIN_ENABLE_TESTING)
    catkin_add_gtest(ant_ui_link_integration_test ${ANT_UI_LINK_INTEGRATION_SOURCES})
    if(TARGET ant_ui_link_integration_test)
      target_include_directories(ant_ui_link_integration_test PRIVATE include ${HPSOCKET_INCLUDE_DIR})
      target_link_libraries(ant_ui_link_integration_test Qt5::Core Qt5::Network ${HPSOCKET_LIBRARY})
      if(UNIX AND NOT APPLE)
        set_target_properties(ant_ui_link_integration_test PROPERTIES
          BUILD_RPATH "${HPSOCKET_LIB_DIR};${HPSOCKET_RUNTIME_DIR}")
      endif()
    endif()
  elseif(GTest_FOUND)
    add_executable(ant_ui_link_integration_test ${ANT_UI_LINK_INTEGRATION_SOURCES})
    target_include_directories(ant_ui_link_integration_test PRIVATE include ${HPSOCKET_INCLUDE_DIR})
    target_link_libraries(ant_ui_link_integration_test PRIVATE Qt5::Core Qt5::Network ${HPSOCKET_LIBRARY} GTest::gtest)
  endif()

  # ---- 链路健康（A3）----
  set(ANT_UI_LINK_HEALTH_TEST_SOURCES
    test/unit/link_health_test.cpp
    src/protocol/link_health.cpp)
  if(_ant_ui_catkin AND CATKIN_ENABLE_TESTING)
    catkin_add_gtest(ant_ui_link_health_test ${ANT_UI_LINK_HEALTH_TEST_SOURCES})
    if(TARGET ant_ui_link_health_test)
      target_include_directories(ant_ui_link_health_test PRIVATE include)
      target_link_libraries(ant_ui_link_health_test Qt5::Core)
    endif()
  elseif(GTest_FOUND)
    add_executable(ant_ui_link_health_test ${ANT_UI_LINK_HEALTH_TEST_SOURCES})
    target_include_directories(ant_ui_link_health_test PRIVATE include)
    target_link_libraries(ant_ui_link_health_test PRIVATE Qt5::Core GTest::gtest)
  endif()

  # ---- WASD 点动：解算/编码/控制器启停 ----
  set(ANT_UI_TELEOP_TEST_SOURCES
    test/unit/teleop_test.cpp
    src/teleop/teleop_solver.cpp
    src/teleop/teleop_encoder.cpp
    src/teleop/teleop_controller.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/teleop/teleop_controller.h)
  if(_ant_ui_catkin AND CATKIN_ENABLE_TESTING)
    catkin_add_gtest(ant_ui_teleop_test ${ANT_UI_TELEOP_TEST_SOURCES})
    if(TARGET ant_ui_teleop_test)
      target_include_directories(ant_ui_teleop_test PRIVATE include)
      target_link_libraries(ant_ui_teleop_test Qt5::Widgets)
    endif()
  elseif(GTest_FOUND)
    add_executable(ant_ui_teleop_test ${ANT_UI_TELEOP_TEST_SOURCES})
    target_include_directories(ant_ui_teleop_test PRIVATE include)
    target_link_libraries(ant_ui_teleop_test PRIVATE Qt5::Widgets GTest::gtest)
  endif()

  # ---- 协议跨语言黄金样例（A1）----
  # 与 tools/test_protocol_interop.py 读同一份 test/data/protocol_golden.json。
  set(ANT_UI_PROTOCOL_INTEROP_SOURCES
    test/unit/protocol_interop_test.cpp
    src/protocol/frame_codec.cpp)
  if(_ant_ui_catkin AND CATKIN_ENABLE_TESTING)
    catkin_add_gtest(ant_ui_protocol_interop_test ${ANT_UI_PROTOCOL_INTEROP_SOURCES})
    if(TARGET ant_ui_protocol_interop_test)
      target_include_directories(ant_ui_protocol_interop_test PRIVATE include)
      target_link_libraries(ant_ui_protocol_interop_test Qt5::Core)
      target_compile_definitions(ant_ui_protocol_interop_test PRIVATE
        ANT_UI_GOLDEN_JSON="${CMAKE_CURRENT_SOURCE_DIR}/test/data/protocol_golden.json")
    endif()
  elseif(GTest_FOUND)
    add_executable(ant_ui_protocol_interop_test ${ANT_UI_PROTOCOL_INTEROP_SOURCES})
    target_include_directories(ant_ui_protocol_interop_test PRIVATE include)
    target_link_libraries(ant_ui_protocol_interop_test PRIVATE Qt5::Core GTest::gtest)
    target_compile_definitions(ant_ui_protocol_interop_test PRIVATE
      ANT_UI_GOLDEN_JSON="${CMAKE_CURRENT_SOURCE_DIR}/test/data/protocol_golden.json")
  endif()

  # ---- 配置与文件读写（W2/W5）----
  set(ANT_UI_CONFIG_TEST_SOURCES
    test/unit/config_fs_test.cpp
    src/storage/config_store.cpp
    src/protocol/json_text.cpp
    src/storage/remote_fs.cpp)
  if(_ant_ui_catkin AND CATKIN_ENABLE_TESTING)
    catkin_add_gtest(ant_ui_config_test ${ANT_UI_CONFIG_TEST_SOURCES})
    if(TARGET ant_ui_config_test)
      target_include_directories(ant_ui_config_test PRIVATE include)
      target_link_libraries(ant_ui_config_test Qt5::Gui)
      # 校验 ant_ui.json 里 deployment 段的默认值（show_file_scope_switch 等）。
      target_compile_definitions(ant_ui_config_test PRIVATE
        ANT_UI_CONFIG_JSON="${CMAKE_CURRENT_SOURCE_DIR}/ant_ui.json")
    endif()
  elseif(GTest_FOUND)
    add_executable(ant_ui_config_test ${ANT_UI_CONFIG_TEST_SOURCES})
    target_include_directories(ant_ui_config_test PRIVATE include)
    target_link_libraries(ant_ui_config_test PRIVATE Qt5::Gui GTest::gtest)
    target_compile_definitions(ant_ui_config_test PRIVATE
      ANT_UI_CONFIG_JSON="${CMAKE_CURRENT_SOURCE_DIR}/ant_ui.json")
  endif()

  # ---- ZIP 归档（地图压缩包：写读往返 / basename 匹配 / 白名单解压 / zip-slip）----
  set(ANT_UI_ZIP_TEST_SOURCES
    test/unit/zip_archive_test.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/storage/zip_archive.h)
  if(_ant_ui_catkin AND CATKIN_ENABLE_TESTING)
    catkin_add_gtest(ant_ui_zip_test ${ANT_UI_ZIP_TEST_SOURCES})
    if(TARGET ant_ui_zip_test)
      target_include_directories(ant_ui_zip_test PRIVATE include)
      target_link_libraries(ant_ui_zip_test ant_ui_zip)
    endif()
  elseif(GTest_FOUND)
    add_executable(ant_ui_zip_test ${ANT_UI_ZIP_TEST_SOURCES})
    target_include_directories(ant_ui_zip_test PRIVATE include)
    target_link_libraries(ant_ui_zip_test PRIVATE ant_ui_zip GTest::gtest)
  else()
    message(STATUS "未找到 GTest，跳过 ZIP 归档测试")
  endif()

  # ---- 未连接车体提示（对话框字段/信号 + 提示循环/离线/重连）----
  set(ANT_UI_CONNECTION_PROMPT_TEST_SOURCES
    test/gui/vehicle_connection_prompt_test.cpp
    src/ui/vehicle_connection_prompt.cpp
    src/ui/vehicle_connection_prompt_dialog.cpp
    src/ui/ant_dialog.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/ui/vehicle_connection_prompt.h
    ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/ui/vehicle_connection_prompt_dialog.h
    ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/ui/ant_dialog.h)
  if(_ant_ui_catkin AND CATKIN_ENABLE_TESTING)
    catkin_add_gtest(ant_ui_connection_prompt_test ${ANT_UI_CONNECTION_PROMPT_TEST_SOURCES})
    if(TARGET ant_ui_connection_prompt_test)
      target_include_directories(ant_ui_connection_prompt_test PRIVATE include)
      target_link_libraries(ant_ui_connection_prompt_test Qt5::Widgets)
    endif()
  elseif(GTest_FOUND)
    add_executable(ant_ui_connection_prompt_test ${ANT_UI_CONNECTION_PROMPT_TEST_SOURCES})
    target_include_directories(ant_ui_connection_prompt_test PRIVATE include)
    target_link_libraries(ant_ui_connection_prompt_test
      PRIVATE Qt5::Widgets GTest::gtest)
  else()
    message(STATUS "未找到 GTest，跳过未连接车体提示测试")
  endif()

  # ---- 非模态状态消息弹窗（系统窗体外观、不自动消失、必须点确定）----
  set(ANT_UI_STATUS_POPUP_TEST_SOURCES
    test/gui/status_message_popup_test.cpp
    src/ui/status_message_popup.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/ui/status_message_popup.h)
  if(_ant_ui_catkin AND CATKIN_ENABLE_TESTING)
    catkin_add_gtest(ant_ui_status_popup_test ${ANT_UI_STATUS_POPUP_TEST_SOURCES})
    if(TARGET ant_ui_status_popup_test)
      target_include_directories(ant_ui_status_popup_test PRIVATE include)
      target_link_libraries(ant_ui_status_popup_test Qt5::Widgets)
    endif()
  elseif(GTest_FOUND)
    add_executable(ant_ui_status_popup_test ${ANT_UI_STATUS_POPUP_TEST_SOURCES})
    target_include_directories(ant_ui_status_popup_test PRIVATE include)
    target_link_libraries(ant_ui_status_popup_test PRIVATE Qt5::Widgets GTest::gtest)
  else()
    message(STATUS "未找到 GTest，跳过状态消息弹窗测试")
  endif()

  # ---- 字体配置作用域（只影响本进程界面；不写任何共享位置）----
  # 需要 Widgets：FontSettings 走 QApplication::font()/setFont 与 QTextEdit。
  # 显式带上 shims/compat：config_store.cpp 依赖其中 header-only 的
  # ros/marker_array_sink.h（工具关闭构建时源级 include 目录不会生效）。
  set(ANT_UI_FONT_SCOPE_TEST_SOURCES
    test/unit/font_scope_test.cpp
    src/view/font_settings.cpp
    src/storage/config_store.cpp
    src/protocol/json_text.cpp)
  if(_ant_ui_catkin AND CATKIN_ENABLE_TESTING)
    catkin_add_gtest(ant_ui_font_scope_test ${ANT_UI_FONT_SCOPE_TEST_SOURCES})
    if(TARGET ant_ui_font_scope_test)
      target_include_directories(ant_ui_font_scope_test PRIVATE include shims/compat)
      target_link_libraries(ant_ui_font_scope_test Qt5::Widgets)
    endif()
  elseif(GTest_FOUND)
    add_executable(ant_ui_font_scope_test ${ANT_UI_FONT_SCOPE_TEST_SOURCES})
    target_include_directories(ant_ui_font_scope_test PRIVATE include shims/compat)
    target_link_libraries(ant_ui_font_scope_test PRIVATE Qt5::Widgets GTest::gtest)
  endif()

  # ---- 协议配置（ant_ui.json 的 protocol 段：心跳总开关 heartbeat_enabled 等）----
  set(ANT_UI_PROTOCOL_CONFIG_TEST_SOURCES
    test/unit/protocol_config_test.cpp
    src/protocol/protocol_config.cpp
    src/protocol/json_text.cpp)
  if(_ant_ui_catkin AND CATKIN_ENABLE_TESTING)
    catkin_add_gtest(ant_ui_protocol_config_test ${ANT_UI_PROTOCOL_CONFIG_TEST_SOURCES})
    if(TARGET ant_ui_protocol_config_test)
      target_include_directories(ant_ui_protocol_config_test PRIVATE include)
      target_link_libraries(ant_ui_protocol_config_test Qt5::Core)
      target_compile_definitions(ant_ui_protocol_config_test PRIVATE
        ANT_UI_CONFIG_JSON="${CMAKE_CURRENT_SOURCE_DIR}/ant_ui.json")
    endif()
  elseif(GTest_FOUND)
    add_executable(ant_ui_protocol_config_test ${ANT_UI_PROTOCOL_CONFIG_TEST_SOURCES})
    target_include_directories(ant_ui_protocol_config_test PRIVATE include)
    target_link_libraries(ant_ui_protocol_config_test PRIVATE Qt5::Core GTest::gtest)
    # 该测试文件没有自带 main（catkin_add_gtest 会提供），纯 CMake 构建时补 gtest_main。
    if(TARGET GTest::gtest_main)
      target_link_libraries(ant_ui_protocol_config_test PRIVATE GTest::gtest_main)
    endif()
    target_compile_definitions(ant_ui_protocol_config_test PRIVATE
      ANT_UI_CONFIG_JSON="${CMAKE_CURRENT_SOURCE_DIR}/ant_ui.json")
  endif()

  # ---- 点云测试（W3）----
  set(ANT_UI_POINTCLOUD_TEST_SOURCES
    test/unit/point_cloud_test.cpp
    src/view/point_cloud.cpp)
  if(_ant_ui_catkin AND CATKIN_ENABLE_TESTING)
    catkin_add_gtest(ant_ui_point_cloud_test ${ANT_UI_POINTCLOUD_TEST_SOURCES})
    if(TARGET ant_ui_point_cloud_test)
      target_include_directories(ant_ui_point_cloud_test PRIVATE include)
      target_link_libraries(ant_ui_point_cloud_test Qt5::Gui)
    endif()
  elseif(GTest_FOUND)
    add_executable(ant_ui_point_cloud_test ${ANT_UI_POINTCLOUD_TEST_SOURCES})
    target_include_directories(ant_ui_point_cloud_test PRIVATE include)
    target_link_libraries(ant_ui_point_cloud_test PRIVATE Qt5::Gui GTest::gtest)
  else()
    message(STATUS "未找到 GTest，跳过点云测试")
  endif()

  # ---- 点云栅格导出（pcd2grid）----
  set(ANT_UI_POINT_CLOUD_GRID_TEST_SOURCES
    test/unit/point_cloud_grid_export_test.cpp
    src/view/point_cloud_grid_export.cpp)
  if(_ant_ui_catkin AND CATKIN_ENABLE_TESTING)
    catkin_add_gtest(ant_ui_point_cloud_grid_test ${ANT_UI_POINT_CLOUD_GRID_TEST_SOURCES})
    if(TARGET ant_ui_point_cloud_grid_test)
      target_include_directories(ant_ui_point_cloud_grid_test PRIVATE include)
      target_link_libraries(ant_ui_point_cloud_grid_test Qt5::Gui ant_ui_pcd2grid)
    endif()
  elseif(GTest_FOUND)
    add_executable(ant_ui_point_cloud_grid_test ${ANT_UI_POINT_CLOUD_GRID_TEST_SOURCES})
    target_include_directories(ant_ui_point_cloud_grid_test PRIVATE include)
    target_link_libraries(ant_ui_point_cloud_grid_test PRIVATE
      Qt5::Gui GTest::gtest ant_ui_pcd2grid)
    if(TARGET GTest::gtest_main)
      target_link_libraries(ant_ui_point_cloud_grid_test PRIVATE GTest::gtest_main)
    endif()
  else()
    message(STATUS "未找到 GTest，跳过点云栅格导出测试")
  endif()

  # ---- 话题订阅配置（ant_ui.json 的 topics 段，兼容旧 topics.json）----
  set(ANT_UI_TOPIC_FILTER_TEST_SOURCES
    test/unit/topic_filter_test.cpp
    src/protocol/topic_filter.cpp
    src/protocol/json_text.cpp)
  if(_ant_ui_catkin AND CATKIN_ENABLE_TESTING)
    catkin_add_gtest(ant_ui_topic_filter_test ${ANT_UI_TOPIC_FILTER_TEST_SOURCES})
    if(TARGET ant_ui_topic_filter_test)
      target_include_directories(ant_ui_topic_filter_test PRIVATE include)
      target_link_libraries(ant_ui_topic_filter_test Qt5::Core)
    endif()
  elseif(GTest_FOUND)
    add_executable(ant_ui_topic_filter_test ${ANT_UI_TOPIC_FILTER_TEST_SOURCES})
    target_include_directories(ant_ui_topic_filter_test PRIVATE include)
    target_link_libraries(ant_ui_topic_filter_test PRIVATE Qt5::Core GTest::gtest)
  else()
    message(STATUS "未找到 GTest，跳过话题订阅配置测试")
  endif()

  # ---- 车体文件缓存（路径帧读取）----
  set(ANT_UI_REMOTE_FILE_TEST_SOURCES
    test/unit/remote_file_cache_test.cpp
    src/protocol/remote_file_cache.cpp)
  if(_ant_ui_catkin AND CATKIN_ENABLE_TESTING)
    catkin_add_gtest(ant_ui_remote_file_test ${ANT_UI_REMOTE_FILE_TEST_SOURCES})
    if(TARGET ant_ui_remote_file_test)
      target_include_directories(ant_ui_remote_file_test PRIVATE include)
      target_link_libraries(ant_ui_remote_file_test Qt5::Core)
    endif()
  elseif(GTest_FOUND)
    add_executable(ant_ui_remote_file_test ${ANT_UI_REMOTE_FILE_TEST_SOURCES})
    target_include_directories(ant_ui_remote_file_test PRIVATE include)
    target_link_libraries(ant_ui_remote_file_test PRIVATE Qt5::Core GTest::gtest)
  else()
    message(STATUS "未找到 GTest，跳过车体文件缓存测试")
  endif()

  # ---- 视图层数学测试（W1）----
  # 相机与 MarkerStore 不含 GL，可在无显示器环境运行。
  set(ANT_UI_VIEW_TEST_SOURCES
    test/unit/view_math_test.cpp
    src/view/camera.cpp
    src/view/marker_store.cpp
    src/view/ruler_ticks.cpp
    src/view/viewport_export_plan.cpp
  )
  set(ANT_UI_VIEW_TEST_LIBS Qt5::Gui Qt5::Widgets)
  if(_ant_ui_catkin AND CATKIN_ENABLE_TESTING)
    catkin_add_gtest(ant_ui_view_test ${ANT_UI_VIEW_TEST_SOURCES})
    if(TARGET ant_ui_view_test)
      target_include_directories(ant_ui_view_test PRIVATE include)
      target_link_libraries(ant_ui_view_test Qt5::Gui)
    endif()
  elseif(GTest_FOUND)
    add_executable(ant_ui_view_test ${ANT_UI_VIEW_TEST_SOURCES})
    target_include_directories(ant_ui_view_test PRIVATE include)
    target_link_libraries(ant_ui_view_test PRIVATE ${ANT_UI_VIEW_TEST_LIBS} GTest::gtest)
  else()
    message(STATUS "未找到 GTest，跳过视图层测试")
  endif()

  # ---- 车体 STL / PNG 显示模式（W6 / N1）：解析与变换，不需要 GL ----
  set(ANT_UI_VEHICLE_MODEL_TEST_SOURCES
    test/unit/vehicle_image_test.cpp
    test/unit/vehicle_model_test.cpp
    test/unit/vehicle_model_state_test.cpp
    src/view/camera.cpp
    src/view/stl_mesh.cpp
    src/view/vehicle_image.cpp
    src/view/vehicle_model_state.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ant_ui.qrc)
  if(_ant_ui_catkin AND CATKIN_ENABLE_TESTING)
    catkin_add_gtest(ant_ui_vehicle_model_test ${ANT_UI_VEHICLE_MODEL_TEST_SOURCES})
    if(TARGET ant_ui_vehicle_model_test)
      target_include_directories(ant_ui_vehicle_model_test PRIVATE include)
      target_link_libraries(ant_ui_vehicle_model_test Qt5::Gui)
      target_compile_definitions(ant_ui_vehicle_model_test PRIVATE
        ANT_UI_TOOL_ROOT_DIR="${ANT_UI_TOOL_ROOT}")
    endif()
  elseif(GTest_FOUND)
    add_executable(ant_ui_vehicle_model_test ${ANT_UI_VEHICLE_MODEL_TEST_SOURCES})
    target_include_directories(ant_ui_vehicle_model_test PRIVATE include)
    target_link_libraries(ant_ui_vehicle_model_test PRIVATE Qt5::Gui GTest::gtest)
    target_compile_definitions(ant_ui_vehicle_model_test PRIVATE
      ANT_UI_TOOL_ROOT_DIR="${ANT_UI_TOOL_ROOT}")
  else()
    message(STATUS "未找到 GTest，跳过车体模型测试")
  endif()

  # ---- 渲染 CPU 基准（W6 / N3）----
  # 1 万站点 + 1.5 万路径的单帧预算；不需要 GL，也不打开窗口。
  set(ANT_UI_RENDER_BENCH_SOURCES
    test/unit/render_bench_test.cpp
    src/view/marker_store.cpp
    src/view/text_layout.cpp
    src/view/camera.cpp)
  if(_ant_ui_catkin AND CATKIN_ENABLE_TESTING)
    catkin_add_gtest(ant_ui_render_bench ${ANT_UI_RENDER_BENCH_SOURCES})
    if(TARGET ant_ui_render_bench)
      target_include_directories(ant_ui_render_bench PRIVATE include)
      target_link_libraries(ant_ui_render_bench Qt5::Gui)
    endif()
  elseif(GTest_FOUND)
    add_executable(ant_ui_render_bench ${ANT_UI_RENDER_BENCH_SOURCES})
    target_include_directories(ant_ui_render_bench PRIVATE include)
    target_link_libraries(ant_ui_render_bench PRIVATE Qt5::Gui GTest::gtest)
  else()
    message(STATUS "未找到 GTest，跳过渲染基准")
  endif()

  # ---- 工具可移植层冒烟测试（W0）----
  # 验证 compat 头与工具业务层的语义一致：TXT 装载 → 导出 JSON → 回读 → Marker。
  if(ANT_UI_TOOL_AVAILABLE)
    # 画布替身会实例化 GlMapView，因此这几个视图实现也必须在链接里；
    # 测试本身仍然只验证业务层（不打开窗口）。
    set(ANT_UI_TOOL_TEST_SOURCES
      test/gui/tool_portable_test.cpp
      test/unit/vehicle_error_state_test.cpp
      src/view/marker_conversion.cpp
      src/view/marker_sink.cpp
      src/view/marker_store.cpp
      src/view/text_layout.cpp
      src/view/stl_mesh.cpp
      src/view/vehicle_image.cpp
      src/view/gl_map_view.cpp
      src/view/viewport_export_plan.cpp
      src/view/camera.cpp
      src/view/point_cloud.cpp
      src/storage/config_store.cpp
      src/protocol/json_text.cpp
      ${CMAKE_CURRENT_SOURCE_DIR}/ant_ui.qrc
      ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/view/map_view.h
      ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/view/gl_map_view.h)
    if(WIN32)
      list(APPEND ANT_UI_TOOL_TEST_SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/shims/tool_shim_win/signal_audio_web_dialog_stub.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/shims/tool_shim_win/signal_deployment_check_stub.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/shims/tool_shim_win/forklift_nav_deploy/ui/dialogs/signal_audio_web_dialog.h
        ${CMAKE_CURRENT_SOURCE_DIR}/shims/tool_shim_win/forklift_nav_deploy/ui/signal_deployment_check.h)
    endif()
    if(_ant_ui_catkin AND CATKIN_ENABLE_TESTING)
      catkin_add_gtest(ant_ui_tool_portable_test ${ANT_UI_TOOL_TEST_SOURCES})
      if(TARGET ant_ui_tool_portable_test)
        target_link_libraries(ant_ui_tool_portable_test ant_ui_tool_portable ant_ui_tool_canvas Qt5::Gui Qt5::Widgets)
        target_include_directories(ant_ui_tool_portable_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
      target_compile_definitions(ant_ui_tool_portable_test PRIVATE
          ANT_UI_TOOL_SAMPLE_MAP_DIR="${ANT_UI_TOOL_ROOT}/maps/load")
      endif()
    elseif(GTest_FOUND)
      add_executable(ant_ui_tool_portable_test ${ANT_UI_TOOL_TEST_SOURCES})
      target_link_libraries(ant_ui_tool_portable_test
        PRIVATE ant_ui_tool_portable ant_ui_tool_canvas Qt5::Gui Qt5::Widgets GTest::gtest)
      target_include_directories(ant_ui_tool_portable_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
      target_compile_definitions(ant_ui_tool_portable_test PRIVATE
        ANT_UI_TOOL_SAMPLE_MAP_DIR="${ANT_UI_TOOL_ROOT}/maps/load")
    else()
      message(STATUS "未找到 GTest，跳过工具可移植层测试")
    endif()

    # ---- 部署工具页（JSON v2）：打开 → 渲染 → 保存 → 重载（offscreen）----
    if(ANT_UI_DEPLOY_PAGE_AVAILABLE)
      set(ANT_UI_JSON_PAGE_TEST_SOURCES
        test/gui/json_editor_page_test.cpp
        src/tool/json_editor_page.cpp
        src/tool/map_properties.cpp
        src/tool/map_property_panel.cpp
        src/tool/map_ruler_widget.cpp
        src/tool/ndt_init_pose.cpp
        src/tool/raster_eraser.cpp
        src/tool/route_property_panel.cpp
        src/tool/station_property_panel.cpp
        src/tool/teleop_control_panel.cpp
        src/ui/ant_dialog.cpp
        src/ui/operation_log_dialog.cpp
        src/ui/point_cloud_transfer_progress_dialog.cpp
        src/ui/material_progress_bar.cpp
        src/ui/zone_station_dialog.cpp
        src/ui/ant_toggle_button.cpp
        src/ui/shortcut_catalog.cpp
        src/ui/shortcut_overview_dialog.cpp
        src/ui/ant_button.cpp
        src/ui/ant_base_input.cpp
        src/ui/ant_input.cpp
        src/ui/ant_combo_box.cpp
        src/ui/init_vehicle_pose_dialog.cpp
        src/ui/vehicle_realtime_info_dialog.cpp
        src/ui/vehicle_icon_adjust_popup.cpp
        src/ui/vehicle_file_browser_dialog.cpp
        # 导入点云后自动出图：页面直接使用 pcd2grid 转换 worker；
        # 画布替身的旧「导出图片」也引用同一对话框/转换核心。
        src/ui/point_cloud_export_dialog.cpp
        src/view/ruler_ticks.cpp
        src/view/gl_map_view.cpp
        src/view/vehicle_image.cpp
        src/view/marker_conversion.cpp
        src/view/marker_sink.cpp
        src/view/marker_store.cpp
        src/view/text_layout.cpp
        src/view/stl_mesh.cpp
        src/view/camera.cpp
        src/view/point_cloud.cpp
        src/view/point_cloud_grid_export.cpp
        src/view/point_cloud_grid_export_worker.cpp
        src/view/point_cloud_worker.cpp
        src/view/viewport_export_plan.cpp
        src/view/viewport_image_export_job.cpp
        src/view/font_settings.cpp
        src/storage/config_store.cpp
        src/storage/remote_fs.cpp
        src/storage/remote_vehicle_fs.cpp
        src/protocol/tcp_socket.cpp
        src/protocol/json_text.cpp
        src/protocol/frame_codec.cpp
        src/protocol/frame_queue.cpp
        src/protocol/vehicle_client.cpp
        # 文件来源切换/车体回写集成测试：进程内起 VehicleServer，fs 请求交给网关
        # 文件服务，不用连真实车体也能覆盖切换目标、Ctrl+S 回写、另存为切目录。
        src/protocol/vehicle_server.cpp
        ${ANT_UI_TOOL_ROOT}/src/bus/file_service.cpp
        # remote_vehicle_fs / vehicle_client 依赖这两份协议实现（与 ant_ui 目标保持一致）。
        src/protocol/protocol_config.cpp
        src/protocol/file_service_client.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/ant_ui.qrc
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/protocol/vehicle_client.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/protocol/vehicle_server.h
        ${ANT_UI_TOOL_ROOT}/include/forklift_nav_deploy/bus/file_service.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/tool/json_editor_page.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/tool/map_properties.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/tool/map_property_panel.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/tool/map_ruler_widget.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/tool/ndt_init_pose.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/tool/raster_eraser.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/tool/route_property_panel.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/tool/station_property_panel.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/tool/teleop_control_panel.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/ui/init_vehicle_pose_dialog.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/ui/vehicle_realtime_info_dialog.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/ui/vehicle_icon_adjust_popup.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/ui/vehicle_file_browser_dialog.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/ui/ant_dialog.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/ui/operation_log_dialog.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/ui/point_cloud_transfer_progress_dialog.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/ui/material_progress_bar.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/ui/ant_button.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/ui/ant_base_input.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/ui/ant_input.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/ui/ant_combo_box.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/ui/ant_toggle_button.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/ui/zone_station_dialog.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/ui/shortcut_catalog.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/ui/shortcut_overview_dialog.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/ui/point_cloud_export_dialog.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/view/map_image_layer.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/view/map_view.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/view/gl_map_view.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/view/point_cloud_grid_export.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/view/point_cloud_grid_export_worker.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/view/point_cloud_worker.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/view/viewport_export_plan.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/view/viewport_image_export_job.h
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/view/font_settings.h)
      # 部署工具页的「车体配置」action 引用工具的 SignalConfigDialog：Windows 上
      # 该对话框依赖音频试听 / 部署校验的桩实现（与 ant_ui.exe 同一套 tool_shim_win）。
      # 桩头带 Q_OBJECT，必须一起列入目标源，否则 AUTOMOC 不生成元对象、链接缺符号。
      if(WIN32)
        list(APPEND ANT_UI_JSON_PAGE_TEST_SOURCES
          ${CMAKE_CURRENT_SOURCE_DIR}/shims/tool_shim_win/signal_audio_web_dialog_stub.cpp
          ${CMAKE_CURRENT_SOURCE_DIR}/shims/tool_shim_win/signal_deployment_check_stub.cpp
          ${CMAKE_CURRENT_SOURCE_DIR}/shims/tool_shim_win/forklift_nav_deploy/ui/dialogs/signal_audio_web_dialog.h
          ${CMAKE_CURRENT_SOURCE_DIR}/shims/tool_shim_win/forklift_nav_deploy/ui/signal_deployment_check.h)
      endif()
      if(_ant_ui_catkin AND CATKIN_ENABLE_TESTING)
        catkin_add_gtest(ant_ui_json_page_test ${ANT_UI_JSON_PAGE_TEST_SOURCES})
        if(TARGET ant_ui_json_page_test)
          target_include_directories(ant_ui_json_page_test PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/include
            ${CMAKE_CURRENT_SOURCE_DIR}/test/support)
          if(UNIX AND NOT APPLE)
            set_target_properties(ant_ui_json_page_test PROPERTIES
              BUILD_RPATH "${HPSOCKET_LIB_DIR};${HPSOCKET_RUNTIME_DIR}")
          endif()
          target_link_libraries(ant_ui_json_page_test ant_ui_tool_portable ant_ui_tool_canvas Qt5::Gui Qt5::Network ${HPSOCKET_LIBRARY} ant_ui_pcd2grid ant_ui_zip)
          target_include_directories(ant_ui_json_page_test PRIVATE ${HPSOCKET_INCLUDE_DIR})
          target_compile_definitions(ant_ui_json_page_test PRIVATE
            ANT_UI_HAVE_TOOL
            ANT_UI_TOOL_SAMPLE_JSON_MAP_DIR="${ANT_UI_TOOL_ROOT}/schema/schema_v2/converted")
        endif()
      elseif(GTest_FOUND)
        add_executable(ant_ui_json_page_test ${ANT_UI_JSON_PAGE_TEST_SOURCES})
        target_include_directories(ant_ui_json_page_test PRIVATE
          ${CMAKE_CURRENT_SOURCE_DIR}/include
          ${CMAKE_CURRENT_SOURCE_DIR}/test/support)
        target_link_libraries(ant_ui_json_page_test
          PRIVATE ant_ui_tool_portable ant_ui_tool_canvas Qt5::Gui Qt5::Network ${HPSOCKET_LIBRARY} ant_ui_pcd2grid ant_ui_zip GTest::gtest)
        target_include_directories(ant_ui_json_page_test PRIVATE ${HPSOCKET_INCLUDE_DIR})
        target_compile_definitions(ant_ui_json_page_test PRIVATE
          ANT_UI_HAVE_TOOL
          ANT_UI_TOOL_SAMPLE_JSON_MAP_DIR="${ANT_UI_TOOL_ROOT}/schema/schema_v2/converted")
      endif()
    endif()  # ANT_UI_DEPLOY_PAGE_AVAILABLE

    # ---- 视图冒烟：真实地图驱动视图（offscreen，无需显示器）----
    # 带 Q_OBJECT 的视图头必须作为目标源出现，否则 AUTOMOC 不生成信号实现。
    set(ANT_UI_MAP_SMOKE_HEADERS
      ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/view/map_view.h
      ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/view/gl_map_view.h
      ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/view/map_view_window.h
      ${CMAKE_CURRENT_SOURCE_DIR}/include/ant_ui/ui/ant_dialog.h)
    set(ANT_UI_MAP_SMOKE_SOURCES
      test/gui/map_view_smoke_test.cpp
      src/view/gl_map_view.cpp
      src/view/viewport_export_plan.cpp
      src/view/vehicle_image.cpp
      src/view/marker_conversion.cpp
      src/view/marker_store.cpp
      src/view/text_layout.cpp
      src/view/stl_mesh.cpp
      src/view/camera.cpp
      src/view/point_cloud.cpp
      src/storage/config_store.cpp
      src/protocol/json_text.cpp
      src/ui/ant_dialog.cpp
      src/view/map_view_window.cpp
      ${CMAKE_CURRENT_SOURCE_DIR}/ant_ui.qrc)
    # Windows 上工具的可移植层引用音频试听 / 部署校验的桩实现（与 ant_ui.exe、
    # ant_ui_json_page_test 同一套 tool_shim_win）；缺了会在链接期报未定义符号。
    if(WIN32)
      list(APPEND ANT_UI_MAP_SMOKE_SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/shims/tool_shim_win/signal_audio_web_dialog_stub.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/shims/tool_shim_win/signal_deployment_check_stub.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/shims/tool_shim_win/forklift_nav_deploy/ui/dialogs/signal_audio_web_dialog.h
        ${CMAKE_CURRENT_SOURCE_DIR}/shims/tool_shim_win/forklift_nav_deploy/ui/signal_deployment_check.h)
    endif()
    if(_ant_ui_catkin AND CATKIN_ENABLE_TESTING)
      catkin_add_gtest(ant_ui_map_view_smoke ${ANT_UI_MAP_SMOKE_SOURCES}
        ${ANT_UI_MAP_SMOKE_HEADERS})
      if(TARGET ant_ui_map_view_smoke)
        target_include_directories(ant_ui_map_view_smoke PRIVATE
          ${CMAKE_CURRENT_SOURCE_DIR}/include)
        target_link_libraries(ant_ui_map_view_smoke ant_ui_tool_portable ant_ui_tool_canvas Qt5::Gui)
        target_compile_definitions(ant_ui_map_view_smoke PRIVATE
          ANT_UI_HAVE_TOOL
          ANT_UI_TOOL_ROOT_DIR="${ANT_UI_TOOL_ROOT}"
          ANT_UI_TOOL_SAMPLE_MAP_DIR="${ANT_UI_TOOL_ROOT}/maps/load")
      endif()
    elseif(GTest_FOUND)
      add_executable(ant_ui_map_view_smoke ${ANT_UI_MAP_SMOKE_SOURCES}
        ${ANT_UI_MAP_SMOKE_HEADERS})
      target_include_directories(ant_ui_map_view_smoke PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include)
      target_link_libraries(ant_ui_map_view_smoke
        PRIVATE ant_ui_tool_portable ant_ui_tool_canvas Qt5::Gui GTest::gtest)
      target_compile_definitions(ant_ui_map_view_smoke PRIVATE
        ANT_UI_HAVE_TOOL
        ANT_UI_TOOL_ROOT_DIR="${ANT_UI_TOOL_ROOT}"
        ANT_UI_TOOL_SAMPLE_MAP_DIR="${ANT_UI_TOOL_ROOT}/maps/load")
    endif()
  endif()

  # 纯 CMake 构建（笔记本 / 无 ROS）不会经过 catkin_add_gtest，
  # 这里统一把已生成的测试注册到 ctest；无显示器时用 offscreen。
  if(NOT _ant_ui_catkin)
    enable_testing()
    foreach(_ant_ui_test
        ant_ui_protocol_test
        ant_ui_frame_v2_test
        ant_ui_frame_pipeline_test
        ant_ui_frame_dispatcher_test
        ant_ui_ui_lag_test
        ant_ui_debug_store_test
        ant_ui_tool1_page_test
        ant_ui_file_service_test
        ant_ui_link_integration_test
        ant_ui_link_health_test
        ant_ui_teleop_test
        ant_ui_protocol_interop_test
        ant_ui_protocol_config_test
        ant_ui_topic_filter_test
        ant_ui_config_test
        ant_ui_zip_test
        ant_ui_connection_prompt_test
        ant_ui_status_popup_test
        ant_ui_font_scope_test
        ant_ui_point_cloud_test
        ant_ui_view_test
        ant_ui_render_bench
        ant_ui_vehicle_model_test
        ant_ui_tool_portable_test
        ant_ui_json_page_test
        ant_ui_map_view_smoke)
      if(TARGET ${_ant_ui_test})
        add_test(NAME ${_ant_ui_test} COMMAND ${_ant_ui_test})
        set_tests_properties(${_ant_ui_test} PROPERTIES
          ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
        # 链接 HP-Socket 的测试同样需要运行库软链目录（catkin 分支已单独设置）。
        if(UNIX AND NOT APPLE)
          set_target_properties(${_ant_ui_test} PROPERTIES
            BUILD_RPATH "${HPSOCKET_LIB_DIR};${HPSOCKET_RUNTIME_DIR}")
        endif()
      endif()
    endforeach()
  endif()
endif()

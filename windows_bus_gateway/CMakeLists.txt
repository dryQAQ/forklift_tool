cmake_minimum_required(VERSION 3.5)
project(windows_bus_gateway CXX)

# ============================================================================
# windows_bus_gateway —— 车体侧数据接口网关（独立包）
#
# 把 ROS 话题转成协议 v2（16 字节帧头，v1 兼容）JSON 帧，经 TCP 推给 Windows 上的 ant_ui。
# 只依赖 ROS 基础 + Qt5Core + yaml-cpp + SQLite 3 + HP-Socket，
# **不依赖 rviz / PCL / OpenCV / 编辑器**。
#
# 两种构建方式，产同一个可执行文件 windows_bus_gateway：
#   A) catkin 工作区：  catkin_make --pkg windows_bus_gateway
#   B) 纯 CMake：       cmake -S . -B build && cmake --build build
#      需要先 source ROS 环境；本目录可单独拷到任意位置构建。
# ============================================================================

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

# ---------------------------------------------------------------- 选项 --
option(WBGW_BUILD_TESTS "构建单元测试（需要 gtest）" ON)
# 旧版本把该开关定义为 BOOL=ON 且默认强制开启。升级后清掉旧缓存项，改由 AUTO
# 重新检测，避免旧机器的缓存继续强制开启感知依赖而阻断编译。
if(DEFINED WBGW_ENABLE_PERCEPTION_BRIDGE AND NOT DEFINED WBGW_OPTION_SCHEMA_VERSION)
  get_property(_wbgw_old_perception_type CACHE WBGW_ENABLE_PERCEPTION_BRIDGE PROPERTY TYPE)
  if(_wbgw_old_perception_type STREQUAL "BOOL" AND WBGW_ENABLE_PERCEPTION_BRIDGE)
    unset(WBGW_ENABLE_PERCEPTION_BRIDGE CACHE)
  endif()
endif()
if(NOT DEFINED WBGW_ENABLE_PERCEPTION_BRIDGE)
  set(WBGW_ENABLE_PERCEPTION_BRIDGE "AUTO" CACHE STRING
      "感知控制台桥接 ROS 后端：AUTO=依赖齐全才启用，ON=强制启用，OFF=关闭")
endif()
set_property(CACHE WBGW_ENABLE_PERCEPTION_BRIDGE PROPERTY STRINGS AUTO ON OFF)
set(WBGW_OPTION_SCHEMA_VERSION 2 CACHE INTERNAL "WBGW CMake 选项迁移版本")

string(TOUPPER "${WBGW_ENABLE_PERCEPTION_BRIDGE}" _wbgw_perception_mode)
if(_wbgw_perception_mode MATCHES "^(ON|TRUE|1)$")
  set(_wbgw_perception_requested ON)
elseif(_wbgw_perception_mode MATCHES "^(OFF|FALSE|0)$")
  set(_wbgw_perception_requested OFF)
elseif(_wbgw_perception_mode STREQUAL "AUTO")
  set(_wbgw_perception_requested AUTO)
else()
  message(FATAL_ERROR
    "WBGW_ENABLE_PERCEPTION_BRIDGE 只能是 AUTO、ON 或 OFF（当前：${WBGW_ENABLE_PERCEPTION_BRIDGE}）")
endif()

set(WBGW_PERCEPTION_MSG_COMPONENTS
  autoware_msgs forklift_perception_business
  forklift_3d_protection op_trajectory_evaluator_v2)

# 车体的感知消息包经常与网关不在同一个工作区，且控制脚本默认只 source
# external_ws/devel/setup.bash（没有 perception_console_noetic）。
# 只靠当前 CMAKE_PREFIX_PATH 时 find_package 会全部 NOTFOUND，AUTO 就误把桥接关掉，
# 表现为“连着车体但 pong 永远没有 perception-console”。
# 在 AUTO 检测前补充车体上的常见安装前缀；已显式提供的 CMAKE_PREFIX_PATH 和
# AUTO/ON/OFF 仍按原逻辑生效。候选目录不存在时直接跳过。
if(NOT _wbgw_perception_requested STREQUAL "OFF")
  set(_wbgw_perception_prefix_candidates "")
  get_filename_component(_wbgw_perception_work_root
    "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
  # noetic 的 Business 接口包（七个服务/全部生成头都在这里）。
  list(APPEND _wbgw_perception_prefix_candidates
    "${_wbgw_perception_work_root}/perception_console_noetic/devel"
    "${_wbgw_perception_work_root}/perception_console_noetic/install")
  if(DEFINED ENV{HOME})
    list(APPEND _wbgw_perception_prefix_candidates
      "$ENV{HOME}/work/perception_console_noetic/devel"
      "$ENV{HOME}/work/perception_console_noetic/install")
  endif()
  foreach(_wbgw_candidate IN LISTS _wbgw_perception_prefix_candidates)
    if(IS_DIRECTORY "${_wbgw_candidate}")
      list(FIND CMAKE_PREFIX_PATH "${_wbgw_candidate}" _wbgw_prefix_index)
      if(_wbgw_prefix_index EQUAL -1)
        list(APPEND CMAKE_PREFIX_PATH "${_wbgw_candidate}")
        message(STATUS "感知桥接: 追加依赖搜索前缀 ${_wbgw_candidate}")
      endif()
    endif()
  endforeach()
endif()

# 感知桥接仅在感知消息包及其关键生成头都齐全时启用。只看 find_package 成功不够：
# 现场可能装着旧版本包（缺 DeletePerceptionProfile.h 等），配置能通过但编译失败。
set(WBGW_PERCEPTION_BRIDGE_ENABLED OFF)
set(_wbgw_perception_include_hints "")
if(NOT _wbgw_perception_requested STREQUAL "OFF")
  set(_wbgw_perception_missing_packages "")
  foreach(_pkg IN LISTS WBGW_PERCEPTION_MSG_COMPONENTS)
    find_package(${_pkg} QUIET)
    if(NOT ${_pkg}_FOUND)
      list(APPEND _wbgw_perception_missing_packages "${_pkg}")
    else()
      foreach(_dir IN LISTS ${_pkg}_INCLUDE_DIRS)
        if(EXISTS "${_dir}")
          list(APPEND _wbgw_perception_include_hints "${_dir}")
        endif()
      endforeach()
    endif()
  endforeach()

  set(_wbgw_perception_required_headers
    autoware_msgs/VehicleStatus.h
    forklift_perception_business/DeletePerceptionProfile.h
    forklift_perception_business/ListPerceptionProfiles.h
    forklift_perception_business/ForkliftPerceptionFilterConfigSnapshot.h
    forklift_3d_protection/SafetyFeedback.h
    forklift_3d_protection/SafetyStatus.h
    op_trajectory_evaluator_v2/TrajectoryAvoidanceStatus.h)
  set(_wbgw_perception_missing_headers "")
  if(NOT _wbgw_perception_missing_packages)
    foreach(_hdr IN LISTS _wbgw_perception_required_headers)
      unset(_wbgw_found_perception_header CACHE)
      find_path(_wbgw_found_perception_header NAMES ${_hdr}
        PATHS ${_wbgw_perception_include_hints} NO_DEFAULT_PATH)
      if(NOT _wbgw_found_perception_header)
        list(APPEND _wbgw_perception_missing_headers "${_hdr}")
      endif()
    endforeach()
  endif()

  if(_wbgw_perception_missing_packages OR _wbgw_perception_missing_headers)
    set(_wbgw_perception_reason "")
    if(_wbgw_perception_missing_packages)
      string(APPEND _wbgw_perception_reason
        "找不到消息包: ${_wbgw_perception_missing_packages}")
    endif()
    if(_wbgw_perception_missing_headers)
      if(_wbgw_perception_reason)
        string(APPEND _wbgw_perception_reason "；")
      endif()
      string(APPEND _wbgw_perception_reason
        "消息包缺少关键头文件: ${_wbgw_perception_missing_headers}")
    endif()

    if(_wbgw_perception_requested STREQUAL "ON")
      message(FATAL_ERROR
        "WBGW_ENABLE_PERCEPTION_BRIDGE=ON，但感知桥接依赖不齐全：${_wbgw_perception_reason}。\n"
        "请先 source 包含这些消息包的工作区（或把其安装前缀加入 CMAKE_PREFIX_PATH），"
        "或改回默认 AUTO / OFF。")
    else()
      message(STATUS "感知桥接: 自动关闭（${_wbgw_perception_reason}）")
    endif()
  else()
    set(WBGW_PERCEPTION_BRIDGE_ENABLED ON)
    message(STATUS "感知桥接: 已启用（自动检测到感知消息包）")
  endif()
else()
  message(STATUS "感知桥接: 已关闭 (WBGW_ENABLE_PERCEPTION_BRIDGE=OFF)")
endif()

set(HPSOCKET_ROOT "" CACHE PATH
    "HP-Socket 6.x 根目录（含 include/hpsocket 与 lib/hpsocket/x64）")

# ------------------------------------------------------------ ROS 依赖 --
# 只有真正的 catkin 工作区构建才调用 catkin_package()；
# 纯 CMake 下即使能找到 catkin 也不能调用（没有 devel 空间）。
find_package(catkin QUIET COMPONENTS roscpp roslib std_msgs geometry_msgs topic_tools)

# catkin 自己也会在纯 CMake 下把 CATKIN_DEVEL_PREFIX 设成 <build>/devel，
# 因此只能看它是否来自工作区（即已存在于 CMakeCache）来判断。
get_property(_wbgw_catkin_devel CACHE CATKIN_DEVEL_PREFIX PROPERTY VALUE)

set(WBGW_IS_CATKIN OFF)
if(catkin_FOUND AND _wbgw_catkin_devel)
  set(WBGW_IS_CATKIN ON)
  set(_wbgw_perception_catkin_depends "")
  if(WBGW_PERCEPTION_BRIDGE_ENABLED)
    set(_wbgw_perception_catkin_depends ${WBGW_PERCEPTION_MSG_COMPONENTS})
  endif()
  catkin_package(
    INCLUDE_DIRS include
    LIBRARIES windows_bus_gateway_core
    CATKIN_DEPENDS roscpp roslib std_msgs geometry_msgs topic_tools
      ${_wbgw_perception_catkin_depends}
  )
  set(WBGW_ROS_INCLUDE_DIRS ${catkin_INCLUDE_DIRS})
  set(WBGW_ROS_LIBRARIES ${catkin_LIBRARIES})
  message(STATUS "构建模式: catkin 工作区")
else()
  foreach(_pkg roscpp roslib std_msgs geometry_msgs topic_tools)
    find_package(${_pkg} REQUIRED)
    list(APPEND WBGW_ROS_INCLUDE_DIRS ${${_pkg}_INCLUDE_DIRS})
    list(APPEND WBGW_ROS_LIBRARIES ${${_pkg}_LIBRARIES})
  endforeach()
  message(STATUS "构建模式: 纯 CMake（非工作区）")
endif()

if(WBGW_PERCEPTION_BRIDGE_ENABLED)
  foreach(_pkg IN LISTS WBGW_PERCEPTION_MSG_COMPONENTS)
    foreach(_dir IN LISTS ${_pkg}_INCLUDE_DIRS)
      if(EXISTS "${_dir}")
        list(APPEND WBGW_ROS_INCLUDE_DIRS "${_dir}")
      endif()
    endforeach()
    foreach(_lib IN LISTS ${_pkg}_LIBRARIES)
      # 旧 autoware 安装包的 *Config.cmake 会把 /usr/lib/.../libyaml-cpp.so.0.5.2
      # 写进 libraries；该文件在新机器上不存在，会报“没有规则可制作目标”。
      # yaml-cpp 已由上面的 find_library 解析为本机实际库，这里丢弃旧条目。
      if(_lib MATCHES "yaml-cpp")
        message(STATUS "忽略 ${_pkg} 配置中的旧 yaml-cpp 路径: ${_lib}")
        continue()
      endif()
      if(IS_ABSOLUTE "${_lib}" AND NOT EXISTS "${_lib}")
        message(STATUS "忽略 ${_pkg} 配置中不存在的库: ${_lib}")
        continue()
      endif()
      list(APPEND WBGW_ROS_LIBRARIES "${_lib}")
    endforeach()
  endforeach()
endif()

# ------------------------------------------------------------ Qt / yaml --
find_package(Qt5 REQUIRED COMPONENTS Core)
# 随包提供 SQLite 公共头文件。Ubuntu 的运行库只有版本化文件名。
set(VEHICLE_LOG_SQLITE_INCLUDE "${CMAKE_CURRENT_SOURCE_DIR}/third_party/sqlite3/include")
if(NOT EXISTS "${VEHICLE_LOG_SQLITE_INCLUDE}/sqlite3.h")
  message(FATAL_ERROR "网关源码包缺少 third_party/sqlite3/include/sqlite3.h，请完整复制 third_party 目录")
endif()
unset(VEHICLE_LOG_SQLITE_LIBRARY CACHE)
find_library(VEHICLE_LOG_SQLITE_LIBRARY NAMES libsqlite3.so.0 sqlite3)
if(NOT VEHICLE_LOG_SQLITE_LIBRARY)
  message(FATAL_ERROR "车体日志在线快照需要 SQLite 3 运行库 libsqlite3.so.0，请检查车体系统的库路径")
endif()
message(STATUS "SQLite 3: ${VEHICLE_LOG_SQLITE_LIBRARY}")

set(WBGW_YAML_INCLUDE_DIRS "")
find_package(yaml-cpp QUIET)
# 不要直接链接 yaml-cpp 的 imported target：部分发行版的 yaml-cpp-targets-*.cmake
# 会把带版本号的绝对路径（如 /usr/lib/x86_64-linux-gnu/libyaml-cpp.so.0.5.2）写进
# Makefile。build 目录换到另一台机器/另一个系统后，这个文件不存在就会报
# “没有规则可制作目标 ...libyaml-cpp.so.0.5.2”。优先用 find_library 解析本机存在
# 的库文件；只有找不到时才退回 imported target，并且先确认其文件确实存在。
unset(WBGW_YAML_LIBRARY CACHE)
unset(WBGW_YAML_INCLUDE_DIR CACHE)
find_path(WBGW_YAML_INCLUDE_DIR yaml-cpp/yaml.h HINTS ${YAML_CPP_INCLUDE_DIR})
find_library(WBGW_YAML_LIBRARY NAMES yaml-cpp libyaml-cpp)
if(NOT WBGW_YAML_LIBRARY AND TARGET yaml-cpp)
  get_target_property(_wbgw_yaml_location yaml-cpp IMPORTED_LOCATION_RELEASE)
  if(NOT _wbgw_yaml_location)
    get_target_property(_wbgw_yaml_location yaml-cpp IMPORTED_LOCATION)
  endif()
  if(_wbgw_yaml_location AND EXISTS "${_wbgw_yaml_location}")
    set(WBGW_YAML_LIBRARY yaml-cpp)
  endif()
endif()
if(NOT WBGW_YAML_INCLUDE_DIR OR NOT WBGW_YAML_LIBRARY)
  message(FATAL_ERROR "未找到可用的 yaml-cpp。Ubuntu: sudo apt install libyaml-cpp-dev；如果 build/ 是从其它机器拷来的，请先删除 build/ 再重新配置")
endif()
set(WBGW_YAML_INCLUDE_DIRS ${WBGW_YAML_INCLUDE_DIR})
message(STATUS "yaml-cpp: ${WBGW_YAML_LIBRARY}")

# ------------------------------------------------------------ HP-Socket --
# 网关用的是 **C++ 版** `libhpsocket`（CTcpServer/CTcpClient），
# 不是 ant_ui 用的 C API `libhpsocket4c` —— 两者不能互换。
#
# 查找顺序：显式 HPSOCKET_ROOT > 包内 third_party > 常见安装位置 > /usr/local。
# 注意官方 Linux 包布局是 <root>/lib/hpsocket/x64/libhpsocket.so，
# 少了 x64 这一层就会"明明装了却找不到"。
set(HPSOCKET_ROOT "" CACHE PATH
    "HP-Socket 6.x 根目录（含 include/hpsocket 与 lib/hpsocket/x64/libhpsocket.so）")
if(NOT HPSOCKET_ROOT AND DEFINED ENV{HPSOCKET_ROOT})
  set(HPSOCKET_ROOT "$ENV{HPSOCKET_ROOT}")
endif()

set(_wbgw_hp_roots "")
if(HPSOCKET_ROOT)
  list(APPEND _wbgw_hp_roots "${HPSOCKET_ROOT}")
endif()
# 随源码包自带的版本优先于机器上"碰巧存在"的库，保证移植后行为可复现。
list(APPEND _wbgw_hp_roots "${CMAKE_CURRENT_SOURCE_DIR}/third_party/hp-socket")
if(DEFINED ENV{HOME})
  list(APPEND _wbgw_hp_roots
    "$ENV{HOME}/hp-socket" "$ENV{HOME}/sdk/hp-socket" "$ENV{HOME}/sdk/hp-socket-linux")
endif()
list(APPEND _wbgw_hp_roots "/opt/hp-socket" "/usr/local")

set(_wbgw_hp_include_hints "")
set(_wbgw_hp_lib_hints "")
foreach(_root IN LISTS _wbgw_hp_roots)
  list(APPEND _wbgw_hp_include_hints "${_root}/include")
  list(APPEND _wbgw_hp_lib_hints
    "${_root}/lib/hpsocket/x64"
    "${_root}/lib/x64"
    "${_root}/lib")
endforeach()

find_path(WBGW_HPSOCKET_INCLUDE_DIR hpsocket/HPSocket.h
  HINTS ${_wbgw_hp_include_hints})
find_library(WBGW_HPSOCKET_LIBRARY NAMES hpsocket
  HINTS ${_wbgw_hp_lib_hints})

if(NOT WBGW_HPSOCKET_INCLUDE_DIR OR NOT WBGW_HPSOCKET_LIBRARY)
  # 诊断：区分"完全没装"与"只装了 C API 版（ant_ui 用的那个）"
  find_library(_wbgw_hpsocket4c NAMES hpsocket4c HINTS ${_wbgw_hp_lib_hints})

  set(_wbgw_hp_searched "")
  foreach(_p IN LISTS _wbgw_hp_include_hints _wbgw_hp_lib_hints)
    string(APPEND _wbgw_hp_searched "  - ${_p}\n")
  endforeach()

  set(_wbgw_hp_extra "")
  if(_wbgw_hpsocket4c)
    string(APPEND _wbgw_hp_extra
      "\n注意：找到了 C API 版 ${_wbgw_hpsocket4c}，但网关需要 **C++ 版 libhpsocket**。\n"
      "两者不能互换：libhpsocket4c 只有 HP_* 函数，没有 CTcpServer/CTcpClient 类。\n")
  endif()

  message(FATAL_ERROR
    "未找到 HP-Socket 的 C++ 库 libhpsocket。\n"
    "${_wbgw_hp_extra}"
    "已查找的位置：\n${_wbgw_hp_searched}"
    "\n三种修法（任选其一）：\n"
    "  A) 指向已有的 SDK：\n"
    "     cmake ... -DHPSOCKET_ROOT=/path/to/hp-socket   或 export HPSOCKET_ROOT=...\n"
    "     （该目录下应有 include/hpsocket/HPSocket.h 与 lib/hpsocket/x64/libhpsocket.so）\n"
    "  B) 让源码包自带：\n"
    "     ./tools/vendor_hp_socket.sh --from /path/to/hp-socket\n"
    "     生成 third_party/hp-socket 后重新 cmake\n"
    "  C) 装成系统库：libhpsocket.so 放进 /usr/local/lib 并 sudo ldconfig\n"
    "\n本机常见位置：~/hp-socket（HP-Socket 6.0.9 Linux 包解压后的根目录）。")
endif()
message(STATUS "HP-Socket: ${WBGW_HPSOCKET_LIBRARY}")
message(STATUS "HP-Socket 头文件: ${WBGW_HPSOCKET_INCLUDE_DIR}")

# 发行库名是 libhpsocket.so，SONAME 却是 libhpsocket.so.6。构建目录放一份
# **实体拷贝**而不是绝对路径软链：整个 build/ 拷到别的机器/路径后，$ORIGIN RPATH
# 仍能直接找到 libhpsocket.so.6（软链指向旧机器的绝对路径会导致运行时报
# “libhpsocket.so.6: cannot open shared object file”）。
get_filename_component(WBGW_HPSOCKET_LIB_DIR "${WBGW_HPSOCKET_LIBRARY}" DIRECTORY)
set(WBGW_HPSOCKET_RUNTIME_DIR "${CMAKE_BINARY_DIR}/hpsocket-runtime")
file(MAKE_DIRECTORY "${WBGW_HPSOCKET_RUNTIME_DIR}")
foreach(_alias libhpsocket.so.6 libhpsocket.so)
  # 先删掉可能存在的旧软链/损坏文件，再拷贝实体库（内容相同则不动）。
  execute_process(COMMAND ${CMAKE_COMMAND} -E remove
    "${WBGW_HPSOCKET_RUNTIME_DIR}/${_alias}")
  execute_process(COMMAND ${CMAKE_COMMAND} -E copy_if_different
    "${WBGW_HPSOCKET_LIBRARY}" "${WBGW_HPSOCKET_RUNTIME_DIR}/${_alias}")
endforeach()

# ---------------------------------------------------------------- 源文件 --
set(WBGW_CORE_SOURCES
  src/frame.cpp
  src/json_util.cpp
  src/projection.cpp
  src/encoder.cpp
  src/topic_table.cpp
  src/twist_command.cpp
  src/keyboard_control_command.cpp
  src/keyboard_control_message.cpp
  src/topic_registry.cpp
  src/topic_slot.cpp
  src/msg_definition.cpp
  src/generic_decoder.cpp
  src/file_service.cpp
  src/vehicle_log_service.cpp
  src/bus_paths.cpp
)

set(WBGW_CORE_HEADERS
  include/windows_bus_gateway/frame.h
  include/windows_bus_gateway/json_util.h
  include/windows_bus_gateway/projection.h
  include/windows_bus_gateway/encoder.h
  include/windows_bus_gateway/topic_spec.h
  include/windows_bus_gateway/topic_table.h
  include/windows_bus_gateway/twist_command.h
  include/windows_bus_gateway/keyboard_control_command.h
  include/windows_bus_gateway/keyboard_control_message.h
  include/windows_bus_gateway/topic_registry.h
  include/windows_bus_gateway/topic_slot.h
  include/windows_bus_gateway/msg_definition.h
  include/windows_bus_gateway/generic_decoder.h
  include/windows_bus_gateway/file_service.h
  include/windows_bus_gateway/bus_paths.h
  include/windows_bus_gateway/protocol_rules.h
  include/windows_bus_gateway/error_code.h
)

set(WBGW_GATEWAY_SOURCES
  src/gateway_server.cpp
  src/ros_bridge.cpp
  src/bus_runtime.cpp
  src/perception_bridge.cpp
)

set(WBGW_GATEWAY_HEADERS
  include/windows_bus_gateway/gateway_server.h
  include/windows_bus_gateway/ros_bridge.h
  include/windows_bus_gateway/bus_runtime.h
  include/windows_bus_gateway/perception_bridge.h
)

if(WBGW_PERCEPTION_BRIDGE_ENABLED)
  list(APPEND WBGW_GATEWAY_SOURCES src/ros_perception_backend.cpp)
  list(APPEND WBGW_GATEWAY_HEADERS
    include/windows_bus_gateway/ros_perception_backend.h)
endif()

# 核心层使用 Qt、yaml-cpp、SQLite 3 和 roslib（只用包路径），不含 HP-Socket。
add_library(windows_bus_gateway_core STATIC
  ${WBGW_CORE_SOURCES} ${WBGW_CORE_HEADERS})
target_include_directories(windows_bus_gateway_core PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/include
  ${WBGW_ROS_INCLUDE_DIRS}
  ${WBGW_YAML_INCLUDE_DIRS}
  PRIVATE ${VEHICLE_LOG_SQLITE_INCLUDE})
target_link_libraries(windows_bus_gateway_core PUBLIC
  Qt5::Core ${WBGW_YAML_LIBRARY} ${WBGW_ROS_LIBRARIES}
  PRIVATE ${VEHICLE_LOG_SQLITE_LIBRARY})

add_executable(windows_bus_gateway
  src/main.cpp ${WBGW_GATEWAY_SOURCES} ${WBGW_GATEWAY_HEADERS})
if(WBGW_PERCEPTION_BRIDGE_ENABLED)
  target_compile_definitions(windows_bus_gateway PRIVATE WBGW_ENABLE_PERCEPTION_BRIDGE=1)
endif()
target_include_directories(windows_bus_gateway PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/include
  ${WBGW_ROS_INCLUDE_DIRS}
  ${WBGW_HPSOCKET_INCLUDE_DIR})
target_link_libraries(windows_bus_gateway PRIVATE
  windows_bus_gateway_core ${WBGW_HPSOCKET_LIBRARY} ${WBGW_ROS_LIBRARIES})

if(WBGW_IS_CATKIN)
  add_dependencies(windows_bus_gateway
    ${${PROJECT_NAME}_EXPORTED_TARGETS} ${catkin_EXPORTED_TARGETS})
endif()

set_target_properties(windows_bus_gateway PROPERTIES
  # $ORIGIN 让 build/ 整体移动/拷贝后仍能找到 build/hpsocket-runtime；
  # 绝对路径只作为本机兜底，不作为唯一依赖。
  BUILD_RPATH "$ORIGIN/hpsocket-runtime;$ORIGIN;${WBGW_HPSOCKET_LIB_DIR}"
  INSTALL_RPATH "$ORIGIN;$ORIGIN/../lib;${WBGW_HPSOCKET_LIB_DIR}")

if(UNIX AND NOT APPLE)
  target_link_libraries(windows_bus_gateway PRIVATE pthread)
endif()

# ---------------------------------------------------------------- 安装 --
if(WBGW_IS_CATKIN)
  install(TARGETS windows_bus_gateway
    RUNTIME DESTINATION ${CATKIN_PACKAGE_BIN_DESTINATION})
  install(DIRECTORY launch/ DESTINATION ${CATKIN_PACKAGE_SHARE_DESTINATION}/launch)
  install(DIRECTORY config/ DESTINATION ${CATKIN_PACKAGE_SHARE_DESTINATION}/config)
  install(DIRECTORY include/ DESTINATION ${CATKIN_PACKAGE_INCLUDE_DESTINATION})
  install(PROGRAMS
    tools/windows_bus_gateway_ctl.sh
    tools/install_windows_bus_gateway_service.sh
    DESTINATION ${CATKIN_PACKAGE_BIN_DESTINATION})
else()
  include(GNUInstallDirs)
  install(TARGETS windows_bus_gateway RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  install(DIRECTORY config/ DESTINATION ${CMAKE_INSTALL_DATADIR}/windows_bus_gateway)
endif()

# ---------------------------------------------------------------- 测试 --
if(WBGW_BUILD_TESTS)
  find_package(GTest QUIET)
  if(GTest_FOUND)
    enable_testing()

    add_executable(windows_bus_gateway_file_service_test
      test/file_service_test.cpp src/file_service.cpp)
    target_include_directories(windows_bus_gateway_file_service_test PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_link_libraries(windows_bus_gateway_file_service_test PRIVATE
      Qt5::Core GTest::gtest_main GTest::gtest)
    add_test(NAME windows_bus_gateway_file_service
             COMMAND windows_bus_gateway_file_service_test)

    add_executable(windows_bus_gateway_vehicle_log_test
      test/vehicle_log_service_test.cpp)
    target_include_directories(windows_bus_gateway_vehicle_log_test PRIVATE
      ${VEHICLE_LOG_SQLITE_INCLUDE})
    target_link_libraries(windows_bus_gateway_vehicle_log_test PRIVATE
      windows_bus_gateway_core ${VEHICLE_LOG_SQLITE_LIBRARY} GTest::gtest)
    add_test(NAME windows_bus_gateway_vehicle_log
             COMMAND windows_bus_gateway_vehicle_log_test)

    add_executable(windows_bus_gateway_frame_test
      test/frame_test.cpp src/frame.cpp)
    target_include_directories(windows_bus_gateway_frame_test PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_link_libraries(windows_bus_gateway_frame_test PRIVATE
      GTest::gtest_main GTest::gtest)
    add_test(NAME windows_bus_gateway_frame
             COMMAND windows_bus_gateway_frame_test)

    # v2 通道/模式规则：header-only，只依赖 Qt Core，用来锁住 D5/D7 两条决策。
    add_executable(windows_bus_gateway_protocol_rules_test
      test/protocol_rules_test.cpp)
    target_include_directories(windows_bus_gateway_protocol_rules_test PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_link_libraries(windows_bus_gateway_protocol_rules_test PRIVATE
      Qt5::Core GTest::gtest_main GTest::gtest)
    add_test(NAME windows_bus_gateway_protocol_rules
             COMMAND windows_bus_gateway_protocol_rules_test)

    add_executable(windows_bus_gateway_discovery_test
      test/discovery_test.cpp src/topic_registry.cpp)
    target_include_directories(windows_bus_gateway_discovery_test PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_link_libraries(windows_bus_gateway_discovery_test PRIVATE
      GTest::gtest_main GTest::gtest)
    add_test(NAME windows_bus_gateway_discovery
             COMMAND windows_bus_gateway_discovery_test)

    # 配置层单测：只编 topic_table.cpp（Qt Core + yaml-cpp），不带 ROS / HP-Socket。
    add_executable(windows_bus_gateway_config_test
      test/topic_table_test.cpp src/topic_table.cpp)
    target_include_directories(windows_bus_gateway_config_test PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/include
      ${WBGW_YAML_INCLUDE_DIRS})
    target_link_libraries(windows_bus_gateway_config_test PRIVATE
      Qt5::Core ${WBGW_YAML_LIBRARY} GTest::gtest_main GTest::gtest)
    add_test(NAME windows_bus_gateway_config
             COMMAND windows_bus_gateway_config_test)

    # 下行 TwistStamped 的 JSON 解析：纯 Qt Core，不依赖 ROS。
    add_executable(windows_bus_gateway_twist_test
      test/twist_command_test.cpp src/twist_command.cpp)
    target_include_directories(windows_bus_gateway_twist_test PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_link_libraries(windows_bus_gateway_twist_test PRIVATE
      Qt5::Core GTest::gtest_main GTest::gtest)
    add_test(NAME windows_bus_gateway_twist
             COMMAND windows_bus_gateway_twist_test)

    # 下行 KeyboardControl 的 JSON 解析：纯 Qt Core，不依赖 ROS。
    add_executable(windows_bus_gateway_keyboard_control_test
      test/keyboard_control_command_test.cpp src/keyboard_control_command.cpp)
    target_include_directories(windows_bus_gateway_keyboard_control_test PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_link_libraries(windows_bus_gateway_keyboard_control_test PRIVATE
      Qt5::Core GTest::gtest_main GTest::gtest)
    add_test(NAME windows_bus_gateway_keyboard_control
             COMMAND windows_bus_gateway_keyboard_control_test)

    # 下行 KeyboardControl 的 ROS 线格式：MD5 / 完整定义 / 78 字节样例。
    add_executable(windows_bus_gateway_keyboard_control_message_test
      test/keyboard_control_message_test.cpp
      src/keyboard_control_message.cpp
      src/keyboard_control_command.cpp)
    target_include_directories(windows_bus_gateway_keyboard_control_message_test PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_link_libraries(windows_bus_gateway_keyboard_control_message_test PRIVATE
      Qt5::Core GTest::gtest_main GTest::gtest)
    add_test(NAME windows_bus_gateway_keyboard_control_message
             COMMAND windows_bus_gateway_keyboard_control_message_test)

    message(STATUS "单元测试: 已启用（file_service / frame / protocol_rules / discovery / config / twist / keyboard_control / keyboard_control_message）")
  else()
    message(STATUS "未找到 GTest，跳过单元测试（sudo apt install libgtest-dev）")
  endif()
endif()

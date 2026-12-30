cmake_minimum_required(VERSION 3.0.2)
project(forklift_nav_deploy)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

# 设置 C++ 标准
add_compile_options(-std=c++17)

# OpenMP 支持（用于点云并行处理）
find_package(OpenMP)
if(OpenMP_CXX_FOUND)
    add_compile_options(-fopenmp)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} ${OpenMP_CXX_FLAGS}")
    message(STATUS "OpenMP enabled: ${OpenMP_CXX_FLAGS}")
else()
    message(STATUS "OpenMP not found, parallel processing disabled")
endif()

# 查找依赖
find_package(catkin REQUIRED COMPONENTS
  roscpp
  roslib
  std_msgs
  geometry_msgs
  nav_msgs
  visualization_msgs
  rviz
  sensor_msgs
  tf
  pcl_conversions
  pcl_ros
)

# PCL 依赖
find_package(PCL REQUIRED)

# OpenCV 依赖 (用于点云转图片)
find_package(OpenCV REQUIRED COMPONENTS core imgproc imgcodecs highgui)
message(STATUS "OpenCV version: ${OpenCV_VERSION}")

# yaml-cpp 依赖（使用pkg-config或手动查找）
find_path(YAML_CPP_INCLUDE_DIR yaml-cpp/yaml.h)
find_library(YAML_CPP_LIBRARY NAMES yaml-cpp)
set(YAML_CPP_LIBRARIES ${YAML_CPP_LIBRARY})
find_path(LIBYAML_INCLUDE_DIR yaml.h)
find_library(LIBYAML_LIBRARY NAMES yaml)
if(NOT LIBYAML_INCLUDE_DIR OR NOT LIBYAML_LIBRARY)
  message(FATAL_ERROR "libyaml is required for preserving YAML comments; install libyaml-dev")
endif()

# Qt5 依赖
find_package(Qt5 REQUIRED COMPONENTS Core Gui Widgets)

# 设置 Qt5 自动处理 MOC
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

# 显式为命名空间中的 QObject 类运行 MOC
# 这解决了命名空间中 Q_OBJECT 的编译问题
set(MAP_MANAGER_MOC_HEADERS
  ${CMAKE_CURRENT_SOURCE_DIR}/include/forklift_nav_deploy/manager/map_manager.h)
qt5_wrap_cpp(MAP_MANAGER_MOCS ${MAP_MANAGER_MOC_HEADERS})

set(SHARED_UI_MOC_HEADERS
  ${CMAKE_CURRENT_SOURCE_DIR}/include/forklift_nav_deploy/ui/editor_action_set.h
  ${CMAKE_CURRENT_SOURCE_DIR}/include/forklift_nav_deploy/ui/editor_log_widget.h
  ${CMAKE_CURRENT_SOURCE_DIR}/include/forklift_nav_deploy/ui/layout/editor_layout_manager.h
  ${CMAKE_CURRENT_SOURCE_DIR}/include/forklift_nav_deploy/ui/dialogs/editor_search_dialog.h)
qt5_wrap_cpp(SHARED_UI_MOCS ${SHARED_UI_MOC_HEADERS})

set(RVIZ_EMBED_MOC_HEADERS
  ${CMAKE_CURRENT_SOURCE_DIR}/include/forklift_nav_deploy/ui/rviz_embed_widget.h)
qt5_wrap_cpp(RVIZ_EMBED_MOCS ${RVIZ_EMBED_MOC_HEADERS})

set(LEGACY_UI_MOC_HEADERS
  ${CMAKE_CURRENT_SOURCE_DIR}/include/forklift_nav_deploy/ui/map_canvas_widget.h
  ${CMAKE_CURRENT_SOURCE_DIR}/include/forklift_nav_deploy/ui/station_list_widget.h
  ${CMAKE_CURRENT_SOURCE_DIR}/include/forklift_nav_deploy/ui/path_list_widget.h
  ${CMAKE_CURRENT_SOURCE_DIR}/include/forklift_nav_deploy/ui/property_panel.h
  ${CMAKE_CURRENT_SOURCE_DIR}/include/forklift_nav_deploy/ui/dialogs/curve_path_dialog.h
  ${CMAKE_CURRENT_SOURCE_DIR}/include/forklift_nav_deploy/ui/handlers/ruler_measure_handler.h
  ${CMAKE_CURRENT_SOURCE_DIR}/include/forklift_nav_deploy/ui/handlers/virtual_path_handler.h
  ${CMAKE_CURRENT_SOURCE_DIR}/include/forklift_nav_deploy/ui/handlers/box_selection_handler.h
  ${CMAKE_CURRENT_SOURCE_DIR}/include/forklift_nav_deploy/ui/handlers/curve_control_handler.h
  ${CMAKE_CURRENT_SOURCE_DIR}/include/forklift_nav_deploy/ui/layout/rviz_marker_publisher.h
  ${CMAKE_CURRENT_SOURCE_DIR}/include/forklift_nav_deploy/ui/dialogs/station_dialogs.h
  ${CMAKE_CURRENT_SOURCE_DIR}/include/forklift_nav_deploy/ui/dialogs/add_path_dialog.h
  ${CMAKE_CURRENT_SOURCE_DIR}/include/forklift_nav_deploy/ui/handlers/context_menu_handler.h
  ${CMAKE_CURRENT_SOURCE_DIR}/include/forklift_nav_deploy/ui/handlers/station_move_handler.h
  ${CMAKE_CURRENT_SOURCE_DIR}/include/forklift_nav_deploy/ui/curve_path_panel.h
  ${CMAKE_CURRENT_SOURCE_DIR}/include/forklift_nav_deploy/ui/operation_command.h
  ${CMAKE_CURRENT_SOURCE_DIR}/include/forklift_nav_deploy/ui/undo_redo/undo_redo_manager.h
  ${CMAKE_CURRENT_SOURCE_DIR}/include/forklift_nav_deploy/ui/station_module/station_module.h)
qt5_wrap_cpp(LEGACY_UI_MOCS ${LEGACY_UI_MOC_HEADERS})

set(SIGNAL_UI_MOC_HEADERS
  ${CMAKE_CURRENT_SOURCE_DIR}/include/forklift_nav_deploy/ui/signal_deployment_check.h
  ${CMAKE_CURRENT_SOURCE_DIR}/include/forklift_nav_deploy/ui/signal_audio_web_session.h
  ${CMAKE_CURRENT_SOURCE_DIR}/include/forklift_nav_deploy/ui/dialogs/signal_config_dialog.h
  ${CMAKE_CURRENT_SOURCE_DIR}/include/forklift_nav_deploy/ui/vehicle_error_monitor.h
  ${CMAKE_CURRENT_SOURCE_DIR}/include/forklift_nav_deploy/ui/vehicle_error_widget.h)
qt5_wrap_cpp(SIGNAL_UI_MOCS ${SIGNAL_UI_MOC_HEADERS})

set(POINT_CLOUD_MOC_HEADERS
  ${CMAKE_CURRENT_SOURCE_DIR}/include/forklift_nav_deploy/point_cloud/point_cloud_manager.h
  ${CMAKE_CURRENT_SOURCE_DIR}/include/forklift_nav_deploy/point_cloud/point_cloud_widget.h
  ${CMAKE_CURRENT_SOURCE_DIR}/include/forklift_nav_deploy/ui/image_export_worker.h)
qt5_wrap_cpp(POINT_CLOUD_MOCS ${POINT_CLOUD_MOC_HEADERS})

set(APP_MOC_HEADERS
  ${CMAKE_CURRENT_SOURCE_DIR}/include/forklift_nav_deploy/ui/deploy_main_window.h
  ${CMAKE_CURRENT_SOURCE_DIR}/include/forklift_nav_deploy/ui/editor_mode_widget.h
  ${CMAKE_CURRENT_SOURCE_DIR}/include/forklift_nav_deploy/ui/ndt_init_pose_writer.h
  ${CMAKE_CURRENT_SOURCE_DIR}/include/forklift_nav_deploy/ui/dialogs/ndt_init_pose_dialog.h)
qt5_wrap_cpp(APP_MOCS ${APP_MOC_HEADERS})

###################################
### catkin specific configuration ###
###################################
# The project version in package.xml
# generate equations for adding dependencies
set(Qt5_INCLUDE_DIRS ${Qt5Core_INCLUDE_DIRS} ${Qt5Gui_INCLUDE_DIRS} ${Qt5Widgets_INCLUDE_DIRS})
set(Qt5_LIBRARIES ${Qt5Core_LIBRARIES} ${Qt5Gui_LIBRARIES} ${Qt5Widgets_LIBRARIES})

catkin_package(
  INCLUDE_DIRS include
  LIBRARIES data_lib txt_loader_lib map_manager_lib shared_ui_lib rviz_embed_lib ui_lib point_cloud_lib
  CATKIN_DEPENDS roscpp roslib std_msgs geometry_msgs nav_msgs visualization_msgs rviz sensor_msgs tf
  DEPENDS Qt5 PCL
)

###########
## Build ##
###########

# 包含目录
include_directories(
  include
  ${catkin_INCLUDE_DIRS}
  ${rviz_INCLUDE_DIRS}
  ${PCL_INCLUDE_DIRS}
  ${OpenCV_INCLUDE_DIRS}
  ${Qt5Core_INCLUDE_DIRS}
  ${Qt5Gui_INCLUDE_DIRS}
  ${Qt5Widgets_INCLUDE_DIRS}
)

# ============ 数据结构库 ============
set(DATA_LIB_SOURCES
  src/core/enums.cpp
  src/core/station.cpp
  src/core/map_data.cpp
)

add_library(data_lib STATIC
  ${DATA_LIB_SOURCES}
)

add_dependencies(data_lib ${${PROJECT_NAME}_EXPORTED_TARGETS} ${catkin_EXPORTED_TARGETS})

target_link_libraries(data_lib
  ${catkin_LIBRARIES}
  ${Qt5Core_LIBRARIES}
)

# ============ TXT -> JSON 单向导出（不依赖 JSON 编辑器模型） ============
add_library(txt_json_export_lib STATIC
  src/export/txt_to_json_exporter.cpp
)
add_dependencies(txt_json_export_lib ${${PROJECT_NAME}_EXPORTED_TARGETS} ${catkin_EXPORTED_TARGETS})
target_link_libraries(txt_json_export_lib
  data_lib
  json_core_lib
  ${Qt5Core_LIBRARIES}
)

# ============ JSON schema_v2 独立工作区 ============
add_library(json_core_lib STATIC
  src/json/json_batch_node_generator.cpp
  include/forklift_nav_deploy/json/json_batch_node_generator.h
  src/json/json_curve_fit.cpp
  include/forklift_nav_deploy/json/json_curve_fit.h
  src/json/json_durable_io.cpp
  include/forklift_nav_deploy/json/json_durable_io.h
  include/forklift_nav_deploy/json/json_edge_types.h
  src/json/json_map_document.cpp
  include/forklift_nav_deploy/json/json_map_document.h
  src/json/json_map_service.cpp
  include/forklift_nav_deploy/json/json_map_service.h
  src/json/json_map_workspace.cpp
  include/forklift_nav_deploy/json/json_map_workspace.h
)
add_dependencies(json_core_lib ${${PROJECT_NAME}_EXPORTED_TARGETS} ${catkin_EXPORTED_TARGETS})
target_link_libraries(json_core_lib
  ${Qt5Core_LIBRARIES}
  ${Qt5Widgets_LIBRARIES}
)

add_library(json_ui_lib STATIC
  src/ui/json_editor_widget.cpp
  include/forklift_nav_deploy/ui/json_editor_widget.h
  src/ui/json_value_editor.cpp
  include/forklift_nav_deploy/ui/json_value_editor.h
  src/ui/json_duplicate_edge_dialog.cpp
  include/forklift_nav_deploy/ui/json_duplicate_edge_dialog.h
  src/ui/dialogs/zone_station_dialog.cpp
  include/forklift_nav_deploy/ui/dialogs/zone_station_dialog.h
  include/forklift_nav_deploy/ui/zone_station_data.h
)
add_library(json_render_lib STATIC
  src/json/json_rviz_marker_builder.cpp
  include/forklift_nav_deploy/json/json_rviz_marker_builder.h
)
add_dependencies(json_render_lib ${${PROJECT_NAME}_EXPORTED_TARGETS} ${catkin_EXPORTED_TARGETS})
target_link_libraries(json_render_lib
  json_core_lib
  ${catkin_LIBRARIES}
  ${Qt5Core_LIBRARIES}
)

# ============ 协议无关编辑器外壳 ============
add_library(shared_ui_lib STATIC
  src/ui/editor_action_set.cpp
  include/forklift_nav_deploy/ui/editor_action_set.h
  src/ui/editor_log_widget.cpp
  include/forklift_nav_deploy/ui/editor_log_widget.h
  src/ui/layout/editor_layout_manager.cpp
  include/forklift_nav_deploy/ui/layout/editor_layout_manager.h
  src/ui/vehicle_model_selector.cpp
  include/forklift_nav_deploy/ui/vehicle_model_selector.h
  src/ui/vehicle_model_defaults.cpp
  include/forklift_nav_deploy/ui/vehicle_model_defaults.h
  src/ui/dialogs/editor_search_dialog.cpp
  include/forklift_nav_deploy/ui/dialogs/editor_search_dialog.h
  ${SHARED_UI_MOCS}
)
add_dependencies(shared_ui_lib ${${PROJECT_NAME}_EXPORTED_TARGETS} ${catkin_EXPORTED_TARGETS})
target_link_libraries(shared_ui_lib
  ${catkin_LIBRARIES}
  ${Qt5Core_LIBRARIES}
  ${Qt5Gui_LIBRARIES}
  ${Qt5Widgets_LIBRARIES}
)

add_dependencies(json_ui_lib ${${PROJECT_NAME}_EXPORTED_TARGETS} ${catkin_EXPORTED_TARGETS})
target_include_directories(json_ui_lib PRIVATE ${YAML_CPP_INCLUDE_DIR})
target_link_libraries(json_ui_lib
  json_core_lib
  json_render_lib
  shared_ui_lib
  point_cloud_lib
  ui_lib
  rviz_embed_lib
  ${catkin_LIBRARIES}
  ${Qt5Core_LIBRARIES}
  ${Qt5Gui_LIBRARIES}
  ${Qt5Widgets_LIBRARIES}
  ${YAML_CPP_LIBRARIES}
)

# ============ TXT 加载器库 ============
set(TXT_LOADER_SOURCES
  src/loader/txt_loader.cpp
)

add_library(txt_loader_lib STATIC
  ${TXT_LOADER_SOURCES}
)

add_dependencies(txt_loader_lib ${${PROJECT_NAME}_EXPORTED_TARGETS} ${catkin_EXPORTED_TARGETS})

target_link_libraries(txt_loader_lib
  data_lib
  ${catkin_LIBRARIES}
  ${Qt5Core_LIBRARIES}
)

# ============ 地图管理器 ============
set(MANAGER_SOURCES
  src/manager/map_manager.cpp
  src/manager/map_service.cpp
)

add_library(map_manager_lib STATIC
  ${MANAGER_SOURCES}
  ${MAP_MANAGER_MOCS}
)

add_dependencies(map_manager_lib ${${PROJECT_NAME}_EXPORTED_TARGETS} ${catkin_EXPORTED_TARGETS})

target_link_libraries(map_manager_lib
  data_lib
  txt_loader_lib
  ${catkin_LIBRARIES}
  ${Qt5Core_LIBRARIES}
)

# ============ UI 组件库 ============
set(UI_LIB_SOURCES
  src/ui/station_list_widget.cpp
  src/ui/map_canvas_widget.cpp
  src/ui/property_panel.cpp
  src/ui/path_list_widget.cpp
  src/ui/dialogs/curve_path_dialog.cpp
  src/ui/curve_path_panel.cpp
  src/ui/handlers/ruler_measure_handler.cpp
  src/ui/handlers/virtual_path_handler.cpp
  src/ui/handlers/box_selection_handler.cpp
  src/ui/handlers/curve_control_handler.cpp
  src/ui/layout/rviz_marker_publisher.cpp
  src/ui/dialogs/station_dialogs.cpp
  src/ui/dialogs/add_path_dialog.cpp
  src/ui/handlers/context_menu_handler.cpp
  src/ui/handlers/station_move_handler.cpp
  src/ui/operation_command.cpp
  src/ui/undo_redo/undo_redo_manager.cpp
  src/ui/station_module/station_module.cpp
)

add_library(ui_lib STATIC
  ${UI_LIB_SOURCES}
  ${LEGACY_UI_MOCS}
)

add_dependencies(ui_lib ${${PROJECT_NAME}_EXPORTED_TARGETS} ${catkin_EXPORTED_TARGETS})

target_link_libraries(ui_lib
  data_lib
  map_manager_lib
  shared_ui_lib
  ${catkin_LIBRARIES}
  ${Qt5Core_LIBRARIES}
  ${Qt5Gui_LIBRARIES}
  ${Qt5Widgets_LIBRARIES}
  ${YAML_CPP_LIBRARIES}
)

add_library(signal_config_lib STATIC
  src/ui/config_file_transaction.cpp
  src/ui/signal_config_document.cpp
  src/ui/signal_config_paths.cpp
  src/ui/signal_config_validation.cpp
  src/ui/yaml_value_utils.cpp
  src/ui/yaml_source_editor.cpp
)
target_include_directories(signal_config_lib PRIVATE ${LIBYAML_INCLUDE_DIR})
add_dependencies(signal_config_lib ${catkin_EXPORTED_TARGETS})
target_link_libraries(signal_config_lib
  ${roscpp_LIBRARIES}
  ${roslib_LIBRARIES}
  ${Qt5Core_LIBRARIES}
  ${YAML_CPP_LIBRARIES}
  ${LIBYAML_LIBRARY}
)

add_library(signal_ui_lib STATIC
  src/ui/signal_deployment_check.cpp
  src/ui/mp3_file_io.cpp
  src/ui/signal_audio_web_session.cpp
  src/ui/dialogs/signal_audio_web_dialog.cpp
  src/ui/dialogs/signal_config_dialog.cpp
  src/ui/vehicle_error_monitor.cpp
  src/ui/vehicle_error_widget.cpp
  ${SIGNAL_UI_MOCS}
)
add_dependencies(signal_ui_lib ${catkin_EXPORTED_TARGETS})
target_link_libraries(signal_ui_lib
  signal_config_lib
  ${Qt5Core_LIBRARIES}
  ${Qt5Gui_LIBRARIES}
  ${Qt5Widgets_LIBRARIES}
  ${YAML_CPP_LIBRARIES}
)
# RViz is used by both editor implementations. Keep its
# implementation outside the executable so every consumer can link it.
add_library(rviz_embed_lib STATIC
  src/ui/rviz_embed_widget.cpp
  ${RVIZ_EMBED_MOCS}
)
add_dependencies(rviz_embed_lib ${${PROJECT_NAME}_EXPORTED_TARGETS} ${catkin_EXPORTED_TARGETS})
target_link_libraries(rviz_embed_lib
  ${catkin_LIBRARIES}
  ${rviz_LIBRARIES}
  ${PCL_LIBRARIES}
  ${Qt5Core_LIBRARIES}
  ${Qt5Gui_LIBRARIES}
  ${Qt5Widgets_LIBRARIES}
)
target_link_libraries(shared_ui_lib rviz_embed_lib)
target_link_libraries(ui_lib rviz_embed_lib)

# ============ 点云管理库 ============
set(POINT_CLOUD_LIB_SOURCES
  src/point_cloud/point_cloud_manager.cpp
  src/point_cloud/point_cloud_widget.cpp
  src/point_cloud/point_cloud_to_image.cpp
  src/ui/image_export_worker.cpp
  src/ui/editor_point_cloud_controller.cpp
  include/forklift_nav_deploy/ui/editor_point_cloud_controller.h
)

add_library(point_cloud_lib STATIC
  ${POINT_CLOUD_LIB_SOURCES}
  ${POINT_CLOUD_MOCS}
)

add_dependencies(point_cloud_lib ${${PROJECT_NAME}_EXPORTED_TARGETS} ${catkin_EXPORTED_TARGETS})

target_link_libraries(point_cloud_lib
  data_lib
  ${catkin_LIBRARIES}
  ${PCL_LIBRARIES}
  ${YAML_CPP_LIBRARIES}
  ${OpenCV_LIBS}
  ${Qt5Core_LIBRARIES}
  ${Qt5Gui_LIBRARIES}
  ${Qt5Widgets_LIBRARIES}
  OpenMP::OpenMP_CXX
)

# ============ 主程序 ============
set(APP_SOURCES
  src/main.cpp
  src/ui/deploy_main_window.cpp
  src/ui/editor_mode_widget.cpp
  src/ui/ndt_init_pose_writer.cpp
  src/ui/dialogs/ndt_init_pose_dialog.cpp
)

add_library(editor_host_lib STATIC
  src/ui/editor_protocol_host.cpp
  include/forklift_nav_deploy/ui/editor_protocol_host.h
)
add_dependencies(editor_host_lib ${${PROJECT_NAME}_EXPORTED_TARGETS} ${catkin_EXPORTED_TARGETS})
target_link_libraries(editor_host_lib
  json_ui_lib
  point_cloud_lib
  ${Qt5Core_LIBRARIES}
  ${Qt5Gui_LIBRARIES}
  ${Qt5Widgets_LIBRARIES}
)

add_executable(forklift_nav_editor
  ${APP_SOURCES}
  ${APP_MOCS}
)

add_dependencies(forklift_nav_editor ${${PROJECT_NAME}_EXPORTED_TARGETS} ${catkin_EXPORTED_TARGETS})
target_include_directories(forklift_nav_editor PRIVATE ${YAML_CPP_INCLUDE_DIR})

target_link_libraries(forklift_nav_editor
  data_lib
  txt_loader_lib
  map_manager_lib
  ui_lib
  signal_ui_lib
  txt_json_export_lib
  json_core_lib
  json_ui_lib
  editor_host_lib
  point_cloud_lib
  rviz_embed_lib
  ${catkin_LIBRARIES}
  ${rviz_LIBRARIES}
  ${PCL_LIBRARIES}
  ${Qt5Core_LIBRARIES}
  ${Qt5Gui_LIBRARIES}
  ${Qt5Widgets_LIBRARIES}
  ${YAML_CPP_LIBRARIES}
)

#############
## Install ##
#############

# 安装可执行文件
install(TARGETS forklift_nav_editor
  ARCHIVE DESTINATION ${CATKIN_PACKAGE_LIB_DESTINATION}
  LIBRARY DESTINATION ${CATKIN_PACKAGE_LIB_DESTINATION}
  RUNTIME DESTINATION ${CATKIN_PACKAGE_BIN_DESTINATION}
)

# 安装头文件
install(DIRECTORY include/
  DESTINATION ${CATKIN_PACKAGE_INCLUDE_DESTINATION}
)

# 安装 launch 文件
install(DIRECTORY launch/
  DESTINATION ${CATKIN_PACKAGE_SHARE_DESTINATION}/launch
)

# 安装配置文件
install(DIRECTORY config/
  DESTINATION ${CATKIN_PACKAGE_SHARE_DESTINATION}/config
)

# Desktop shortcut helpers and their icon are installed with the package.
install(PROGRAMS
  scripts/install_desktop_shortcut.sh
  scripts/launch_editor.sh
  DESTINATION ${CATKIN_PACKAGE_BIN_DESTINATION}
)
install(FILES
  ${CMAKE_CURRENT_SOURCE_DIR}/icons/ant_ranger.jpg
  DESTINATION ${CATKIN_PACKAGE_SHARE_DESTINATION}/icons
)

# Install or refresh the current user's menu shortcut after package installation.
set(_desktop_shortcut_install_code [=[
if(NOT DEFINED ENV{DESTDIR} OR "$ENV{DESTDIR}" STREQUAL "")
  set(_shortcut_script
    "${CMAKE_INSTALL_PREFIX}/@CATKIN_PACKAGE_BIN_DESTINATION@/install_desktop_shortcut.sh")
  if(EXISTS "${_shortcut_script}")
    execute_process(
      COMMAND "${_shortcut_script}"
      RESULT_VARIABLE _shortcut_result
    )
    if(NOT _shortcut_result EQUAL 0)
      message(FATAL_ERROR
        "Failed to create the forklift_nav_deploy desktop shortcut (exit ${_shortcut_result})")
    endif()
  else()
    message(FATAL_ERROR "Installed shortcut helper not found: ${_shortcut_script}")
  endif()
endif()
]=])
string(CONFIGURE "${_desktop_shortcut_install_code}" _desktop_shortcut_install_code @ONLY)
install(CODE "${_desktop_shortcut_install_code}")

# 安装车体模型资源
install(DIRECTORY models/
  DESTINATION ${CATKIN_PACKAGE_SHARE_DESTINATION}/models
)

# 安装地图目录
install(DIRECTORY maps/
  DESTINATION ${CATKIN_PACKAGE_SHARE_DESTINATION}/maps
)

install(DIRECTORY 新定义/
  DESTINATION ${CATKIN_PACKAGE_SHARE_DESTINATION}/schema_v2
)

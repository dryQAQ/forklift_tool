# generated from catkin/cmake/template/pkgConfig.cmake.in

# append elements to a list and remove existing duplicates from the list
# copied from catkin/cmake/list_append_deduplicate.cmake to keep pkgConfig
# self contained
macro(_list_append_deduplicate listname)
  if(NOT "${ARGN}" STREQUAL "")
    if(${listname})
      list(REMOVE_ITEM ${listname} ${ARGN})
    endif()
    list(APPEND ${listname} ${ARGN})
  endif()
endmacro()

# append elements to a list if they are not already in the list
# copied from catkin/cmake/list_append_unique.cmake to keep pkgConfig
# self contained
macro(_list_append_unique listname)
  foreach(_item ${ARGN})
    list(FIND ${listname} ${_item} _index)
    if(_index EQUAL -1)
      list(APPEND ${listname} ${_item})
    endif()
  endforeach()
endmacro()

# pack a list of libraries with optional build configuration keywords
# copied from catkin/cmake/catkin_libraries.cmake to keep pkgConfig
# self contained
macro(_pack_libraries_with_build_configuration VAR)
  set(${VAR} "")
  set(_argn ${ARGN})
  list(LENGTH _argn _count)
  set(_index 0)
  while(${_index} LESS ${_count})
    list(GET _argn ${_index} lib)
    if("${lib}" MATCHES "^(debug|optimized|general)$")
      math(EXPR _index "${_index} + 1")
      if(${_index} EQUAL ${_count})
        message(FATAL_ERROR "_pack_libraries_with_build_configuration() the list of libraries '${ARGN}' ends with '${lib}' which is a build configuration keyword and must be followed by a library")
      endif()
      list(GET _argn ${_index} library)
      list(APPEND ${VAR} "${lib}${CATKIN_BUILD_CONFIGURATION_KEYWORD_SEPARATOR}${library}")
    else()
      list(APPEND ${VAR} "${lib}")
    endif()
    math(EXPR _index "${_index} + 1")
  endwhile()
endmacro()

# unpack a list of libraries with optional build configuration keyword prefixes
# copied from catkin/cmake/catkin_libraries.cmake to keep pkgConfig
# self contained
macro(_unpack_libraries_with_build_configuration VAR)
  set(${VAR} "")
  foreach(lib ${ARGN})
    string(REGEX REPLACE "^(debug|optimized|general)${CATKIN_BUILD_CONFIGURATION_KEYWORD_SEPARATOR}(.+)$" "\\1;\\2" lib "${lib}")
    list(APPEND ${VAR} "${lib}")
  endforeach()
endmacro()


if(autoware_msgs_CONFIG_INCLUDED)
  return()
endif()
set(autoware_msgs_CONFIG_INCLUDED TRUE)

# set variables for source/devel/install prefixes
if("FALSE" STREQUAL "TRUE")
  set(autoware_msgs_SOURCE_PREFIX /home/autoware/work/autoware.ai/src/autoware/messages/autoware_msgs)
  set(autoware_msgs_DEVEL_PREFIX /home/autoware/work/autoware.ai/build/autoware_msgs/devel)
  set(autoware_msgs_INSTALL_PREFIX "")
  set(autoware_msgs_PREFIX ${autoware_msgs_DEVEL_PREFIX})
else()
  set(autoware_msgs_SOURCE_PREFIX "")
  set(autoware_msgs_DEVEL_PREFIX "")
  set(autoware_msgs_INSTALL_PREFIX /home/autoware/work/autoware.ai/install/autoware_msgs)
  set(autoware_msgs_PREFIX ${autoware_msgs_INSTALL_PREFIX})
endif()

# warn when using a deprecated package
if(NOT "" STREQUAL "")
  set(_msg "WARNING: package 'autoware_msgs' is deprecated")
  # append custom deprecation text if available
  if(NOT "" STREQUAL "TRUE")
    set(_msg "${_msg} ()")
  endif()
  message("${_msg}")
endif()

# flag project as catkin-based to distinguish if a find_package()-ed project is a catkin project
set(autoware_msgs_FOUND_CATKIN_PROJECT TRUE)

if(NOT "include " STREQUAL " ")
  set(autoware_msgs_INCLUDE_DIRS "")
  set(_include_dirs "include")
  if(NOT " " STREQUAL " ")
    set(_report "Check the issue tracker '' and consider creating a ticket if the problem has not been reported yet.")
  elseif(NOT " " STREQUAL " ")
    set(_report "Check the website '' for information and consider reporting the problem.")
  else()
    set(_report "Report the problem to the maintainer 'Yusuke Fujii <yusuke.fujii@tier4.jp>' and request to fix the problem.")
  endif()
  foreach(idir ${_include_dirs})
    if(IS_ABSOLUTE ${idir} AND IS_DIRECTORY ${idir})
      set(include ${idir})
    elseif("${idir} " STREQUAL "include ")
      get_filename_component(include "${autoware_msgs_DIR}/../../../include" ABSOLUTE)
      if(NOT IS_DIRECTORY ${include})
        message(FATAL_ERROR "Project 'autoware_msgs' specifies '${idir}' as an include dir, which is not found.  It does not exist in '${include}'.  ${_report}")
      endif()
    else()
      message(FATAL_ERROR "Project 'autoware_msgs' specifies '${idir}' as an include dir, which is not found.  It does neither exist as an absolute directory nor in '\${prefix}/${idir}'.  ${_report}")
    endif()
    _list_append_unique(autoware_msgs_INCLUDE_DIRS ${include})
  endforeach()
endif()

set(libraries "")
foreach(library ${libraries})
  # keep build configuration keywords, target names and absolute libraries as-is
  if("${library}" MATCHES "^(debug|optimized|general)$")
    list(APPEND autoware_msgs_LIBRARIES ${library})
  elseif(${library} MATCHES "^-l")
    list(APPEND autoware_msgs_LIBRARIES ${library})
  elseif(${library} MATCHES "^-")
    # This is a linker flag/option (like -pthread)
    # There's no standard variable for these, so create an interface library to hold it
    if(NOT autoware_msgs_NUM_DUMMY_TARGETS)
      set(autoware_msgs_NUM_DUMMY_TARGETS 0)
    endif()
    # Make sure the target name is unique
    set(interface_target_name "catkin::autoware_msgs::wrapped-linker-option${autoware_msgs_NUM_DUMMY_TARGETS}")
    while(TARGET "${interface_target_name}")
      math(EXPR autoware_msgs_NUM_DUMMY_TARGETS "${autoware_msgs_NUM_DUMMY_TARGETS}+1")
      set(interface_target_name "catkin::autoware_msgs::wrapped-linker-option${autoware_msgs_NUM_DUMMY_TARGETS}")
    endwhile()
    add_library("${interface_target_name}" INTERFACE IMPORTED)
    if("${CMAKE_VERSION}" VERSION_LESS "3.13.0")
      set_property(
        TARGET
        "${interface_target_name}"
        APPEND PROPERTY
        INTERFACE_LINK_LIBRARIES "${library}")
    else()
      target_link_options("${interface_target_name}" INTERFACE "${library}")
    endif()
    list(APPEND autoware_msgs_LIBRARIES "${interface_target_name}")
  elseif(TARGET ${library})
    list(APPEND autoware_msgs_LIBRARIES ${library})
  elseif(IS_ABSOLUTE ${library})
    list(APPEND autoware_msgs_LIBRARIES ${library})
  else()
    set(lib_path "")
    set(lib "${library}-NOTFOUND")
    # since the path where the library is found is returned we have to iterate over the paths manually
    foreach(path /home/autoware/work/autoware.ai/install/autoware_msgs/lib;/home/autoware/work/autoware.ai/install/waypoint_maker/lib;/home/autoware/work/autoware.ai/install/warehouse_task_manager/lib;/home/autoware/work/autoware.ai/install/vehicle_status_reporter/lib;/home/autoware/work/autoware.ai/install/vcu_can_client/lib;/home/autoware/work/autoware.ai/install/tip_obstacle/lib;/home/autoware/work/autoware.ai/install/safe_obstacle_later/lib;/home/autoware/work/autoware.ai/install/route_converter/lib;/home/autoware/work/autoware.ai/install/prong_vertical/lib;/home/autoware/work/autoware.ai/install/pallet_planning/lib;/home/autoware/work/autoware.ai/install/mqtt_tovhicle/lib;/home/autoware/work/autoware.ai/install/map_json_loader/lib;/home/autoware/work/autoware.ai/install/lqr_route_process/lib;/home/autoware/work/autoware.ai/install/lqr_control/lib;/home/autoware/work/autoware.ai/install/local_planner/lib;/home/autoware/work/autoware.ai/install/lidar_filtering/lib;/home/autoware/work/autoware.ai/install/global_planner/lib;/home/autoware/work/autoware.ai/install/fork_arm_lift/lib;/home/autoware/work/autoware.ai/install/elevator_safetybox/lib;/home/autoware/work/autoware.ai/install/device_operation_executor/lib;/home/autoware/work/autoware.ai/install/ctrlo_floor/lib;/home/autoware/work/autoware.ai/install/ask_decision/lib;/home/autoware/work/autoware.ai/install/apollo_lqr_control/lib;/home/autoware/work/autoware.ai/install/warehouse_msgs/lib;/home/autoware/work/autoware.ai/install/voice_status/lib;/home/autoware/work/autoware.ai/install/vehicle_websocket/lib;/home/autoware/work/autoware.ai/install/vehicle_tcp/lib;/home/autoware/work/autoware.ai/install/vehicle_safety_monitor/lib;/home/autoware/work/autoware.ai/install/vehicle_odom/lib;/home/autoware/work/autoware.ai/install/vehicle_goal/lib;/home/autoware/work/autoware.ai/install/vehicle_filter/lib;/home/autoware/work/autoware.ai/install/vehicle_description/lib;/home/autoware/work/autoware.ai/install/path_planning/lib;/home/autoware/work/autoware.ai/install/op_local_planner/lib;/home/autoware/work/autoware.ai/install/op_global_planner/lib;/home/autoware/work/autoware.ai/install/lidar_kf_contour_track/lib;/home/autoware/work/autoware.ai/install/lidar_kf_contour_scan/lib;/home/autoware/work/autoware.ai/install/lidar_euclidean_cluster_scan/lib;/home/autoware/work/autoware.ai/install/op_ros_helpers/lib;/home/autoware/work/autoware.ai/install/op_simu/lib;/home/autoware/work/autoware.ai/install/op_planner/lib;/home/autoware/work/autoware.ai/install/astar_planner/lib;/home/autoware/work/autoware.ai/install/op_utility/lib;/home/autoware/work/autoware.ai/install/vector_map_server/lib;/home/autoware/work/autoware.ai/install/map_file/lib;/home/autoware/work/autoware.ai/install/lane_planner/lib;/home/autoware/work/autoware.ai/install/vector_map/lib;/home/autoware/work/autoware.ai/install/vector_map_msgs/lib;/home/autoware/work/autoware.ai/install/vector_app/lib;/home/autoware/work/autoware.ai/install/vanjee_lidar_sdk/lib;/home/autoware/work/autoware.ai/install/twist_gate/lib;/home/autoware/work/autoware.ai/install/twist_filter/lib;/home/autoware/work/autoware.ai/install/test_suite/lib;/home/autoware/work/autoware.ai/install/tablet_socket_msgs/lib;/home/autoware/work/autoware.ai/install/steering_zero_calibration/lib;/home/autoware/work/autoware.ai/install/state_handle/lib;/home/autoware/work/autoware.ai/install/startingup_ros/lib;/home/autoware/work/autoware.ai/install/socketcan_bridge/lib;/home/autoware/work/autoware.ai/install/socketcan_interface/lib;/home/autoware/work/autoware.ai/install/socketcan/lib;/home/autoware/work/autoware.ai/install/signal_control/lib;/home/autoware/work/autoware.ai/install/sensor_connect/lib;/home/autoware/work/autoware.ai/install/sanchi_amov/lib;/home/autoware/work/autoware.ai/install/safety_protection/lib;/home/autoware/work/autoware.ai/install/safe_obstacle/lib;/home/autoware/work/autoware.ai/install/rslidar_sdk/lib;/home/autoware/work/autoware.ai/install/rplidar_ros/lib;/home/autoware/work/autoware.ai/install/pure_pursuit/lib;/home/autoware/work/autoware.ai/install/lidar_ndt_localizer/lib;/home/autoware/work/autoware.ai/install/lidar_localizer/lib;/home/autoware/work/autoware.ai/install/autoware_health_checker/lib;/home/autoware/work/autoware.ai/install/ros_observer/lib;/home/autoware/work/autoware.ai/install/road_network_validator/lib;/home/autoware/work/autoware.ai/install/forklift_loc_bringup/lib;/home/autoware/work/autoware.ai/install/reflector_localization/lib;/home/autoware/work/autoware.ai/install/hdl_reflector_bridge/lib;/home/autoware/work/autoware.ai/install/hdl_localization/lib;/home/autoware/work/autoware.ai/install/reflector_localization_msgs/lib;/home/autoware/work/autoware.ai/install/rcs_interface_msgs/lib;/home/autoware/work/autoware.ai/install/points_downsampler/lib;/home/autoware/work/autoware.ai/install/pointcloud_to_laserscan/lib;/home/autoware/work/autoware.ai/install/pointcloud_filter/lib;/home/autoware/work/autoware.ai/install/pcl_omp_registration/lib;/home/autoware/work/autoware.ai/install/pallet_tcp/lib;/home/autoware/work/autoware.ai/install/pallet_identification/lib;/home/autoware/work/autoware.ai/install/pallet_control_improved/lib;/home/autoware/work/autoware.ai/install/op_trajectory_evaluator_v2/lib;/home/autoware/work/autoware.ai/install/obstacle_detection/lib;/home/autoware/work/autoware.ai/install/ntrip_ros/lib;/home/autoware/work/autoware.ai/install/nmea_navsat_driver/lib;/home/autoware/work/autoware.ai/install/ndt_omp/lib;/home/autoware/work/autoware.ai/install/ndt_cpu_1/lib;/home/autoware/work/autoware.ai/install/ndt_cpu/lib;/home/autoware/work/autoware.ai/install/multi_points/lib;/home/autoware/work/autoware.ai/install/multi_laser/lib;/home/autoware/work/autoware.ai/install/lxpallet_tcp/lib;/home/autoware/work/autoware.ai/install/lslidar_driver/lib;/home/autoware/work/autoware.ai/install/lslidar_msgs/lib;/home/autoware/work/autoware.ai/install/lslidar_c16_decoder/lib;/home/autoware/work/autoware.ai/install/lslidar_c16_driver/lib;/home/autoware/work/autoware.ai/install/lslidar_c16_msgs/lib;/home/autoware/work/autoware.ai/install/log_management/lib;/home/autoware/work/autoware.ai/install/localization_monitor/lib;/home/autoware/work/autoware.ai/install/local_task_bridge/lib;/home/autoware/work/autoware.ai/install/load_keymaps/lib;/home/autoware/work/autoware.ai/install/livox_ros_driver2/lib;/home/autoware/work/autoware.ai/install/lio_sam_6axis/lib;/home/autoware/work/autoware.ai/install/light_control/lib;/home/autoware/work/autoware.ai/install/libwaypoint_follower/lib;/home/autoware/work/autoware.ai/install/lanelet2_extension/lib;/home/autoware/work/autoware.ai/install/imu_serial/lib;/home/autoware/work/autoware.ai/install/horn_control/lib;/home/autoware/work/autoware.ai/install/hdl_global_localization/lib;/home/autoware/work/autoware.ai/install/gps_imu_driver/lib;/home/autoware/work/autoware.ai/install/gps_imu/lib;/home/autoware/work/autoware.ai/install/gpio_shm_driver/lib;/home/autoware/work/autoware.ai/install/gpio_read/lib;/home/autoware/work/autoware.ai/install/gpio_control/lib;/home/autoware/work/autoware.ai/install/gnss_localizer/lib;/home/autoware/work/autoware.ai/install/gnss/lib;/home/autoware/work/autoware.ai/install/fusion_localization/lib;/home/autoware/work/autoware.ai/install/free_lidar/lib;/home/autoware/work/autoware.ai/install/fdilink_ahrs/lib;/home/autoware/work/autoware.ai/install/fast_gicp/lib;/home/autoware/work/autoware.ai/install/ethernet_can_driver/lib;/home/autoware/work/autoware.ai/install/elevator_mqtt/lib;/home/autoware/work/autoware.ai/install/elevator_control/lib;/home/autoware/work/autoware.ai/install/ekf_pkg/lib;/home/autoware/work/autoware.ai/install/ekf_data_interface/lib;/home/autoware/work/autoware.ai/install/dtc_manager/lib;/home/autoware/work/autoware.ai/install/detected_objects_visualizer/lib;/home/autoware/work/autoware.ai/install/curvature_calculator/lib;/home/autoware/work/autoware.ai/install/clamp_control/lib;/home/autoware/work/autoware.ai/install/can_pull/lib;/home/autoware/work/autoware.ai/install/can_connect/lib;/home/autoware/work/autoware.ai/install/can_client/lib;/home/autoware/work/autoware.ai/install/cam_pose_converter/lib;/home/autoware/work/autoware.ai/install/cable_pull_motor_encoder/lib;/home/autoware/work/autoware.ai/install/autoware_system_msgs/lib;/home/autoware/work/autoware.ai/install/autoware_remove_msgs/lib;/home/autoware/work/autoware.ai/install/autoware_connector/lib;/home/autoware/work/autoware.ai/install/amathutils_lib/lib;/home/autoware/work/autoware.ai/install/autoware_msgs/lib;/home/autoware/work/autoware.ai/install/autoware_lanelet2_msgs/lib;/home/autoware/work/autoware.ai/install/autoware_config_msgs/lib;/home/autoware/work/autoware.ai/install/autoware_can_msgs/lib;/home/autoware/work/autoware.ai/install/autoware_build_flags/lib;/opt/ros/melodic/lib)
      find_library(lib ${library}
        PATHS ${path}
        NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH)
      if(lib)
        set(lib_path ${path})
        break()
      endif()
    endforeach()
    if(lib)
      _list_append_unique(autoware_msgs_LIBRARY_DIRS ${lib_path})
      list(APPEND autoware_msgs_LIBRARIES ${lib})
    else()
      # as a fall back for non-catkin libraries try to search globally
      find_library(lib ${library})
      if(NOT lib)
        message(FATAL_ERROR "Project '${PROJECT_NAME}' tried to find library '${library}'.  The library is neither a target nor built/installed properly.  Did you compile project 'autoware_msgs'?  Did you find_package() it before the subdirectory containing its code is included?")
      endif()
      list(APPEND autoware_msgs_LIBRARIES ${lib})
    endif()
  endif()
endforeach()

set(autoware_msgs_EXPORTED_TARGETS "autoware_msgs_generate_messages_cpp;autoware_msgs_generate_messages_eus;autoware_msgs_generate_messages_lisp;autoware_msgs_generate_messages_nodejs;autoware_msgs_generate_messages_py")
# create dummy targets for exported code generation targets to make life of users easier
foreach(t ${autoware_msgs_EXPORTED_TARGETS})
  if(NOT TARGET ${t})
    add_custom_target(${t})
  endif()
endforeach()

set(depends "geometry_msgs;jsk_recognition_msgs;message_runtime;sensor_msgs;std_msgs")
foreach(depend ${depends})
  string(REPLACE " " ";" depend_list ${depend})
  # the package name of the dependency must be kept in a unique variable so that it is not overwritten in recursive calls
  list(GET depend_list 0 autoware_msgs_dep)
  list(LENGTH depend_list count)
  if(${count} EQUAL 1)
    # simple dependencies must only be find_package()-ed once
    if(NOT ${autoware_msgs_dep}_FOUND)
      find_package(${autoware_msgs_dep} REQUIRED NO_MODULE)
    endif()
  else()
    # dependencies with components must be find_package()-ed again
    list(REMOVE_AT depend_list 0)
    find_package(${autoware_msgs_dep} REQUIRED NO_MODULE ${depend_list})
  endif()
  _list_append_unique(autoware_msgs_INCLUDE_DIRS ${${autoware_msgs_dep}_INCLUDE_DIRS})

  # merge build configuration keywords with library names to correctly deduplicate
  _pack_libraries_with_build_configuration(autoware_msgs_LIBRARIES ${autoware_msgs_LIBRARIES})
  _pack_libraries_with_build_configuration(_libraries ${${autoware_msgs_dep}_LIBRARIES})
  _list_append_deduplicate(autoware_msgs_LIBRARIES ${_libraries})
  # undo build configuration keyword merging after deduplication
  _unpack_libraries_with_build_configuration(autoware_msgs_LIBRARIES ${autoware_msgs_LIBRARIES})

  _list_append_unique(autoware_msgs_LIBRARY_DIRS ${${autoware_msgs_dep}_LIBRARY_DIRS})
  list(APPEND autoware_msgs_EXPORTED_TARGETS ${${autoware_msgs_dep}_EXPORTED_TARGETS})
endforeach()

set(pkg_cfg_extras "autoware_msgs-msg-extras.cmake")
foreach(extra ${pkg_cfg_extras})
  if(NOT IS_ABSOLUTE ${extra})
    set(extra ${autoware_msgs_DIR}/${extra})
  endif()
  include(${extra})
endforeach()

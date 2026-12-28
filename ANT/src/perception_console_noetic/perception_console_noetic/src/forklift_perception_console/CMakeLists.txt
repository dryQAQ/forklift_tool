cmake_minimum_required(VERSION 3.5)
project(forklift_perception_console)

set(CMAKE_CXX_STANDARD 14)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(catkin REQUIRED COMPONENTS
  autoware_msgs
  forklift_3d_protection
  forklift_perception_business
  nav_msgs
  op_trajectory_evaluator_v2
  pcl_conversions
  roscpp
  roslib
  rviz
  sensor_msgs
  std_msgs
  tf
  visualization_msgs
)
find_package(Qt5 REQUIRED COMPONENTS Widgets)
find_package(PCL 1.8 REQUIRED COMPONENTS common filters)
find_package(yaml-cpp REQUIRED)

catkin_package(
  CATKIN_DEPENDS autoware_msgs forklift_3d_protection forklift_perception_business nav_msgs op_trajectory_evaluator_v2 pcl_conversions roscpp roslib rviz sensor_msgs std_msgs tf visualization_msgs
  DEPENDS PCL
)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

include_directories(include ${catkin_INCLUDE_DIRS} ${PCL_INCLUDE_DIRS})
add_definitions(${PCL_DEFINITIONS})

set(CONSOLE_SOURCES
  src/main_window.cpp
  src/rviz_view_panel.cpp
  src/profile_model.cpp
  src/vehicle_model.cpp
  src/snapshot_conversion.cpp
  src/ros_topic_adapter.cpp
  src/local_suite_store.cpp
  include/forklift_perception_console/main_window.h
  include/forklift_perception_console/admin_access.h
  include/forklift_perception_console/calibration_intrusion.h
  include/forklift_perception_console/display_pointcloud.h
  include/forklift_perception_console/intrusion_pointcloud.h
  include/forklift_perception_console/point_cloud_topics.h
  include/forklift_perception_console/responsive_layout.h
  include/forklift_perception_console/route_attribute_display.h
  include/forklift_perception_console/route_path_utils.h
  include/forklift_perception_console/rviz_view_panel.h
  include/forklift_perception_console/vehicle_model.h
  include/forklift_perception_console/ros_topic_adapter.h
  include/forklift_perception_console/local_suite_store.h
)
add_executable(forklift_perception_console_node src/main.cpp ${CONSOLE_SOURCES})
add_dependencies(forklift_perception_console_node
  ${catkin_EXPORTED_TARGETS}
  ${forklift_3d_protection_EXPORTED_TARGETS}
  ${forklift_perception_business_EXPORTED_TARGETS}
  ${op_trajectory_evaluator_v2_EXPORTED_TARGETS}
)

target_link_libraries(forklift_perception_console_node
  Qt5::Widgets
  ${catkin_LIBRARIES}
  ${PCL_LIBRARIES}
  yaml-cpp
)

if(CATKIN_ENABLE_TESTING)
  catkin_add_nosetests(test/test_prepare_robot_description.py)
  catkin_add_gtest(test_calibration_intrusion
    test/test_calibration_intrusion.cpp
    src/vehicle_model.cpp
  )
  if(TARGET test_calibration_intrusion)
    add_dependencies(test_calibration_intrusion ${catkin_EXPORTED_TARGETS})
    target_link_libraries(test_calibration_intrusion
      Qt5::Widgets ${catkin_LIBRARIES} ${PCL_LIBRARIES} yaml-cpp
    )
  endif()
  catkin_add_gtest(test_display_sampling
    test/test_display_sampling.cpp
    src/vehicle_model.cpp
  )
  if(TARGET test_display_sampling)
    add_dependencies(test_display_sampling ${catkin_EXPORTED_TARGETS})
    target_link_libraries(test_display_sampling
      Qt5::Widgets ${catkin_LIBRARIES} ${PCL_LIBRARIES} yaml-cpp
    )
  endif()
  catkin_add_gtest(test_task_edit_policy test/test_task_edit_policy.cpp)
  if(TARGET test_task_edit_policy)
    target_link_libraries(test_task_edit_policy Qt5::Widgets)
  endif()

  catkin_add_gtest(test_task_transport
    test/test_task_transport.cpp
    src/ros_topic_adapter.cpp
    include/forklift_perception_console/ros_topic_adapter.h
  )
  if(TARGET test_task_transport)
    add_dependencies(test_task_transport ${catkin_EXPORTED_TARGETS})
    target_link_libraries(test_task_transport Qt5::Widgets ${catkin_LIBRARIES})
  endif()

  catkin_add_gtest(test_main_window_modes
    test/test_main_window_modes.cpp
    ${CONSOLE_SOURCES}
  )
  if(TARGET test_main_window_modes)
    add_dependencies(test_main_window_modes ${catkin_EXPORTED_TARGETS})
    target_link_libraries(test_main_window_modes
      Qt5::Widgets ${catkin_LIBRARIES} ${PCL_LIBRARIES} yaml-cpp
    )
  endif()

  catkin_add_gtest(test_reference_resolver
    test/test_reference_resolver.cpp
    src/snapshot_conversion.cpp
    src/profile_model.cpp
    src/vehicle_model.cpp
  )
  if(TARGET test_reference_resolver)
    add_dependencies(test_reference_resolver
      ${catkin_EXPORTED_TARGETS}
      ${forklift_perception_business_EXPORTED_TARGETS}
    )
    target_link_libraries(test_reference_resolver
      Qt5::Widgets
      ${catkin_LIBRARIES}
      yaml-cpp
    )
  endif()

  catkin_add_gtest(test_local_suite_store
    test/test_local_suite_store.cpp
    src/local_suite_store.cpp
    src/snapshot_conversion.cpp
    src/profile_model.cpp
    src/vehicle_model.cpp
  )
  if(TARGET test_local_suite_store)
    add_dependencies(test_local_suite_store
      ${catkin_EXPORTED_TARGETS}
      ${forklift_perception_business_EXPORTED_TARGETS}
    )
    target_link_libraries(test_local_suite_store
      Qt5::Widgets
      ${catkin_LIBRARIES}
      yaml-cpp
    )
  endif()

  catkin_add_gtest(test_snapshot_conversion
    test/test_snapshot_conversion.cpp
    src/snapshot_conversion.cpp
    src/profile_model.cpp
    src/vehicle_model.cpp
  )
  if(TARGET test_snapshot_conversion)
    add_dependencies(test_snapshot_conversion
      ${catkin_EXPORTED_TARGETS}
      ${forklift_perception_business_EXPORTED_TARGETS}
    )
    target_link_libraries(test_snapshot_conversion
      Qt5::Widgets
      ${catkin_LIBRARIES}
      ${PCL_LIBRARIES}
      yaml-cpp
    )
  endif()

  catkin_add_gtest(test_admin_access
    test/test_admin_access.cpp
  )
  if(TARGET test_admin_access)
    target_link_libraries(test_admin_access Qt5::Widgets)
  endif()
endif()

if(CATKIN_ENABLE_TESTING)
  catkin_add_gtest(test_responsive_layout
    test/test_responsive_layout.cpp
  )
endif()

install(TARGETS forklift_perception_console_node
  RUNTIME DESTINATION ${CATKIN_PACKAGE_BIN_DESTINATION}
)
install(DIRECTORY launch
  DESTINATION ${CATKIN_PACKAGE_SHARE_DESTINATION}
)
install(DIRECTORY vehicle_param
  DESTINATION ${CATKIN_PACKAGE_SHARE_DESTINATION}
)
install(DIRECTORY config/perception
  DESTINATION ${CATKIN_PACKAGE_SHARE_DESTINATION}/config
)
install(FILES scripts/prepare_robot_description.py
  DESTINATION ${CATKIN_PACKAGE_SHARE_DESTINATION}/scripts
)
install(FILES VERSION DESTINATION ${CATKIN_PACKAGE_SHARE_DESTINATION})

if(CATKIN_ENABLE_TESTING)
  catkin_add_gtest(test_console_status test/test_console_status.cpp)
  if(TARGET test_console_status)
    add_dependencies(test_console_status ${catkin_EXPORTED_TARGETS})
    target_link_libraries(test_console_status Qt5::Widgets ${catkin_LIBRARIES})
  endif()
endif()

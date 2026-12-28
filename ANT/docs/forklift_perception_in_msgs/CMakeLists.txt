cmake_minimum_required(VERSION 3.0.2)
project(forklift_perception_in_msgs)

find_package(catkin REQUIRED COMPONENTS
  message_generation
  std_msgs
  visualization_msgs
)

add_message_files(FILES
  ConfigIdentity.msg
  SensorConfig.msg
  RainFilterConfig.msg
  SnowFilterConfig.msg
  WeatherPipelineConfig.msg
  MultilineSensorConfig.msg
  MultilineConfig.msg
  SingleLineConfig.msg
  SafetyBox.msg
  SensorBinding.msg
  RegionGroupConfig.msg
  DirectionConfig.msg
  Body3DConfig.msg
  ForkliftPerceptionFilterConfigSnapshot.msg
  Forklift3DProtectionConfigSnapshot.msg
  RouteZoneConfig.msg
  ForkliftTrajectoryEvaluatorConfigSnapshot.msg
  RouteAttributeStatus.msg
  FilterReadiness.msg
  PerceptionSuiteMetadata.msg
  OperatingConditionStatus.msg
  SafetyStatus.msg
  SensorFeedback.msg
  RegionFeedback.msg
  SafetyFeedback.msg
  TrajectoryAvoidanceStatus.msg
  IntrusionPoint.msg
  IntrusionPoints.msg
  StopEvidence.msg
)

generate_messages(DEPENDENCIES
  std_msgs
  visualization_msgs
)

catkin_package(INCLUDE_DIRS include CATKIN_DEPENDS
  message_runtime
  std_msgs
  visualization_msgs
)
install(DIRECTORY include/${PROJECT_NAME}/ DESTINATION ${CATKIN_PACKAGE_INCLUDE_DESTINATION})

cmake_minimum_required(VERSION 3.0.2)
project(warehouse_msgs)

find_package(catkin REQUIRED COMPONENTS
  std_msgs
  geometry_msgs
  visualization_msgs
  message_generation
)

add_message_files(
  DIRECTORY msg/map
  FILES
  MapInfo.msg
  Maps.msg
  MapNode.msg
  MapEdge.msg
  MapZone.msg
  ZoneMember.msg
  MapBinding.msg
  Perception.msg
  Avoidance.msg
)

add_message_files(
  DIRECTORY msg/task
  FILES
  Order.msg
  OrderAction.msg
  OrderActionArray.msg
  OrderResponse.msg
  OrderState.msg
  OrderActionRequest.msg
  OrderAskRequest.msg
  OrderChargeConfig.msg
  OrderGoal.msg
  ZoneOrder.msg
  ZoneOrderGoal.msg
  ZoneRecognitionResult.msg
)

add_message_files(
  DIRECTORY msg/route
  FILES
  NavigationRoute.msg
)

add_message_files(
  DIRECTORY msg/vehicle
  FILES
  VehicleModel.msg
)

add_message_files(
  DIRECTORY msg/device
  FILES
  DeviceOperation.msg
  DeviceOperationFeedback.msg
  DeviceOperationCancel.msg
  DeviceOperationStage.msg
  DeviceOperationBatch.msg
  DeviceOperationBatchFeedback.msg
  ForkArmCommand.msg
  ForkArmHeightCommand.msg
  ForkArmStatus.msg
)

add_message_files(
  DIRECTORY msg/control
  FILES
  ControlFeedback.msg
  ControlPathPoint.msg
  ControlRequest.msg
  ElevatorEntryControl.msg
  ElevatorEntryStatus.msg
  KeyboardControl.msg
  LqrExecutionStatus.msg
  StopControl.msg
)

add_message_files(
  DIRECTORY msg/perception
  FILES
  PerceptionReport.msg
  Vehicle3DPerception.msg
  RoutePerception.msg
  IntrusionPoint.msg
  IntrusionPoints.msg
  StopEvidence.msg
  Detection.msg
  RegionDetection.msg
  ZonesDetection.msg
)

generate_messages(
  DEPENDENCIES
  std_msgs
  geometry_msgs
  visualization_msgs
)

catkin_package(
  CATKIN_DEPENDS std_msgs geometry_msgs visualization_msgs message_runtime
)

# rosmsg searches msg/ directly; keep root aliases in the install space too.
file(GLOB ROOT_MESSAGE_ALIASES "${CMAKE_CURRENT_SOURCE_DIR}/msg/*.msg")
install(FILES ${ROOT_MESSAGE_ALIASES}
  DESTINATION ${CATKIN_PACKAGE_SHARE_DESTINATION}/msg
)

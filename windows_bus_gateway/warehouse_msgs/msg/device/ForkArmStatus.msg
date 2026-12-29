# 叉臂升降状态和高度诊断
# 目标/当前/库位高度单位均为 mm

std_msgs/Header header

# 当前控制器计算出的目标叉臂高度
float32 target_height_mm
# /vehicle/complete_status.Vehicle.fork_height 反馈的当前叉臂高度
float32 current_height_mm
# 目标高度 - 当前高度
float32 height_error_mm
# 当前库位对应的叉臂高度
float32 storage_height_mm
# 当前高度是否在允许误差范围内
bool target_reached
# /vehicle/complete_status.Vehicle.vehicle_state
int8 vehicle_state

# 当前叉臂控制/运动状态（控制器输出意图，不代表硬件限位信号）
uint8 LOWER=0
uint8 RAISE=1
uint8 HOLD=2
uint8 UNKNOWN=3
uint8 motion_state

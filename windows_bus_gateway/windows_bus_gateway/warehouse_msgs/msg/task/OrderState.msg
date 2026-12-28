# 任务状态反馈
# 对齐 MQTT state 上报语义，兼容保留节点级进度字段
Header header

# 订单ID
string order_id
# 订单状态
string order_state
# 订单类型
string order_type
# 车辆ID
string vehicle_id
# 行驶速度 前正后负
float64 speed
# 行驶角度 左负右正
float64 angle
# 当前位置
geometry_msgs/Pose pose
# 当前楼层
int32 floor
#里程计
int32 odom
# 当前节点下标（兼容旧逻辑）
int32 current_node_index
# 车辆状态
int32 vehicle_state
# 总节点数（兼容旧逻辑）
int32 total_node_count
# 当前节点ID（兼容旧逻辑）
string current_node_id
# 当前动作ID
string current_action_id
# 当前动作类型
string current_action_type
# 当前动作状态：WAITING/RUNNING/FINISHED/FAILED
string current_action_status
# 动作结果描述或补充说明
string message
# 控制模式：MANUAL/AUTO
string control_mode
# 错误级别：FATAL/CRITICAL/WARNING/INFO，可为空
string error_level
# 错误描述，可为空
string error_description
# 报警码 
string error_dtc
# 电量百分比（0-100）
float64 battery_charge_level
# 是否充电中
string battery_charged
# 电压（V）
float64 battery_voltage
# 电流
float64 battery_electric
# 状态上报时间戳（毫秒）
int64 timestamp_ms

# 电池扩展状态
float64 battery_temperature       # 当前电池温度，单位 °C；无数据时由上游约定为无效值
bool battery_charge_completed     # 是否已充满
bool battery_charge_completed_valid # battery_charge_completed 是否有效
int32 battery_cycle_count         # 累计充放电循环次数；无数据为 -1
int32 battery_health_percentage   # 电池健康度 0-100%；无数据为 -1

# 安全状态
bool safety_state_available       # 是否提供安全状态
bool safety_emergency_stop        # 任一路急停是否触发
# 以下数组按相同下标描述同一个安全触发项
string[] safety_triggered_devices
string[] safety_triggered_levels
string[] safety_triggered_raw_levels
string[] safety_triggered_since

# 错误扩展
# 以下数组按相同下标描述同一个错误
string[] error_codes
string[] error_hints_json          # 每项为 JSON 字符串数组
string[] error_timestamps

# 当前动作完成度；无数据为 -1
int32 current_action_progress

# 定位质量；无数据时 confidence 为 -1
float64 localization_confidence
string localization_status

#载货状态
bool load_present
float64 load_weight
float64 fork_height

#触边状态
bool is_collision

#避障安全类型
int32 obst_safety_type

#到点距离
float64 distance_to_target

# 运行统计
float64 total_distance             # 累计总里程，单位 m
float64 operating_hours            # 累计通电时长，单位 h

# 当前处于按下状态的按键编码；无按键时为空数组
# 例如：RESET_BUTTON、SHUTDOWN_BUTTON、HORN_BUTTON
string[] pressed_buttons

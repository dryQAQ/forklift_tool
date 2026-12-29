# 单个设备操作请求
Header header

# 批量内操作唯一标识，用于反馈关联和日志追踪
string operation_id
# 一次完整设备业务过程的会话标识，例如一次乘梯过程
string session_id
# 设备配置中的唯一 ID
string device_id
# 设备类型，直接对应地图/配置中的字符串，例如 door、elevator、lift
string device_type
# 业务动作，取值见下方 action 常量
string action

# 动作完成的等待方式：不等待、定时等待或等待设备反馈
string wait_mode
# wait_mode=TIMER 时使用，单位秒
float32 wait_sec
# wait_mode=FEEDBACK 时使用，单位秒
float32 timeout_sec
# 动作全部完成后是否持续保持最终业务目标；新动作到达时停止保持
string maintain_mode
# 持续保持目标的检查/重发周期，单位秒
float32 maintain_period_sec

# 车辆发起电梯操作时所在楼层，以及车辆要到达的目标楼层；其他设备填 -1
int32 source_floor
int32 target_floor
# 电梯动作使用的门模式；front=前门，rear=后门，both=双开；其他设备填空
string door_mode
# 以下节点字段仅用于业务关联和日志，执行包不据此解析路线
string point_id
string from_node_id
string to_node_id
# 请求来源或触发原因，便于日志追踪
string reason

# action
string OPEN=OPEN
string CLOSE=CLOSE
string CALL=CALL
string TRANSFER=TRANSFER
string RELEASE=RELEASE
string RESET=RESET

# door_mode（仅 device_type=elevator 使用）
string FRONT=front
string REAR=rear
string BOTH=both

# wait_mode
string NONE=NONE
string TIMER=TIMER
string FEEDBACK=FEEDBACK

# maintain_mode
string MAINTAIN_ONCE=MAINTAIN_ONCE
string MAINTAIN_CONTINUOUS=MAINTAIN_CONTINUOUS

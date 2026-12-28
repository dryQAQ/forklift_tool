# RCS 下发的车辆充电配置
Header header

# 车辆编号
string vin_code
# 配置标识
string config_id
# 配置版本号，用于 MQTT connectionState 回传
string config_version
# 配置校验和
string checksum

# 充电目标电量（百分比）
float64 target_battery
# 到达充电点后等待上电的超时时间（秒）
float64 charge_start_timeout_seconds
# 单次最少充电电量（百分比）；当前仅透传，不参与停止条件
float64 extra_charge_battery
# RCS 2.1.0 是否提供 extra_charge_battery
bool has_extra_charge_battery

# RCS 天气状态：rain/snow 为 true 时加入对应名称；未启用时为空数组
string[] weather

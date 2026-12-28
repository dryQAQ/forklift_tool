# 3D 车辆感知结果。

# action: 0=正常，1=急停，2=减速
uint8 ACTION_CLEAR=0
uint8 ACTION_EMERGENCY_STOP=1
uint8 ACTION_DECELERATE=2

uint8 action

# 全局减速目标速度，单位 km/h；方向速度无效时使用。
float64 slow_speed_kmh

# 各方向是否触发感知，可同时为 true。
bool front_triggered
bool rear_triggered
bool left_triggered
bool right_triggered

# 各方向触发时对应的减速目标速度，单位 km/h；对应方向未触发时无效。
float64 front_slow_speed
float64 rear_slow_speed
float64 left_slow_speed
float64 right_slow_speed

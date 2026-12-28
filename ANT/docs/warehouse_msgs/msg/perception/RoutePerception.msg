# 路线感知结果。

# action: 0=正常，1=急停，2=减速
uint8 ACTION_CLEAR=0
uint8 ACTION_EMERGENCY_STOP=1
uint8 ACTION_DECELERATE=2

uint8 action

# 障碍物距离，单位 m；无有效距离时 obstacle_distance_valid 为 false。
bool obstacle_distance_valid
float64 obstacle_distance_m

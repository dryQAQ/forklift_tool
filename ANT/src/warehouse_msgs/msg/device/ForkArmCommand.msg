# 叉臂升降控制指令
# 发送方向：fork_arm_lift -> VCU

# command
uint8 LOWER=0
uint8 RAISE=1
uint8 HOLD=2

# 当前阀门控制状态
uint8 command
# 泵速百分比，合法范围为 0~100
uint8 pump_speed_percent

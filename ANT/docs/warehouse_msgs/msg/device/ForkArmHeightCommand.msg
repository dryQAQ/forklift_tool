# 叉臂独立高度控制命令
# 需要持续发送，超时后自动恢复原业务控制

# 取消模式：立即恢复原业务控制，忽略 height_mm
uint8 CANCEL=0
# 绝对高度模式：height_mm 为目标高度
uint8 ABSOLUTE=1
# 叠加模式：height_mm 叠加到原业务目标，正数上升，负数下降
uint8 RELATIVE=2

# 控制模式
uint8 mode
# 高度或高度偏移，单位 mm
float32 height_mm

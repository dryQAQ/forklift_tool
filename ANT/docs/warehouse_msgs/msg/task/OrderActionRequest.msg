# 即时动作通知: instantActions
# RCS→规划: 急停/暂停/恢复等即时动作通知

Header header

string request_id      # 原始请求的requestId
string order_id
string order_type
string vehicle_id      # 车辆id
string action_type     # 即时动作类型: PAUSE/RESUME/CANCEL/EMERGENCY_STOP/REROUTE/SPEED_LIMIT
string trigger_source  # 触发来源
int64 trigger_time     # 触发时间戳(毫秒)

# actionParameters参数（Object格式）
string reason          # 动作原因/备注
# Ask查询接口: askQuery
# RCS→规划: 安全步骤确认查询

Header header
string request_id         # 原始请求的requestId
string vehicle_id         # 车辆id
string order_id           # 订单ID
string order_type           # 订单ID
string node_id            # 当前节点ID
string action_id          # 当前动作ID
string action_type        # 动作类型（固定为ASK）
string query_type         # 查询类型: PATH_CONTINUE/...
int64 query_time          # 查询时间戳(毫秒)

# currentPosition当前位置
geometry_msgs/Pose pose   # 位置(x,y,z)和朝向(四元数)
string map_id             # 地图ID
int32 floor               # 楼层
# 库区订单规划结果
Header header

# 对应 ZoneOrderGoal 的请求标识
# 请求ID
string request_id
# 订单ID
string order_id
# 订单类型
string order_type
# 识别类型: PICKUP / DELIVERY
string recognition_type
string vehicle_id
string map_id
# 更新类型
string update_type

# 规划状态；失败时 order、zone 和 zone_nodes 使用默认空值

# 规划生成的完整订单，包含具体路径节点、边和任务动作
warehouse_msgs/Order order

# 目标库区，members.nodes 保留库区内的全部节点 ID
warehouse_msgs/MapZone zone

# 目标库区成员节点的完整地图信息，通过 node_id 与 zone.members.nodes 关联
# pose 中包含节点的位置和朝向
warehouse_msgs/MapNode[] zone_nodes

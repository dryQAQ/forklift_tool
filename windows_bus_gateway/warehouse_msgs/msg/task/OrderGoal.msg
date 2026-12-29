# 下发任务
Header header
# 请求ID
string request_id
# 订单ID
string order_id
# 订单类型: PICKUP(取货), DELIVERY(放货), PICK_DELIVER(取放货), CHARGE(充电), DESIGNATED(指定点), STANDBY(待命点)
string order_type
# 车辆ID
string vehicle_id
# 车辆ID
string map_id
# 目标点列表
warehouse_msgs/MapNode[] nodes



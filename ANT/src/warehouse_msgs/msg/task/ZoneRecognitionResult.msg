# 车辆库区识别反馈
Header header

# 对应原始 ZoneOrderGoal 的请求和订单标识
string request_id
string order_id
string vehicle_id
string map_id

# 当前识别业务和位置
# operation_type: PICKUP / DELIVERY
string operation_type
string zone_name
string recognition_node_id

# 整个库区扫描结果: SCAN_COMPLETE / FAILED
string result

# 该库区全部库位的逐点识别结果
# 以下三个数组长度必须一致，下标 i 共同描述同一个库位
warehouse_msgs/MapNode[] slot_nodes
bool[] occupied_states

# 单点状态: 
#OCCUPIED：识别成功，库位有货
#EMPTY：识别成功，库位为空
#UNKNOWN：未能确定是否有货
#FAILED：该库位识别失败
# occupied_states[i] 仅在 OCCUPIED / EMPTY 时有效
string[] slot_results

# 失败原因或补充说明
string message

# 批量设备操作请求：operations 按数组顺序严格串行执行
Header header

# 批量请求唯一标识；重复 batch_id 应按幂等请求处理
string batch_id
# 批量内所有子操作应使用相同的 session_id
string session_id
# 触发本批动作的地图对接点，仅用于业务关联和日志
string point_id
# 按数组顺序执行的设备动作；不同设备也不并行
warehouse_msgs/DeviceOperation[] operations

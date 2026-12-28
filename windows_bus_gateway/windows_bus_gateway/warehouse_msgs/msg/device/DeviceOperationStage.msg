# 兼容保留：新的 device_operation_executor 不再使用 stage。
# 新协议使用 DeviceOperationBatch.operations[] 严格按数组顺序执行。
string stage_id
warehouse_msgs/DeviceOperation[] operations

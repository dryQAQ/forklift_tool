# 批量设备操作的汇总反馈
Header header

# 与 DeviceOperationBatch 对应的关联字段
string batch_id
string session_id
string point_id

# 批量整体状态，取值见下方 status 常量
string status
# 当前执行的 operation 下标，从 0 开始；完成时等于 total_operations
uint32 current_operation
# 批量中的 operation 总数
uint32 total_operations
# 批量包含的全部子操作 ID
string[] operation_ids
# 每个子操作的状态，与 operation_ids 按下标对应
string[] operation_statuses
# 每个子操作的设备 ID，与 operation_ids 按下标对应
string[] device_ids
# 每个子操作的设备类型，与 operation_ids 按下标对应
string[] device_types
# 每个子操作的设备事实状态，与 operation_ids 按下标对应
string[] device_states
# 每个子操作的结果说明，与 operation_ids 按下标对应
string[] operation_reasons
# 当前状态或终止原因
string reason

# status
string ACCEPTED=ACCEPTED
string RUNNING=RUNNING
string SUCCEEDED=SUCCEEDED
string FAILED=FAILED
string CANCELLED=CANCELLED
string REJECTED=REJECTED

# device_state
string UNKNOWN=UNKNOWN
string IDLE=IDLE
string CALLING=CALLING
string ARRIVED=ARRIVED
string OPENING=OPENING
string OPEN=OPEN
string CLOSING=CLOSING
string CLOSED=CLOSED
string MOVING=MOVING
string READY_TO_ENTER=READY_TO_ENTER
string READY_TO_EXIT=READY_TO_EXIT
string FAULT=FAULT

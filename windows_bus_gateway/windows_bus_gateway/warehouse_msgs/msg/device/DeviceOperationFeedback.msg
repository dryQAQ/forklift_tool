# 兼容保留：新的 device_operation_executor 只发布批量反馈。
Header header

string operation_id
string session_id
string device_id
string device_type

string status
string device_state
int32 current_floor
int32 target_floor
string reason_code
string reason

string ACCEPTED=ACCEPTED
string RUNNING=RUNNING
string SUCCEEDED=SUCCEEDED
string FAILED=FAILED
string BLOCKED=BLOCKED
string CANCELLED=CANCELLED
string REJECTED=REJECTED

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

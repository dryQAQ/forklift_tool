Header header

uint8 IDLE=0
uint8 PAUSE_PENDING=1
uint8 PAUSED=2
uint8 RESUME_PENDING=3
uint8 FAILED=4

uint8 state
uint64 command_id
string order_id
string call_point_id
string active_point_id
string reason

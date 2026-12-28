Header header

uint8 IDLE=0
uint8 TRACK=1
uint8 ALIGN_YAW=2
uint8 WAIT_STOP_CONFIRM=3
uint8 WAIT_LOCAL_ACTION=4
uint8 WAIT_DEVICE_DISPATCH=5
uint8 ELEVATOR_CONTROL=6
uint8 DOOR_CONTROL=7
uint8 DEVICE_CONTROL=8
uint8 DEVICE_CANCELLING=9
uint8 DEVICE_RETRY=10
uint8 TRANSFER_HANDOFF=11
uint8 MANUAL_PAUSE=12
uint8 RECOVERY_INVALID=13
uint8 COMPLETED=14
uint8 DEVICE_FAILED=15

uint64 status_sequence
uint8 phase
uint8 control_mode
int8 direction
uint64 path_generation

string order_id
string active_point_id
string active_segment_start_id
string active_segment_end_id

string action_type
string action_status
string reason

string batch_id
string session_id
uint32 operation_index
string operation_id
string device_id
string device_type
string device_action
string device_state
int32 source_floor
int32 target_floor

bool waiting
float64 wait_elapsed_sec
float64 wait_limit_sec
float64 wait_remaining_sec
bool wait_deadline_known

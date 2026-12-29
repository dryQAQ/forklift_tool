std_msgs/Header header

uint8 STATE_IDLE=0
uint8 STATE_TRACKING=1
uint8 STATE_HOLDING=2
uint8 STATE_ALIGNING=3
uint8 STATE_WAIT_INPUT=4
uint8 STATE_DEGRADED=5

uint8 SOLVER_NOT_RUN=0
uint8 SOLVER_CONVERGED=1
uint8 SOLVER_MAX_ITERATIONS=2
uint8 SOLVER_NO_DESCENT=3
uint8 SOLVER_NUMERICAL_FAILURE=4
uint8 SOLVER_TIME_BUDGET_EXCEEDED=5

uint8 COMMAND_CURRENT_SOLUTION=0
uint8 COMMAND_HISTORY_FALLBACK=1
uint8 COMMAND_EXPLICIT_HOLD=2
uint8 COMMAND_CONTROLLER_TRANSITION=3
uint8 COMMAND_WAIT_INPUT=4
uint8 COMMAND_PATH_EXHAUSTED=5

uint8 WAIT_NONE=0
uint8 WAIT_CAN=1
uint8 WAIT_POSE=2
uint8 WAIT_FIRST_REQUEST_OR_PATH=3
uint8 WAIT_CONTROLLER_INITIAL_SOLUTION=4

uint64 path_generation
uint64 feedback_sequence
uint8 state
uint8 solver_status
bool stopped
bool realtime_input_ready
bool command_active
bool projection_valid
bool longitudinal_reached
bool target_reached
bool alignment_reached
uint8 command_source
uint8 wait_reason
float64 path_progress_m
float64 signed_remaining_distance_m
float64 lateral_error_m
float64 heading_error_rad
float64 actual_speed_kmh
float64 command_speed_kmh
float64 command_steering_rad
uint32 solver_iterations
float64 solver_cost
float64 solve_time_ms
bool lookahead_valid
geometry_msgs/Pose lookahead_pose
int32 lookahead_route_index
string reason

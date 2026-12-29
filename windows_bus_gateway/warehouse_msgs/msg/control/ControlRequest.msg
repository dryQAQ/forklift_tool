std_msgs/Header header

uint8 MODE_TRACK=0
uint8 MODE_HOLD=1
uint8 MODE_ALIGN_YAW=2

int8 DIRECTION_FORWARD=1
int8 DIRECTION_REVERSE=-1

uint8 TURN_AUTO=0
uint8 TURN_LEFT=1
uint8 TURN_RIGHT=2

uint64 path_generation
uint8 mode
int8 direction
warehouse_msgs/ControlPathPoint[] points
geometry_msgs/Pose goal_pose
float64 target_yaw_rad
uint8 turn_policy
float64 external_speed_limit_kmh
float64 align_speed_kmh

std_msgs/Header header
string instance_id
uint64 cycle_seq
forklift_perception_business/ConfigIdentity config
string level
string health
string requested_action
bool config_consistent
bool obstacle_found
# Remaining along-route distance to STOP front boundary; 0 inside STOP, 999 when no obstacle.
# 到急停区前边界的剩余沿路距离；故障时为0，须结合health和obstacle_found判断。
float32 closest_object_distance_m
string[] fault_codes
string fault_text

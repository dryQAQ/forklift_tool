std_msgs/Header header
string instance_id
uint64 cycle_seq
forklift_perception_business/ConfigIdentity config
string level
string health
string requested_action
bool config_consistent
string[] fault_codes
string fault_text
string[] failed_sensor_topics
# km/h: -1 no advice, 0 stop; follows held state. / -1无建议，0停车，跟随保持状态。
float64 recommended_speed_kmh

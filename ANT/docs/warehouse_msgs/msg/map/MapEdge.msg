# 地图边
int32      edge_id
string     from_node_id
string     to_node_id
string     name
string[]   type
float64    max_speed
string     direction
bool       rotation_allowed
float64    max_load
float64    max_acceleration
float64    max_deceleration

warehouse_msgs/Avoidance avoidance

float64    curve_sample_distance
geometry_msgs/Point[] curve_points
warehouse_msgs/Perception perception
string[]   allowed_vehicles

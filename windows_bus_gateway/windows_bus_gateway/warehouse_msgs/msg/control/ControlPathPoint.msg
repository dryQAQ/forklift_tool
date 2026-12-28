geometry_msgs/Pose pose
float64 speed_limit_kmh
uint8 CONTROL_REFERENCE_BASE_LINK=0
uint8 CONTROL_REFERENCE_OFFSET_FRONT_AXLE=1
uint8 control_reference_mode
# Diagnostic route identity only. Consumers must not use this field for
# control decisions; an empty value denotes a synthetic point.
string node_id
# Original NavigationRoute.nodes index for route diagnostics and compatibility
# publications. A negative value denotes an unmapped synthetic point.
int32 source_route_index

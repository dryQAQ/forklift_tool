std_msgs/Header header                         # 消息头，坐标系为base_link

string vehicle_id                             # 车辆ID
string model_name                             # 车型名称
string model_version                          # 模型版本

float64 length                                # 车体总长，单位：m
float64 width                                 # 车体总宽，单位：m
float64 height                                # 车体总高，单位：m
float64 wheelbase                             # 轴距，单位：m
float64 track_width                           # 轮距，单位：m
float64 front_overhang                        # 前悬长度，单位：m
float64 rear_overhang                         # 后悬长度，单位：m
float64 ground_clearance                      # 最小离地间隙，单位：m

float64 fork_length                           # 叉臂长度，单位：m
float64 fork_width                            # 单根叉臂宽度，单位：m
float64 fork_spacing                          # 两根叉臂中心距，单位：m
float64 fork_thickness                        # 叉臂厚度，单位：m
float64 fork_min_height                       # 叉臂最低高度，单位：m
float64 fork_max_height                       # 叉臂最高高度，单位：m

geometry_msgs/Vector3 lifted_control_offset   # 抬升时控制中心相对base_link的偏移，单位：m

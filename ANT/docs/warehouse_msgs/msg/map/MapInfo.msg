# 地图元数据
# 包含地图的基本描述信息

string  version
string  name
string  description
string  created
string  updated
string  creator

# 坐标系
string  coordinate_type    # 右手坐标系
string  coordinate_unit     # 米
float64 origin_x
float64 origin_y

# 统计信息
int32   node_count
int32   edge_count
int32   zone_count
int32   landmark_count

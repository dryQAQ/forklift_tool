# 叉车地图
# 完整的地图数据结构
string map_id   #地图id
bool map_update
warehouse_msgs/MapInfo info
warehouse_msgs/MapNode[] nodes
warehouse_msgs/MapEdge[] edges
warehouse_msgs/MapZone[] zones

# 当前库区检测快照。
# header.stamp 为本次库区快照生成时间，header.frame_id 为地图坐标系。
std_msgs/Header header

# 全局唯一的库区标识。显示名称和地图归属由订阅端按 zone_id 查询。
string zone_id

# 每个可识别库位各占一项。region_type 固定为 SLOT，region_id 为地图库位编号。
# 各项保留自己的观测时间、active、state 和 reason。尚未观测的库位也保留编号，填 UNKNOWN 和对应原因。
# slots 为空表示本次没有可交付的库位检测明细。
RegionDetection[] slots

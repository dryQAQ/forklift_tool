# 本周期汇总的发布时间和地图坐标系。
std_msgs/Header header

# 本周期的实时区域结果，按 region_type 区分库位、当前轿厢及其他区域。为空表示本周期没有实时区域结果。
RegionDetection[] regions

# 一个库区的快照及逐库位观测。
ZonesDetection zones_detection

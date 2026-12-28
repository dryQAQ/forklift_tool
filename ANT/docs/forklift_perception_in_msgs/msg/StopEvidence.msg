# Session start in Beijing time (YYYYMMDD_HHMMSS_mmm). / 毫秒级北京时间会话起点。
string timer_id
# Active during the STOP session, including the hold. / 急停取证会话期间为 true，含保持期。
bool triggered
# Same markers as the standalone box topic. / 与独立防护框话题共用的标记数组。
visualization_msgs/MarkerArray boxes
IntrusionPoints intrusion_points

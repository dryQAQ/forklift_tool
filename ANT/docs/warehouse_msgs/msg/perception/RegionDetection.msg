# 单个区域的一次观测。header.stamp 为该区域的观测时间，header.frame_id 为地图坐标系。
std_msgs/Header header

# 区域类别。
# SLOT 表示库位
# ELEVATOR 表示当前电梯轿厢
# 其他类别使用其类别名（等待后续业务需求）
string region_type

# SLOT 填地图库位节点标识（如 N016），ELEVATOR 填电梯区域或轿厢节点标识。
# 其他类别有对外区域标识时填写，否则留空。region_id 不依赖具体区域类别。
string region_id

# true 表示该区域的检测窗口已开启，false 表示窗口未开启或已关闭。
bool active

# 未选定目标、观测失效或证据不足。
uint8 UNKNOWN=0

# 已启用空闲判定，并确认检测区域满足空闲条件。
uint8 EMPTY=1

# 已确认主检测区域或入口检测区域存在障碍。
uint8 OCCUPIED=2

# 区域几何配置非法，当前结果不可用。
uint8 FAILED=3

# 该区域的检测状态，取值为 UNKNOWN、EMPTY、OCCUPIED 或 FAILED。
uint8 state

# 判定原因代码。
# NO_TARGET                    未选定检测目标。
# WINDOW_CLOSED                检测窗口已关闭。
# CONFIG_UPDATED               配置更新后等待新的有效观测。
# CALIBRATED_CLOUD_TIMEOUT     标定点云超过有效时限。
# INVALID_GEOMETRY             检测区域几何配置非法。
# NO_GEOMETRY                  缺少检测区域几何配置。
# CLOUD_OR_TF_INVALID          点云或坐标变换不可用。
# VIEW_DIRECTION_UNKNOWN       无法确定有效观测方向。
# SELECTED_CLOUD_UNAVAILABLE   当前选定点云不可用。
# ENTRY_DIRECTION_UNKNOWN      无法确定入口方向。
# NO_ENTRY_PROFILE             缺少入口检测配置。
# INSUFFICIENT_EVIDENCE        观测证据不足。
# UNOBSERVED                   当前周期未获得可靠观测。
# ENTRY_OBSTRUCTED             入口区域被障碍物阻挡。
# CONFIRMED                    占用或空闲状态已确认。
string reason

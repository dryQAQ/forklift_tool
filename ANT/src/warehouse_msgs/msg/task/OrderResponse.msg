# ASK结果响应消息

Header header
# 请求ID（对应ASK请求的requestId）
string request_id

# 车辆ID（根据requestId查找）
string vehicle_id

string order_id           # 订单ID
string order_type           # 订单类型

# 是否审批通过
string approved

string approved_type     #类型  # ACTION / PATH / TASK

# 响应消息描述
string message

# 拒绝原因（审批拒绝时）
string reason
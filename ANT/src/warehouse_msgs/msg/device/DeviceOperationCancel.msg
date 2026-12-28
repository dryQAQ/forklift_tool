# 批量设备操作取消请求；按 batch_id 或 session_id 缩小取消范围
Header header
# 取消指定会话下的操作，可为空
string session_id
# 取消指定批量请求，可为空
string batch_id
# 取消原因，便于日志和上层状态处理
string reason

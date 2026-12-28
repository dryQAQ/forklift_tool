# warehouse_msgs interface mirror

此包只为独立 Noetic 控制台生成 `warehouse_msgs/OrderState`，不包含完整车辆消息包或运行节点。消息逐字节镜像自车辆源码的 `warehouse_msgs/msg/task/OrderState.msg`，保留所有扩展字段；当前兼容 MD5 为 `38a10d1e2c97241539df8d762b0ddfd8`。

This package generates only `warehouse_msgs/OrderState` for the standalone Noetic console. It contains no runtime node or state machine. The full message, including extended fields, is mirrored byte for byte from the vehicle source.

依赖 / Dependencies: ROS 1 Catkin、`message_generation`、`message_runtime`、`std_msgs` 和 `geometry_msgs`。在工作空间根目录执行 `./build_console.sh --skip-install-check`，或选择 `--with-install-check` 验证车辆安装产物；运行由 `forklift_perception_console` 订阅 `/task/state/vehicle`。可用 `rosmsg md5 warehouse_msgs/OrderState` 调试兼容性。

限制 / Limitations: 这是部分接口镜像，不可替代完整车辆包；不要将 Melodic 安装环境叠加到 Noetic 构建环境。更新消息时必须同时验证车辆发布端和控制台的 MD5。This partial mirror must not replace the full vehicle package; both endpoints must agree on the ROS message MD5.

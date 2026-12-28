windows_bus_gateway 感知桥接 AUTO 检测修复（2026-12-22）
=========================================================

现象
----
连接车体后 ANT 感知控制台页头仍显示「感知服务不可用」，但调试台/动态话题能收到
/forklift_perception/* 数据；车体四套感知消息包都已编译。

原因
----
网关源码在 ~/work/external_ws/src/windows_bus_gateway，控制脚本只 source
external_ws/devel/setup.bash；四套感知消息包实际在独立的
~/work/perception_console_noetic/devel（autoware_msgs、forklift_perception_business、
forklift_3d_protection、op_trajectory_evaluator_v2）。
CMake 的 AUTO 检测在没有这些前缀时 find_package 全部失败：
  autoware_msgs_DIR / forklift_perception_business_DIR /
  forklift_3d_protection_DIR / op_trajectory_evaluator_v2_DIR = NOTFOUND
于是 WBGW_ENABLE_PERCEPTION_BRIDGE 自动降为关闭，build 目录也没有
ros_perception_backend.cpp.o。pong.capabilities 没有 perception-console。
能收到 /forklift_perception/* 话题是网关的 dynamic-topics 自动发现，不代表
感知桥接已编入；感知控制台需要的是 perception-console 桥接能力。

修复
----
CMakeLists.txt 的 AUTO 检测（find_package 之前）补充候选前缀：
  <源码工作区上一级>/perception_console_noetic/devel
  <源码工作区上一级>/perception_console_noetic/install
  $HOME/work/perception_console_noetic/devel
  $HOME/work/perception_console_noetic/install
仅当目录存在时追加到 CMAKE_PREFIX_PATH，不改变显式 AUTO/ON/OFF 和已有前缀的优先级。
本修复已写入当前车体的：
  ~/work/external_ws/src/windows_bus_gateway/CMakeLists.txt
（修改前内容在 ~/work/backups/ 中由网关文件服务写入时自动留的备份里）。

在车体上重新编译并重启网关
--------------------------
  cd ~/work/external_ws/src/windows_bus_gateway
  ./start.sh build
  ./start.sh restart

构建日志应出现：
  感知桥接: 已启用（自动检测到四套消息包）
  感知控制桥接已启用（op=perception）

重启后重新连接车体：pong.capabilities 应包含 perception-console，
ANT 页头应从「感知服务不可用」变为建立会话后「感知服务已连接」。
若还显示不可用，查看 ./start.sh logs 与 build/build.log；
必要时执行 ./start.sh build（脚本会重新运行 CMake 配置）。

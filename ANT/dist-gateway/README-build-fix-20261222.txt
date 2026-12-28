windows_bus_gateway 现场编译修复（2026-12-22，版本 1.1.1）
================================================================

适用报错
--------
  ./start.sh
  ... Could not find a package configuration file provided by "warehouse_msgs" ...
  ... 检测到失效的构建缓存，清理 build/ 后重试一次 ...

原因
----
旧版网关编译时直接包含 warehouse_msgs/KeyboardControl.h，而且可选的感知控制桥接
默认开启、连带要求另外四套消息包。start.sh 清理 build/ 后能否编译，取决于当前
shell 所 source 的 ROS 工作区是否恰好包含这些包，所以会出现“有时能通过、有时
识别不到”。CMake 缓存和当前终端环境不一致时，这个现象更明显。

修复内容
--------
1. KeyboardControl 发布改用 ShapeShifter，消息类型、MD5、完整消息定义和字节布局
   保持原样；基础网关编译不再需要 warehouse_msgs，也不再包含其生成头文件。
2. 可选感知桥接改为 AUTO：autoware_msgs、forklift_perception_business、
   forklift_3d_protection、op_trajectory_evaluator_v2 四套包都找得到才启用；
   缺包时仅关闭这个增量功能并继续编译基础网关。
3. start.sh / windows_bus_gateway_ctl.sh 在自动编译时显式传入 AUTO，避免旧缓存
   把可选开关固定为 ON。也可 export WBGW_ENABLE_PERCEPTION_BRIDGE=ON/OFF 覆盖。

包内文件（解压到工作区的 src 目录，按包根目录 windows_bus_gateway/ 覆盖）
-----------------------------------------------------------------------
  CMakeLists.txt
  README.md
  package.xml
  docs/网关一键启动.md
  docs/网关输入输出说明.md
  include/windows_bus_gateway/keyboard_control_wire.h
  src/keyboard_control_wire.cpp
  src/main.cpp
  src/ros_bridge.cpp
  test/keyboard_control_wire_test.cpp
  tools/windows_bus_gateway_ctl.sh

车体端升级（按实际存放位置和下载位置调整路径）
----------------------------------------------
  cd ~/work_sim/external_ws/src
  unzip -o ~/Downloads/windows_bus_gateway-build-fix-20261222.zip -d .
  cd windows_bus_gateway
  rm -rf build
  ./start.sh

本补丁不修改 bus.yaml，不覆盖用户目录的 ~/.config/windows_bus_gateway/bus.yaml。
如需先核对压缩包：

  sha256sum -c windows_bus_gateway-build-fix-20261222.zip.sha256

预期输出：

  windows_bus_gateway-build-fix-20261222.zip: OK

SHA-256：
  8a113f6dbae9897884476718493469657d60a9f8601697ffc8d5b4ea3f7272c4

修复后的预期构建行为
--------------------
  四个可选感知消息包不齐全：
    感知桥接: AUTO -> OFF（四套可选消息包缺失或依赖不全，详见 .../wbgw_perception_probe.log；基础网关不受影响）
    然后基础网关继续配置和编译。
  四套包齐全：
    感知桥接: AUTO -> ON
    编译内容与旧版完整功能相同。

本次离线验证范围
----------------
  - 使用 ros/genmsg 的 compute_md5 / compute_full_text 对 KeyboardControl.msg
    及 std_msgs/Header、geometry_msgs/Twist、geometry_msgs/Vector3 计算：
      MD5 = 899060204782d9ef6d2ae06ce142c558
    与新 C++ 常量、完整消息定义逐字节比对通过。
  - 新 C++ 编码器用 g++ -std=c++17 -Wall -Wextra -Wpedantic -Werror 编译，
    实际输出与按 ROS1 线缆布局独立计算的 78 字节样例逐字节一致。
  - keyboard_control_wire_test 的 3 项 GoogleTest 全部通过。
  - CMake 的 AUTO/ON/OFF 切换、旧缓存覆盖、缺包及传递依赖缺失时降级
    AUTO->OFF、四套假包齐全时 AUTO->ON 均已用 CMake 配置验证。
  - 用 Git Bash 的 bash -n 检查 start.sh/控制脚本语法，并用伪 CMake 实测
    start.sh 的自动构建默认传入 AUTO、显式 OFF 能覆盖。
  - 当前环境没有 ROS Noetic/Ubuntu，未执行整包链接、运行期与真实车体话题联调；
    在车体首次执行上面的 ./start.sh 后，请确认编译日志以及网关是否正常启动和监听。

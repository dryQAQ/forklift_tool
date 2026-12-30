# windows_bus_gateway

车体侧**唯一需要运行**的数据接口进程。把 ROS 话题转成 JSON 帧，
经 TCP（默认 `0.0.0.0:9100`）推给 Windows 上的 `ant_ui`。

- **默认帧格式 v2：16 字节头 + channel 1/2/3**；旧客户端仍可用 8 字节 v1，
  同端口按每条连接的首帧自动判定
- 独立包依赖 ROS 基础、Qt5Core、yaml-cpp、SQLite 3 和 HP-Socket（感知桥接默认 `AUTO`：
  四套既有感知消息包齐全才启用，缺失时自动关闭，见下文；也可显式 `ON`/`OFF`）
- **不需要** rviz / PCL / OpenCV / 编辑器 / ant_ui 源码
- 协议帧独立；但 `warehouse_msgs/KeyboardControl` 的消息类型/字段需与 `ant_ui` 同步，
  任一端变更时两端一起升级
- 三条通道：1 实时/控制，2 文件，3 点云；v2 单帧上限默认 64 KiB / 1 MiB / 4 MiB

```
车体 Ubuntu                          Windows 10/11 x64
┌──────────────────────────┐        ┌───────────────────┐
│ 导航/底盘节点 → ROS 话题  │        │      ant_ui       │
│        ↓                 │        │  (QtCreator 构建) │
│  windows_bus_gateway     │ TCP    │                   │
│  0.0.0.0:9100  ──────────┼───────→│  --connect IP:9100│
└──────────────────────────┘        └───────────────────┘
```

## 快速开始

```bash
# 1. 编译（二选一；无需提前编译 warehouse_msgs）
cmake -S . -B build && cmake --build build       # 任意位置（推荐，最省事）
catkin_make --pkg windows_bus_gateway            # 在工作区里

# （工作区若缓存过 CATKIN_WHITELIST_PACKAGES，需要显式覆盖：
#   catkin_make -DCATKIN_WHITELIST_PACKAGES="windows_bus_gateway" ）

# 2. 体检（环境 / 依赖 / 配置 / 端口 / 话题是否对得上）
./tools/windows_bus_gateway_ctl.sh check
```

> 网关按 `warehouse_msgs/KeyboardControl` 的 MD5/完整定义/字节布局直接发布，
> 不再在编译期 `#include <warehouse_msgs/KeyboardControl.h>`；`warehouse_msgs`
> 只需安装在需要该消息类型的订阅端。消息定义变更时仍需同步 `keyboard_control_message.cpp`
> 与单元测试。`linear.x` 为 km/h，`angular.z` 为转向角 rad，`mode/lift/tilt` 为 uint8 枚举，
> 另带 `lift_speed_percent`/`tilt_speed_percent`（0–100）。
>
> 如果 `build/` 是从另一台机器/另一个系统拷来的，`make` 可能报“没有规则可制作目标
> `/usr/lib/x86_64-linux-gnu/libyaml-cpp.so.0.5.2`”：旧 CMakeCache 记着旧机器的
> yaml-cpp 绝对路径。删掉 `build/` 后重新配置即可；本版 `start.sh` / `build` 会自动
> 检测并清理一次失效缓存，CMake 也改为优先解析本机存在的 yaml-cpp 库路径。

# 3. 启动（没有 roscore 会自动拉起）
./tools/windows_bus_gateway_ctl.sh start

# 4. 装车长期运行（开机自启 + 崩溃 3 s 自恢复）
sudo ./tools/install_windows_bus_gateway_service.sh
```

Windows 端：`ant_ui.exe --connect <车体IP>:9100`，状态栏变绿即链路通。

## 感知控制台桥接（`perception-console`）

`WBGW_ENABLE_PERCEPTION_BRIDGE` 默认 `AUTO`：四套消息包（及其关键生成头）齐全时启用，
否则自动关闭并继续构建。启用后网关在原有 topic 总线上增加
`op:"perception"` 专用控制帧；默认（严格模式）只有原 Business 的 `list_profiles`、
`list_templates`、`get_profile`、`get_template`、`apply_config`、`save_suite`、
`delete_profile` 七个服务都在线时，pong 的能力列表才增加 `perception-console`。
后台约每 3 秒复核一次并缓存：车体没有启动/没有安装感知程序时不会宣告能力，
服务启动后自动加入、服务退出后自动撤回，无需重启网关。能力位与 `op:"perception"`
入口使用同一就绪状态，因此不会出现“网关宣告能力、客户端却收到服务不可用”的
半套会话。

`AUTO` 检测前会把车体上的 `<work>/perception_console_noetic/devel|install`
（以及 `~/work/...`）补进 `CMAKE_PREFIX_PATH`；控制脚本只 source
`external_ws/devel/setup.bash` 时也能找到感知依赖包。

服务在线校验的严格程度由 `config/bus.yaml` 顶层
`perception_service_check_mode` 控制（0/1/2，缺省 0）：

| 值 | 含义 |
|---:|---|
| 0 | 严格（默认）：7 个 Business 服务全部在线才宣告 `perception-console` |
| 1 | 只要 7 个服务里任意 1 个在线就宣告 |
| 2 | 不检查服务是否在线（仅调试用）：桥接初始化成功就始终宣告；感知程序未运行时客户端会握手成功后收到 `service-unavailable` |

修改后需重启网关；只影响 `perception-console` 能力位与 `op:perception` 入口，
不影响普通话题总线。非法值（不是 0/1/2）在加载 `bus.yaml` 时报错拒绝启动。

兼容新感知栈：车体 `forklift_perception_in_msgs` 栈的 business 节点已不再提供
上述七个旧 Business 服务。检测到
`/forklift_perception/operating_condition_status`
（`forklift_perception_in_msgs/OperatingConditionStatus`）话题在线时，
网关同样视为感知服务在线并声明 `perception-console`；此时 `list_suites`
返回空目录，`hello` → `refresh()` 链路仍会保持“感知服务已连接”。

若 ANT 网关重启后回退到 v1 单连接（v1 帧没有通道字节，`meta.channel=None`），
感知控制帧按 legacy 通道 1 处理，`hello` 与刷新请求仍可正常往返。

本版起，`op:"perception"` 的控制 JSON（`hello`、读写 RPC、事件）优先走 v2
通道 2，避开通道 1 的高频话题流；显示请求与点云仍走通道 3。为兼容旧版
`ant_ui`，网关仍接受通道 1 的感知控制：`hello` 在哪个控制通道完成，响应和
该会话的事件就沿哪个通道返回；新客户端优先用通道 2，遇到只认通道 1 的旧
网关时也会临时回退通道 1。更新后先重启车体网关再重启 `ant_ui`。

能力位可用时提供：

- 读取/写入原 Business 的感知套件、运行三快照和车辆门控；
- 管理员编辑会话不再读取/校验密码：ANT 在本机 `ant_ui.json` 的
  `deployment.perception_admin_password` 中配置并本地比对（默认 `"1"`，改完重启
  `ant_ui` 生效），网关只在车辆新鲜空闲时签发短时编辑令牌，写操作仍校验该令牌；
- 通道 3 显示会话只接受 `base_link` 点云，基础按区域组/来源过滤、0.15 m
  体素、5000 点、4 Hz 节流；全量标定走独立订阅；
- 状态灯订阅 `safety_status` / `safety_feedback` /
  `trajectory_avoidance_status`，变化通过 `indicators` 事件推送。

关闭开关只保留原总线功能：

```bash
cmake -S . -B build -DWBGW_ENABLE_PERCEPTION_BRIDGE=OFF
```

`AUTO` 会检查 `autoware_msgs`、`forklift_perception_business`、
`forklift_3d_protection`、`op_trajectory_evaluator_v2` 四套消息包及其关键生成头，
须与本包同一工作区、已安装到 catkin 前缀，或把安装前缀加入 `CMAKE_PREFIX_PATH`。
强制 `-DWBGW_ENABLE_PERCEPTION_BRIDGE=ON` 而依赖不齐全时 CMake 会直接报错说明缺什么。
协议细节与当前实现边界见
`../ANT/src/ant_ui/docs/感知控制台适配协议.md`。部署前应核对车体在线 pong 的
能力位，保留现场已有能力（例如 `perception-config`）并对旧二进制备份。

## 话题自动发现（方案 3，默认开启）

网关每 3 s 拉一次 ROS master 的话题目录，把新话题自动订阅进来；`bus.yaml` 的
`topics:` 默认启用 2 个核心话题和 7 个感知实时点云话题。旧工具其余话题登记为
`enabled: false` 供按需启用。客户端可用 `ant_ui.json` 的 `topics` 段选择订阅话题。
六个滤波点云和一个融合点云话题同时列入 `topic_allowlist.topics`，静态订阅绕过自动发现的 `PointCloud2`
类型过滤。它们通过 v2 通道 3 按话题传输原始 ROS1 点云消息，每路默认最高 10 Hz，
发送最新尚未发送的帧。感知页的两个按钮只控制客户端点云过滤，切换或关闭显示
均保持通道 3 订阅。关闭后客户端在拆帧时丢弃这七路消息，继续确认收到的帧，
不做点云解析、显示或存档，此时仍占用网络带宽。

新版网关在 pong 声明 cloud-window 能力，配套客户端在通道 3 的订阅中设置
`cloud_window` 为 4。接收端按完整帧回复 `cloud_ack`，其中 `content.frames`
是本次确认的帧数。每条连接最多四帧未确认，累计上限 512 KiB，超过该窗口的单帧
独占窗口发送。拥塞时网关轮流发送每路最新帧，丢弃等待超过 250 ms 的帧。
未要求窗口的旧客户端仍能接收原格式。没有客户端订阅时网关释放对应的 ROS 订阅。
旧配置中没有指定 channel 的七个标定或融合条目会在加载时按通道 3 和 10 Hz 处理，
不改写原文件。单帧上限由 `bus.limits.cloud_body_bytes` 控制。

限制全在网关，`bus.yaml` 的 `discovery:` 段与 `topic_allowlist:` 段可调：

| 字段 | 作用 | 默认 |
|---|---|---|
| `enabled` | 关掉即回到"只订阅 `topics:`"的旧行为 | `true` |
| `interval_ms` | 目录刷新周期 | 3000 |
| `default_rate_hz` | 动态话题默认推送频率 | 1 |
| `max_topics` | 动态话题上限；`0` = 不限 | 0 |
| `lazy` | 有人要才订阅 | `false`（发现即订阅） |
| `allow` / `deny` | 名字前缀白/黑名单 | 空 / `/rosout` |
| `deny_types` | 大消息类型黑名单 | 点云、图像、CameraInfo、TF |
| `budget_fps` / `budget_bytes_per_s` | 每连接预算（静态话题不受限） | 60 / 512 KiB |

### 话题通行白名单（`topic_allowlist:`，本包已启用）

本包 `config/bus.yaml` 已启用白名单：放行基础工作界面的 `/current_pose`、
`/signal_controller/active_code`，以及感知相关的 `/vehicle/complete_status`、
`/forklift_perception/applied_config/{filter,protection,trajectory_evaluator}`、
`/forklift_perception/{safety_status,safety_feedback,trajectory_avoidance_status}`、
`/forklift_perception/{route_attribute_status,operating_condition_status}`。
只有 `topic_allowlist.topics:` 里**精确列出**的车体话题允许通过普通总线发给客户端；
不在名单里的静态话题和自动发现话题都不会被订阅、不会出现在 pong 的 `topics` 里，
也无法通过客户端精确名 `subscribe` 订阅（回 `status` 的 `unknown-topic`，`error`
里带 `not-allowed`）。`enabled: false` 时忽略本模块，恢复原有全量行为。
车端另有业务话题时，在车体实际生效的 `bus.yaml` 同名段追加；`topic_allowlist`
只管普通上行总线，感知桥接自己订阅的 applied_config 等话题不走这层名单。

- 只限制「车体 → Windows」的上行数据；下行发布仍由 `publish:` 段单独控制。
- 对**自动发现话题**还会与 `discovery.allow/deny` 取交集；静态话题不走 discovery 的前缀策略，但仍需 `topics.enabled: true` 才会建静态槽（若 `discovery` 开启，禁用的静态条目仍可能作为动态话题被发现）。白名单不会主动启用任何话题。
- 名单是精确话题名，不支持 `*` 通配符；`enabled: true` 时不能为空、不能重复，写错会在启动时直接报错。
- 旧版本网关会忽略本段，需要升级网关后再依赖该开关。

### 下行发布（`publish:`）

支持 `std_msgs/String`、`warehouse_msgs/KeyboardControl`，并保留 `geometry_msgs/TwistStamped` 兼容。键位控制默认声明：

```yaml
publish:
  - /ant_ui/command
  - name: /twist_deploy
    type: warehouse_msgs/KeyboardControl
    frame_id: base_link
```

`ant_ui` 点「控制车辆」后按 20 Hz 发 `KeyboardControl`（W/S→`linear.x`，单位 **km/h**；
A/D→`angular.z` 转向角（±90° 换算 rad）；1/2→`lift`，3/4→`tilt`，0→回零；
`mode/lift/tilt` 为 uint8 枚举，另带货叉/门架泵速百分比；停止补发 `mode=0` 后停发），
网关只做字段校验、填 `header.stamp`/`seq` 并发布到 ROS；车体侧收到后如何处理由车体决定。
`publish:` 声明的话题会被排除在自动发现的上行目录之外，网关不会订阅自己发布的消息。

> 升级提示：现场若存在 `~/.config/windows_bus_gateway/bus.yaml`（优先级高于包内
> `config/bus.yaml`），需要把上面的 `/twist_deploy` 条目手动合并进去，并把旧消息
> 类型改成 `warehouse_msgs/KeyboardControl`；否则客户端会收到 `publish-rejected`，
> 点动按钮会自动回滚。

不启动 `ant_ui`、不碰 ROS 也能单独验这条下行链路：

```bash
python3 tools/probe_publish.py --host <车体IP>        # 默认就是 /twist_deploy + KeyboardControl
python3 tools/probe_publish.py --host <车体IP> --vx 1.26 --steer-deg 90
```

收到 `publish-rejected` = 配置或类型不对（`error` 里写明原因，可直接看出生效的是哪份
`bus.yaml`）；**什么都没收到 = 已接受**——点动成功时网关不回帧，避免 20 Hz 刷爆客户端日志。

客户端侧：`topics.json` 支持精确名与 `/task/` 后接 `*` 的前缀模式；没有该文件 =
全收。协议见 [`../ant_ui/协议v1规范.md`](../ant_ui/协议v1规范.md) §5.6。

**文件路径话题**：车体话题的 `content` 里带 `"mode":"file"` + `"filepath":"/home/robot/work/MAPS/a.pcd"` 时，ant_ui 会通过 `op:"fs"` 分块读取；`content` 没有 `mode`（或 `mode` 不是 `file`）时按普通数据帧处理。网关在 pong 里声明 `file-service` 能力并给出 `fs_root`；路径可以是绝对路径，但必须落在 `fs_root` 内（默认 `~/work` 即 `/home/robot/work`，地图目录通常在 `~/work/MAPS` 下），越界返回 `sandbox-violation`。

协议帧不再在外层组装 `mode` 字段；数据/文件模式只由 `content.mode` 表达。

## 车体最小依赖

| 项 | 说明 | 缺失表现 |
|---|---|---|
| ROS（noetic） | 车体本来就有 | — |
| `ros-noetic-topic-tools` | `type: auto` 用 `ShapeShifter` 通用订阅 | 启动报找不到 `libtopic_tools` |
| Qt5Core 运行时 | 配置解析与 JSON | 启动报缺 `libQt5Core.so.5` |
| `libyaml-cpp` | 读 `bus.yaml` | 启动报缺库 |
| SQLite 3 运行库 `libsqlite3.so.0`（Ubuntu 的 `libsqlite3-0`） | 接收正在写入的 SQLite 日志时创建在线快照。公共头文件已随包提供 | 检查系统运行库及 `third_party/sqlite3/include/sqlite3.h` 是否齐全 |
| HP-Socket C++ 库 | TCP 服务端（随包 `third_party/hp-socket`，`start.sh` 会自动配置运行库路径） | 启动报缺 `libhpsocket.so.6`（重跑 `./start.sh build`；或 `./tools/vendor_hp_socket.sh`） |
| `bus.yaml` + `fs_root` 目录 | 配置与地图沙箱（默认 `~/work`，**必须存在**；地图建议放 `~/work/MAPS` 下） | 起不来 / 「从车体打开地图」失败 |
| `warehouse_msgs`（仅订阅端） | 车体消息包（`KeyboardControl`）；网关按线格式直接发布，编译不再依赖 | 订阅端收不到类型定义时检查其消息包安装 |

`check` 会用 `ldd` 逐项核对，并明确指出缺哪个包。

## 文档

| 文件 | 内容 |
|---|---|
| [docs/网关一键启动.md](docs/网关一键启动.md) | 启动方式、systemd、参数、排错 |
| [docs/网关输入输出说明.md](docs/网关输入输出说明.md) | 车体侧输入、人工输入与网关输出（对接 ant_ui） |
| [../ant_ui/docs/Windows部署与验收.md](../ant_ui/docs/Windows部署与验收.md) | Windows 端部署与验收清单 |
| [../ant_ui/协议v1规范.md](../ant_ui/协议v1规范.md) | 线缆协议（默认 16 字节 v2，v1 兼容） |

## 配置位置

优先级从高到低：

1. `_bus_config:=/path/to/bus.yaml`（rosrun/roslaunch 参数）
2. `~/.config/windows_bus_gateway/bus.yaml`（推荐现场改这里）
3. `~/.config/forklift_nav_deploy/bus.yaml`（旧位置，迁移期只读兼容）
4. `<包>/config/bus.yaml`（包内默认）

`check` / `status` 会打印实际使用的文件；命中旧位置时会提示迁移命令。

## 多网卡（车体有多块网卡时）

- `bus.bind`：`0.0.0.0` 监听所有网卡；填某块网卡的地址（如 `192.168.1.185`）只监听该网卡。
- `bus.self_ip`：告诉 Windows 该连哪个车体地址，用于启动日志、`gw status` 和 pong；
  **不参与监听**。留空时由 `gw` 脚本自动探测，多网卡时建议明确写上。

# forklift_perception_console

叉车感知 RViz/Qt 控制台。活动界面接收安全状态、区域反馈、各路滤波点云、车辆完整状态以及现有路由输入；健康、配置事件和运行状态面板已停用。

启动入口为 `forklift_perception_console.launch`，节点名为 `forklift_perception_console`，可执行文件为 `forklift_perception_console_node`。RViz 标记话题使用 `/forklift_perception_console/*`。

界面默认最大化启动，按 `F11` 进入或退出真全屏，按 `Esc` 从真全屏恢复最大化。最低支持分辨率为 `800x600`：宽度小于 `1366` 或高度小于 `720` 时，RViz 保持主视图，操作区和参数区通过单侧抽屉访问。

侵入显示按区域的 `cloud_source` 订阅实际运行 Filter 快照中的 `SensorConfig.output_topic`，通常为 `/forklift_perception/<sensor_id>/filtered`。例如后左 `bleft` 区域只显示后左滤波云进入该区域的点，后右 `bright` 区域只显示后右来源；不订阅主融合话题 `/forklift_perception/points_fused`。同源话题只订阅一次，多来源区域取指定来源的并集，重叠框内的同一源点只输出一次。`fused` 来源和路线点云预览展开为运行快照中 `enabled && fusion_enabled` 的滤波来源；明确指定单雷达的区域不受该雷达融合开关影响。RViz 仅接收后台处理后的 `/forklift_perception_console/display/intrusions`。

跟随运行使用当前运行区域，编辑模式使用当前草稿区域；输入话题、传感器启用状态和超时始终来自实际运行快照，载入草稿不会假定草稿外参已经生效。侵入显示使用运行 Filter 发布的滤波后、`base_link` 坐标系点云，区域内仅保留命中当前区域的点。方向、组及框的关闭状态均会停止该区域的点云显示。工具栏可独立显示或隐藏侵入点云、安全区域和路线区域；跟随运行模式显示执行器发布的路线区域，编辑模式显示本地草稿路线预览。显示逻辑不改变保护、Business 或车辆控制输出。

每路输入缓存最新只读点云及单调接收时间；后台按显示频率定期重建，车体区域沿用运行 Protection 的 `sensor_receive_timeout_ms`，路线沿用运行 Evaluator 的 `input_timeout_ms`。缺失、过期、非法或错误坐标系的来源独立剔除，其余新鲜来源继续显示；无命中或全部不可用时发布合法 `base_link` 空云清屏，断流后也会过期清屏。区域来源、运行快照或显示生命周期改变时清除旧缓存，并隔离旧订阅回调。关闭侵入显示或进入训练时取消源订阅，恢复后仅使用新到达数据。单路 PointCloud2 不携带配置修订号，Console 的缓存隔离不对网络中新到达帧的服务端配置代次作额外保证。

“全量标定点云”默认关闭，独立订阅 `/forklift_perception/debug/points_fused`：源话题包含所有 `enabled=true` 雷达变换到 `base_link` 后、算法滤波前的融合点，忽略 `fusion_enabled`。Console 后台使用与侵入点云相同的体素采样、刷新频率和点数预算，再将显示云交给 RViz；不对全量云做侵入区域筛选，点云尺寸与侵入点云共用控件。开启时解除整个预览的 ±5m 裁剪和缩放边界，可检查远处标定点；关闭后恢复开启前的相机视角、位置、缩放及视图选择。关闭开关或进入离线训练时取消源订阅并清空显示，返回运行后按原开关状态恢复。服务端源话题仍保留全量点，不受 Console 采样影响。

低配工控机默认使用 `interactive_low_ipc` 显示参数：点云预览约 4 Hz、5000 点预算（区域代表点优先保留）。需要更高预览质量时，可在 launch 中覆盖 `display_update_hz:=8 display_max_points:=20000`；这些参数只影响 Console/RViz 显示，不影响 Protection、Filter 或车辆控制。

防护参数按方向下的区域组编辑。每个组独立保存 `group_id`、启用状态、`cloud_source`、减速框和停车框；组选择、新增、删除、Apply、Save-as-new、回显及 RViz 预览均保留多组结构，包括空框数组和禁用框状态。缺少某类启用框时，覆盖保存或另存为新 Profile 会显示非阻断提示，用户可以继续保存或取消；Apply 不因缺框增加阻断。旧的方向级防护 YAML 不会在 Console 中自动兼容，必须先迁移为 `groups`。

后方方向固定使用 `rear_left_fork` 和 `rear_right_fork` 两个组。后方页内的左右叉臂子页分别编辑区域几何和单一 `cloud_source`；两个叉臂不会再共享方向级传感器列表。旧 `rear/default` 配置只迁移到左叉臂并显示警告，不会复制到右叉臂。两个叉臂使用相同输入或 `fused` 时允许保存，但 Console、Business 和 Protection 会显示输入未隔离警告。


控制台顶部从 `VERSION` 读取软件版本。八项固定尺寸指示灯使用绿（正常）、黄（减速触发）、红（停车触发或异常）、灰（禁用或等待数据）；后方两个叉臂合并显示。状态详情通过中文悬浮提示查看，运行状态不自动弹窗。用户提交、校验、保存、新建、加载及管理员验证失败时显示中文操作结果；提交成功须等待三个运行节点共同回显确认。未知诊断可展开技术详情查看。

CPU 显示优化：两类点云共用 `display_voxel_leaf_size`（launch 默认 0.15m）、`display_update_hz`（默认 4Hz）和 `display_max_points`（默认 5000）。每个体素保留真实输入点，不生成可能跨区域边界的质心。侵入云先按原始点判断 ±5m 内的安全框和路线区域，再采样；每个命中框至少保留一个代表点，代表点超过预算时优先保留。全量云不做近车范围裁剪，体素采样后受点数预算限制。处理位于独立后台队列，使用最新帧，避免原始大云直接进入 RViz。全量标定关闭时，俯视及三维统一裁剪到 base_link 的 X/Y ∈ [-5m,5m]。路线端点外的点不再通过截断投影误判。

全控制台禁用滚轮（含参数控件、弹窗、下拉列表及 RViz）；参数仍支持点击、输入和键盘，滚动区域可拖动滚动条。RViz 工具栏的“放大＋ / 缩小－”每次调整 1.2 倍；全量标定关闭时，俯视最多放大至初始比例的 20 倍，三维最近距离 0.1m，保持 ±5m 显示边界。

停车框与减速框的对齐、紧贴要求为非阻断布局警告，不修改原始几何。Console 校验显示中文提示，提交/保存/新建确认后可继续；尺寸、有限值、来源和结构错误仍阻断。Business 与 Protection 同步接受有效的非紧贴区域框并记录警告。

减速框编辑区提供“建议速度 (km/h)”输入框，默认值为 1.0；该值按减速框独立保存，并随 Profile 的加载、Apply 和 Save-as-new 往返传递。

## 管理员训练模式与任务编辑锁

“训练模式”仅在管理员模式下展示，普通模式隐藏入口，直接调用相关操作也会校验管理员权限。训练模式直接读取包内 `config/perception` 中的 `profiles` 和 `templates`，只保存当前本地套件；停止运行通信，不调用 Business 保存或提交服务，不影响运行参数、索引和标定。管理员离线训练不受运行任务锁影响。

训练模式中退出管理员时，先保存、放弃或取消未保存修改。保存成功或放弃后，控制台退出训练、恢复运行通信并隐藏训练入口；取消或保存失败则保持原模式和草稿。

运行模式订阅 `/vehicle/complete_status`（`autoware_msgs/VehicleStatus`），仅在新鲜消息的 `Vehicle.vehicle_state == 1`（空闲）时开放编辑入口。车辆从空闲进入任务或其他非空闲状态时，保留当前页面、草稿与提交基线，锁定参数、备注、套件载入、保存、新建、删除、Apply 及基线更新；仍可查看方向或回到跟随运行。车辆恢复空闲后解除锁定；运行 revision 已变化时，仍需刷新并确认基线后才能提交。权限不依赖 `Task.task_id`、任务描述字符串或旧 `/task/state/vehicle` 话题。迟到的服务结果不解除车辆状态锁，也不会自动重试提交。

首次未收到车辆状态、未知/非空闲状态或消息超时均锁定运行编辑，并显示具体原因。超时用本机单调时钟计算，不依赖 ROS `/clock` 或消息的零时间戳；订阅使用独立回调队列和线程，避免 Business 服务阻塞影响状态接收。状态失效或退出空闲会撤销已有确认/排队请求，恢复空闲后需重新操作。可覆盖启动参数：

```bash
./run_console.sh vehicle_status_topic:=/vehicle/complete_status vehicle_status_timeout_ms:=2000
```

`vehicle_status_topic` 默认为 `/vehicle/complete_status`，`vehicle_status_timeout_ms` 默认为 `2000`（毫秒）。训练结束后重新初始化车辆状态并恢复订阅，收到新鲜空闲消息后开放运行编辑。任务自动切换 Profile 语义及已有 revision 冲突保护保持不变。

## 跨设备构建与启动

工作空间根目录的脚本按自身真实位置定位文件，支持任意当前目录、符号链接及含空格/中文的路径。默认目录布局：

```text
部署目录/
├── perception_console_noetic/
│   ├── build_console.sh
│   ├── run_console.sh
│   ├── run_console_training.sh
│   ├── console_launch.sh
│   └── console_env.sh
└── workspace/config/perception/
```

在新设备上重新编译，不复用其他设备生成的 `build/`、`devel/` 缓存：

```bash
./build_console.sh
./run_console.sh
```

在交互终端执行 `build_console.sh` 时，脚本会询问是否校验 `autoware.ai/install` 接口产物。新设备没有该目录时输入 `n`，控制台会直接从本工作空间的接口源码生成消息并编译；输入 `y` 则先校验外部产物，失败时不开始编译。提示必须输入 `y` 或 `n`。

无交互终端必须显式选择，不能等待输入：

```bash
./build_console.sh --skip-install-check
./build_console.sh --with-install-check
```

构建默认使用 Noetic、Release、两路编译，关闭测试，不需要 Docker。脚本使用当前执行用户及其系统登记的主目录，在干净环境中运行，并保留桌面显示所需变量。不会从调用终端继承其他 ROS 工作空间的 `PATH`、`PYTHONPATH`、`CMAKE_PREFIX_PATH` 等环境。

启动脚本分为两个入口，共用 `console_launch.sh` 的路径校验、ROS 环境和重复实例检查：

| 入口 | 默认配置 | 默认车辆参数 | 交互 |
| --- | --- | --- | --- |
| `run_console.sh`（实车） | `$HOME/work/workspace/config/perception` | `$HOME/work/PARAM/vehicle_model.yaml` | 始终无菜单 |
| `run_console_training.sh`（培训电脑） | 相邻 `workspace/config/perception` | 按菜单选择 PARAM | 交互终端提供目录选择 |

实车直接启动，无需输入选项：

```bash
./run_console.sh
```

培训电脑使用：

```bash
./run_console_training.sh
```

培训入口依次提供配置目录和 PARAM 菜单：配置可选相邻工作区、包内 `config` 或自定义；PARAM 可选本工作区 `PARAM`、`$HOME/work/PARAM` 或自定义目录。新电脑没有实车目录时可选择包内配置及内置 PARAM。脚本入口本身不绕过管理员权限：进入离线训练仍需在界面开启管理员模式。

显式 `config_root:=...` 或 `CONSOLE_CONFIG_ROOT` 跳过培训配置菜单；显式 `vehicle_model_path:=...` 跳过 PARAM 菜单。非交互运行不等待输入，培训入口默认相邻配置及 `$HOME/work/PARAM`；缺少资源时明确报错，不自动改用其他车辆模型。两个入口均允许独立覆盖：

| 设置 | 用途 |
| --- | --- |
| `CONSOLE_ROS_SETUP` | 默认 `/opt/ros/noetic/setup.bash`；构建和启动使用的 ROS 环境入口 |
| `CONSOLE_CONFIG_ROOT` | 覆盖配置目录；命令行 `config_root:=...` 优先级更高 |
| `PCL_DIR` | 由 CMake 自动查找；可指定 PCL 的 CMake 配置目录 |
| `ROS_MASTER_URI` | 默认 `http://127.0.0.1:11311`；检查和启动使用同一 Master |
| `ROS_IP` / `ROS_HOSTNAME` | 保留显式设置；两者均未设置且使用本机 Master 时默认 `ROS_IP=127.0.0.1` |

脚本将路径按调用时的当前目录解析为绝对路径。所选 YAML 的父目录默认作为模型目录，使用其中的 `default.urdf` 及其引用的本地 mesh。`robot_model_root:=目录` 可独立覆盖模型资源目录及 xacro 的 `param_root`，`robot_model_path:=文件` 可独立覆盖 URDF；模型参数不改变 YAML 路径。例如：

```bash
./run_console_training.sh \
  config_root:=/path/to/config/perception \
  vehicle_model_path:=/path/to/PARAM/vehicle_model.yaml \
  robot_model_root:=/path/to/model_resources \
  robot_model_path:=/path/to/models/forklift.urdf

ROS_MASTER_URI=http://robot-host:11311 ROS_IP=192.168.1.20 ./run_console.sh
CONSOLE_ROS_SETUP=/custom/ros/noetic/setup.bash ./build_console.sh
```

启动阶段检查配置目录、YAML、URDF 和其引用的 mesh，资源缺失或 URDF 无效时给出具体路径并停止启动。部署时应同时带上两个入口、`console_launch.sh` 和 `console_env.sh`。

直接执行 `roslaunch forklift_perception_console forklift_perception_console.launch` 时，`config_root` 默认读取 `CONSOLE_CONFIG_ROOT`，未设置则为空；可通过 `config_root:=...` 显式指定。三份 Console launch 均将相对 `vehicle_model_path` 按 Console 包目录解析为绝对路径，绝对输入保持原值；节点加载 YAML 和默认 `robot_model_root` 使用同一解析结果，模型目录取 YAML 的父目录。仅传 YAML 文件名时，模型目录为 Console 包目录。`robot_model_root` 和 `robot_model_path` 仍可独立覆盖。直接 roslaunch 不执行根目录启动脚本的目录发现与预检查，但同样执行模型预处理与资源校验。

通过上述两个脚本启动时，脚本将 YAML、模型目录和 URDF 路径统一按调用时的当前目录转换为绝对路径。直接 roslaunch 的相对 YAML 沿用包目录语义；显式传入的相对 `robot_model_root` 或 `robot_model_path` 则由模型预处理按 roslaunch 调用目录解析。

容器接口 MD5 检查为可选操作。需指定运行中的容器和容器内工作空间环境脚本的绝对路径：

```bash
./build_console.sh --check-interfaces --container my_ros_container \
  --remote-setup '/deployment/robot workspace/install/setup.bash'

# 单独检查前，先加载本机 ROS 和此工作空间的 devel/setup.bash。
python3 check_interfaces.py --container my_ros_container \
  --remote-setup '/deployment/robot workspace/install/setup.bash'
```

启用检查时，缺少参数、Docker 不可用、容器环境加载失败或接口 MD5 不一致都会以非零状态退出；默认构建不会调用 Docker。`--help` 可查看脚本参数。


## 消息接口来源

本工作空间包含控制台所需的消息接口源码：`autoware_msgs`、`forklift_perception_business`、`forklift_3d_protection`、`op_trajectory_evaluator_v2`，以及已有的 `warehouse_msgs` 最小镜像。车辆编辑锁使用 `autoware_msgs/VehicleStatus`，不再订阅 `OrderState`；已有镜像继续保留用于接口兼容性检查。控制台在 Noetic 主机上直接生成接口，不依赖 Melodic Docker 的 install/devel 文件。

构建前只加载 Noetic：

```bash
source /opt/ros/noetic/setup.bash
./build_console.sh
```

Docker 内的 Melodic 节点继续在 Docker 内使用同一版本的消息源码独立生成接口；跨环境只通过消息 MD5 验证兼容性。不要将 `autoware.ai/install/setup.bash` 加载到 Noetic 控制台构建环境。

### 编译前接口产物校验

选择 `y` 或使用 `--with-install-check` 时，`build_console.sh` 会在运行 `catkin_make` 前，将本地接口包的 `.msg/.srv` 重新计算的 ROS MD5 与 `autoware.ai/install` 中已生成的 Python 接口产物比较。原有四个包继续严格比较全部接口；部分镜像 `warehouse_msgs` 只检查明确列入白名单的 `OrderState`，仍拒绝该接口缺失或 MD5 不匹配。默认外部目录为控制台旁的 `../autoware.ai/install`，也可以指定：

```bash
CONSOLE_INTERFACE_INSTALL_ROOT=/path/to/autoware.ai/install ./build_console.sh --with-install-check
```

校验失败会列出包名、接口名、本地 MD5 和外部 MD5，并在编译开始前退出。选择跳过门控时不需要 `autoware.ai/src` 或 `autoware.ai/install`。该校验只比较消息和服务接口 MD5，不复用外部工作空间的库、头文件或 CMake 配置。


## 车辆参数路径

Console 运行时默认从外部 PARAM 目录加载车辆几何参数：

```text
$(env HOME)/work/PARAM/vehicle_model.yaml
```

因此 Docker 内默认路径为 `/home/autoware/work/PARAM/vehicle_model.yaml`，宿主机默认路径为当前用户的 `$HOME/work/PARAM/vehicle_model.yaml`。通过 `run_console_training.sh` 选择工作区内置 PARAM 时，路径会切换到工作区的 `PARAM/vehicle_model.yaml`。包内 `vehicle_param/vehicle_model.yaml` 仅保留为源码兼容文件，也可通过 `vehicle_model_path:=...` 覆盖默认路径。


### RViz 车辆模型

RViz 使用原生 `rviz/RobotModel`，从专用 `/robot_description_console` 参数显示车辆。Console 启动时用本机 Python 3/xacro 展开 `robot_model_path`，以 `robot_model_root` 作为 xacro 的 `param_root` 并解析本地 mesh 路径；因此宿主机必须具备 URDF 和它引用的模型资源。生成结果只写入 `/robot_description_console`，不覆盖服务器的全局 `/robot_description`。

模型严格遵循 URDF 的 `visual/origin`、`rpy` 和 `mesh/scale`，不读取 `vehicle_model.yaml` 对齐模型。YAML 继续独立用于车辆 ID、方向基准点、安全区域和侵入点几何计算。当前单 `base_link` 模型可直接在 RViz 的 `base_link` 固定坐标系显示；若使用多 link 模型，需另行提供相应 TF。模型不再依赖 `/vehicle/model_markers`。

URDF、模型资源或模型路径变更后，退出并重新启动 Console，使模型预处理与 RobotModel 重新加载。

### 特殊工况套件与真实区域组

控制台按“基础 / 工况”展示套件和中文名称。固定工况为 `special_rotation`（自转补充防护）、`special_pickup_approach`（取货接近小范围防护）、`special_unloading`（卸货防护，预留），初始均为 v2 且关闭自动启用。编辑工况时可保存完整四文件配置；自动启用、实际合成方向和取货距离阈值保存在 `profile.yaml` 的 `suite_kind`、`condition` 中。卸货自动启用开关保持只读关闭。工况由 Business 合成，只允许保存，不允许删除、复制为基础套件或直接提交 Apply。

“3D 防护”按方向列出真实区域组，可新增、删除和重命名区域组；每组独立保存 ID、单一点云来源、开关和框体。前后左右方向、所有区域组和全部框体均参与 RViz 与侵入点云显示；`rotation__` 前缀属于运行合成区域，禁止持久化到普通套件。旧草稿字段仍可读取，新模型与在线/离线保存不会合并不同区域组的几何。

跟随运行显示三个下游实际共同应用的有效配置。选择当前基础套件作为编辑基线时，通过 `/forklift_perception/get_base_config` 读取未叠加工况且可包含未落盘人工修改的基础快照；其他套件使用原有读取服务。`/forklift_perception/operating_condition_status` 展示请求/应用工况、基础套件、目标/应用 revision 和等待或失败原因。在线编辑仍遵循原有车辆空闲门控，离线训练继续只写本地套件。

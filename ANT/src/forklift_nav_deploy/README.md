# forklift_nav_deploy

叉车导航地图编辑器 - 模块化 ROS1 (Noetic) 包

## 功能特性

- **站点管理**: 添加、删除、移动站点（紧邻压缩 ID）
- **路线管理**: 连接站点创建路线，支持多种路线类型
- **楼层支持**: 多楼层地图管理
- **车体模型显示**: 楼层选择左侧的“模型”下拉框可导入 STL/DAE/OBJ，在 RViz 中按 `base_link` 实心显示车体，颜色、位置与旋转均可独立调整
- **区域管理**: 关联点和关联区域支持
- **动作配置**: 抬升/下降动作配置
- **TXT 兼容**: 完全兼容原有 11 个 TXT 文件格式
- **声光配置**: 编辑 `signal_controller` 输出和 `business_status` 约束，详见 [声光配置](docs/signal_configuration.md)

声光输出文件要求 `hardware.light.model` 必填，取 `light_strip`（灯光编号 0–16）或
`ruibote`（灯光编号 1–6），对应 `signal_outputs_light_strip.yaml` 和
`signal_outputs_ruibote.yaml` 两套配置；瑞博特配置需通过 `signal_outputs_file`
参数或配置对话框显式选择。编辑器只接受该新格式，不含 `model` 的旧文件会被拒绝。

声光配置修复及测试记录见 [修复结果](docs/signal_configuration_fix_results_2026-10-12.md)。

TXT 和 JSON 编辑器共用顶栏的「保存」按钮。点击 ANT 上位机全局菜单栏的「版本帮助」可查看版本信息。

TXT / JSON 编辑页支持先旋转地图，再用 Ctrl + 左键按屏幕方向框选。
松开鼠标后，屏幕矩形四角转换为 map 平面多边形，按当前楼层选中站点。
框选之外也可以按住 Ctrl 逐个左键单击站点：点中则切换该站点的选中状态，
点空白处保持当前选区不变。验证结果与截图见
[屏幕框选 UI 验证](docs/box_selection_ui_2026-10-12/README.md)。

JSON 编辑页框选（或逐点选中）点位后，选区中心的橙黄色圆盘和“旋转中心”文字默认
不显示，避免遮挡操作起始位置。该开关集中放在
`src/ui/json_editor_widget.cpp` 的 `kShowGroupRotateCenterMarker`（默认 `false`），
需要恢复显示时改为 `true` 即可；面板上的“中心 (x, y)”文字不受影响。

JSON V2 编辑器中，选中两个及以上站点时，两端都被选中的路径会自动以黄色虚线
显示避障区域（左/右/前/后距离，含数值标签）。在“修改选中站点间路径...”批量
属性或单条路径属性对话框中调整避障参数时，虚线区域会实时更新；关闭避障开关后
不再显示。

在「修改 → 修改选中站点间路径」中，默认显示两端都在选区内的全部路径。
以首条有效路径的起点到终点为参照，同向在右侧，反向在左侧。近似垂直
（90° ± 1°）和无有效方向的单向路径仅在「全部方向」中显示。双向路径在每档
各显示一次。切换方向会选中全部显示项，可按 Ctrl 点击调整，只对选中项应用属性。

在「关联区域 → 新建关联区域并添加」中，通用区域可选避让区，工作区可选工作区域
或暂存区。保存后可在 `zones.json` 的 `subTypes` 数组查看用途。

同一站点可以同时配置**动作属性**（`ACTION`）和**前置点属性**（`PRE_POINT`），
两者各自保存独立的 `actionRules`（前置点另有 `boundCarports`），新增、修改、删除
其中一条都不影响另一条。库位属性的“关联动作点”（`linkedActions`）新增可选
`bindingType` 字段，用来标明引用来自 `ACTION` 还是 `PRE_POINT`：

- 编辑动作属性或前置点属性时，自动重映射只调整 `bindingType` 与当前绑定一致的引用；
- 未标注 `bindingType` 的旧引用，只有在该站点不存在另一种动作类属性（即类型不冲突）时
  才继续自动调整（与原行为一致）；
- 站点同时有两种属性时，未标注类型的旧引用不会被自动修改，保存后会提示手动核对。

窗体头部“点云来源”左侧的 **避障范围显示** 复选框控制该功能：取消勾选后不再
绘制任何避障虚线，也不再随对话框参数刷新；状态保存在
`QSettings`（`editor/json/avoidancePreviewEnabled`）。该开关仅在 JSON
schema_v2 编辑页可用，TXT 编辑页会自动置灰。

楼层选择左侧的“模型”下拉框列出“不显示”、**项目 `models/` 目录内的模型**、
最近使用的模型文件和“导入模型…”。**生产环境的默认模型来自
`~/work/PARAM/GlobalParam.yaml`**：读取 `GLOBAL.vehicle.id` 作为文件名 `xx`，
在同一目录查找 `xx.STL` 并默认渲染。每次启动都以该模型为准，忽略上次保存的手动选择；
配置文件不存在、没有 `id` 或找不到 STL 时默认不显示车体模型。

项目模型统一放在 `src/forklift_nav_deploy/models/`：直接替换或新增
`*.stl`/`*.dae`/`*.obj` 文件，下拉框下次打开即会列出；运行中被替换的文件会被
`QFileSystemWatcher` 检测到并自动重新加载。通过“导入模型…”选择项目外的文件
只会记入 `QSettings` 最近列表，不影响 `models/` 内的模型。模型显示会自动识别毫米/米单位
（按包围盒最大跨度判断），把水平长轴对齐到 `base_link` 的 +X，并将包围盒中心
与车底对齐到原点。运行中的选择结果保存在 `QSettings` 的 `editor/vehicleModelFile`。

模型只是**显示物**，不会改变 `base_link`、地图或站点数据。若显示位置/方向需要微调，
点击模型下拉框右侧的 **调整模型位置** 按钮：对话框可调节
前后/左右/上下偏移（米）、横滚/俯仰/航向旋转（度）、统一缩放与显示颜色，
调节过程中实时预览，取消会恢复原状态。

该对话框是**非模态**的，且**窗体自身可拖动**：按住顶部的提示文字或对话框空白处
即可把窗体拖到屏幕任意位置，方便对照画布查看效果。对话框中各字段旁带有文字提示：

| 字段 | 提示内容 |
|---|---|
| 前后 X | 车头方向为正（米） |
| 左右 Y | 车辆左侧为正（米） |
| 上下 Z | 向上为正，0 = 车底贴地（米） |
| 横滚 | 绕 X 轴（车头方向）旋转 |
| 俯仰 | 绕 Y 轴（车宽方向）旋转 |
| 航向 | 绕 Z 轴水平转向 |
| 统一缩放 | 显示倍率 |
| 坐标轴大小 | base_link 坐标轴的显示倍率（1 倍为默认） |

旋转是在“长轴自动对齐 +X、水平居中”基础上叠加的角度：上下颠倒把横滚设为 180，
车头朝向相反把航向设为 180。

界面只显示中文名称（横滚/俯仰/航向），缩放框只显示倍率数值，
`× 0.001` 的换算在内部完成，不作为界面文字展示。

**base_link 显示大小**：`坐标轴大小`（单位「倍」，范围 0.1~20，默认 1）用于放大/缩小
RViz 中 `base_link` 的坐标轴标记，便于远距离观察车体位置。它只修改 RViz `TF` 显示的
`Marker Scale` 属性，**不影响车辆实际尺寸、TF 变换或地图/站点数据**。
配置保存在 `QSettings` 的 `editor/vehicleBaseLinkScale`，值会被收敛到 0.1~20。

两种显示模式下都已限定为**只缩放 base_link**：

- JSON 编辑页（`BaseLinkOnly`）：直接缩放唯一的 base_link 显示；
- TXT 编辑页与部署主界面（`FullTree`）：额外创建一个只含 `base_link` 的 TF 显示
  （`Base Link TF (scaled)`）承载倍率，并在整树显示中隐藏 `base_link`，
  因此整棵树其余坐标系保持原始大小，也不会重复绘制。
  该显示沿用整树原有的基准大小（`FORKLIFT_TF_MARKER_SCALE_FULL_TREE`），
  所以倍率为 1 时外观与改动前一致；帧过滤优先用 Noetic 的 `Filter (whitelist)`，
  没有该属性时退回 `Frames` 逐帧开关（兼容 Melodic）。

对话框内部显式设置了浅底 + 黑色文字，并让 `QLabel`/`QGroupBox` 背景透明。
这是必须的：编辑页与主界面的浮层面板样式表包含 `QLabel{color:#f0f0f0}` 与
`QFrame#editorPanel{background:#303030}`，而 `QLabel`、`QGroupBox` 都继承 `QFrame`，
不覆盖就会出现“浅色字 + 深色块”导致文字不可读。

调整量保存在 `QSettings`
（`editor/vehicleModelOffsetX/Y/Z`、`editor/vehicleModelRollDeg/PitchDeg/YawDeg`、
`editor/vehicleModelScale`）。

缩放对外只显示倍数 `x`（默认 `1`），内部按 `x × 0.001` 作用于模型数据，
因此毫米导出的模型输入 `1` 即为正确尺寸。旧版本保存的绝对值（如 `0.001`）
或 `0`（自动）会在读取时自动转换为 `x`。

显示材质由程序单独构建（不走模型自带材质）：`ambient`、`diffuse`、自发光
全部设为所选颜色，且关闭纹理、开启 `CULL_NONE` 双面渲染，因此
**正面、背面、内部空洞以及网格上的空白/透空区域都填充同一种颜色**，
不受场景明暗影响，也不会露出背景。颜色在“调整模型位置”对话框中用取色器选择，
默认红色，保存在 `QSettings`（`editor/vehicleModelColor`，格式 `#rrggbb`）。

## 目录结构

```
forklift_nav_deploy/
├── include/forklift_nav_deploy/      公共头（按模块分目录，与 src/ 对应）
│   ├── bus/                         车体网关
│   ├── core/                        枚举、地图数据、站点、嵌套模型
│   ├── export/                      TXT → JSON 导出
│   ├── json/                        JSON v2 文档/工作区/持久化/曲线/Marker
│   ├── loader/                      TXT 加载
│   ├── manager/                     地图管理与服务
│   ├── point_cloud/                 点云管理/出图/控件
│   ├── ui/                          编辑器界面
│   │   └── dialogs/ handlers/ layout/ station_module/ undo_redo/
│   ├── utils/                       日志、路径、站点对齐与变换
│   └── version.h
├── src/                             实现；模块子目录与 include/ 同名
│   ├── bus/                         网关：帧编解码/话题表/ROS 桥/文件服务/gateway_main
│   ├── core/                        基础数据结构实现
│   ├── export/                      TXT → JSON 导出实现
│   ├── json/                        JSON v2 文档/工作区/持久化/曲线拟合/Marker
│   ├── loader/                      TXT 加载实现
│   ├── manager/                     地图管理与服务实现
│   ├── point_cloud/                 点云管理/出图/控件实现
│   └── ui/                          编辑器组件：deploy_main_window 是编辑器入口
├── config/                          bus.yaml、rviz 配置、pointcloud_to_image.yaml
├── launch/                          bus_gateway.launch、forklift_nav_editor.launch
├── maps/load/                       TXT 样例（11 个旧格式文件，TXT 链路回归用）
├── models/                          车体显示模型；默认模型规则见 models/README.md
├── schema/schema_v2/                JSON v2：*.schema.json、example/、converted/
├── docs/                            工具文档；<topic>_<date>/ 为验收证据（日志/截图）
├── CMakeLists.txt
├── package.xml
└── README.md
```

`ant_ui` 通过源清单吸收本包的可移植子集（去掉 RViz/PCL 的界面与控制层），包内目录结构保持不变。

## 构建 (ROS1 Noetic)

```bash
# 克隆到 catkin 工作空间
cd ~/catkin_ws/src
git clone <repo_url> forklift_nav_deploy

# 安装依赖
sudo apt install ros-noetic-qt5-* ros-noetic-rviz

# 编辑器可单独构建，声光模块仅访问 YAML 文件
cd ~/catkin_ws
catkin_make -DCATKIN_WHITELIST_PACKAGES="forklift_nav_deploy" -j4

# Source
source devel/setup.bash
```

声光模块的文件路径和构建说明见 [声光配置](docs/signal_configuration.md#构建依赖)。

### 使用 colcon 单包构建 (Melodic / Noetic)

在工作区根目录执行以下命令。Noetic 环境请将 `melodic` 改为 `noetic`。

```bash
# 清除旧安装目录的前缀，再加载 ROS 环境
unset CMAKE_PREFIX_PATH
source /opt/ros/melodic/setup.bash

colcon list
CMAKE_BUILD_PARALLEL_LEVEL=4 MAKEFLAGS=-j4 colcon build \
  --packages-select forklift_nav_deploy
source install/setup.bash
```

若 `src/CMakeLists.txt` 是 catkin 顶层文件的软链接，colcon 默认扫描会将
`src` 识别为一个 CMake 包，不再查找内部的 ROS 包，导致
`ignoring unknown package 'forklift_nav_deploy'`。使用 colcon 的工作区应将该
软链接移走；本工作区已备份为 `src/CMakeLists.txt.catkin-backup`。
`catkin_make` 或 `catkin_init_workspace` 可能重新生成 `src/CMakeLists.txt`，
切换回 colcon 时需要再次移走它。若需要保留顶层文件，也可以显式添加
`--base-paths src/forklift_nav_deploy` 构建单包。

`CMAKE_PREFIX_PATH` 中不存在的 `install/forklift_nav_deploy` 是旧环境残留。
构建前清除该变量并重新加载 ROS 环境，构建成功后再加载工作区的
`install/setup.bash`。

本模块的 `test` 目录已在完成 UI 验证和既有回归测试后删除，构建不再引用测试文件。

## 运行

`map_dir`、`pointcloud_dir`、`signal_outputs_file`、`state_constraints_file`、
`vehicle_model_config`、`vehicle_model_file` 均支持 `~` 和 `~/...`，
程序会按运行用户的主目录展开。容器中的 `~` 对应容器用户的主目录。
绝对路径和普通相对路径保持原值。

未指定 `signal_outputs_file` / `state_constraints_file` 时，编辑器优先使用车体统一布局
`~/work/workspace/config/sensor/` 下的两份配置；该目录不存在时再按工作区布局查找，
都没有时仍以该车体统一布局作为配置对话框的默认路径。

启动时默认车体模型按以下顺序确定：

1. `vehicle_model_file`（ROS 参数，非空时直接使用该 STL）；
2. `vehicle_model_config` 指定的 `GlobalParam.yaml`（默认
   `~/work/PARAM/GlobalParam.yaml`），读取 `GLOBAL.vehicle.id` 并在同目录查找
   `xx.STL`；
3. 以上都不可用时默认不显示车体模型。

```bash
# 启动编辑器
roslaunch forklift_nav_deploy forklift_nav_editor.launch

# 指定其他车辆参数文件（例如开发机上的仿真配置）
roslaunch forklift_nav_deploy forklift_nav_editor.launch \
  vehicle_model_config:=$HOME/work_sim/PARAM/GlobalParam.yaml

# 或直接运行
rosrun forklift_nav_deploy forklift_nav_editor
```

## 数据文件格式

完全兼容原有 TXT 格式：

1. `initpoints.txt` - 站点位置
2. `initpaths.txt` - 路线
3. `actions.txt` - 动作点
4. `carports.txt` - 库位点
5. `charges.txt` - 充电点
6. `detects.txt` - 识别点
7. `connects.txt` - 对接点
8. `stops.txt` - 停止点
9. `waits.txt` - 等待点
10. `portsToact.txt` - 库位与动作点链接
11. `association.txt` - 关联区域

## 设计理念

- **以站点为核心**: 所有属性都是站点的属性
- **紧邻压缩**: 删除后 ID 连续紧凑
- **引用同步**: 所有引用关系自动更新
- **回调通知**: UI 层通过回调自动刷新
- **索引优化**: hashmap 提供 O(1) 查询

## 快捷键

| 快捷键 | 功能 |
|--------|------|
| `Ctrl + N` | 新建地图 |
| `Ctrl + O` | 打开地图 |
| `Ctrl + S` | 保存 |
| `Delete` | 删除选中站点 |
| `Ctrl + 左键拖拽` | 框选站点（替换当前选区） |
| `Ctrl + 左键单击` | 切换单个站点的选中状态（框选的补充） |
| `Space` | 平移模式 |
| `+` / `-` | 放大 / 缩小 |

## 依赖

- ROS1 Noetic
- Qt5
- geometry_msgs
- visualization_msgs
- rviz

## 车体网关（forklift_bus_gateway）

`config/bus.yaml` 的 `fs_root` 是文件服务沙箱根。顶层 `signal_config` 额外声明两份
车体配置（声光输出/业务状态约束）的绝对路径：网关在 pong 里上报
（`capabilities` 含 `signal-config`），并允许文件服务按绝对路径 `read/stat/write`
这两个文件，即使它们在 `fs_root` 之外；`list/mkdir/remove/rename` 仍只允许
`fs_root` 内。ant_ui 的「车体配置」据此直接编辑车体上的两份 YAML。详见
[声光配置 · 车体侧远程编辑](docs/signal_configuration.md#车体侧远程编辑ant_ui--网关)。

顶层 `perception_config` 同样声明车体感知配置模板（默认
`~/work/workspace/config/perception/runtime.yaml`）的绝对路径：网关在 pong 里上报
（`capabilities` 含 `perception-config`，字段 `perception_config.path`），并把该文件
加入同一个文件服务白名单。ant_ui 部署工具页「修改路线 / 批量修改路径属性」的
“感知配置”下拉据此读取车体上的 runtime.yaml；不配该段时客户端按
`ant_ui.json` 的 `deployment.perception_profile_vehicle_path` 或内置
`fs_root` 相对路径 `workspace/config/perception/runtime.yaml` 回退。

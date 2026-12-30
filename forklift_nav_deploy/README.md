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
- **NDT 初始定位**: 启动后收到首帧 `/current_pose` 时，自动用车辆当前位姿更新 `~/work/workspace/param/ndt_init_pose.yaml`
- **声光配置**: 编辑 `signal_controller` 输出和 `business_status` 约束，详见 [声光配置](docs/signal_configuration.md)

声光输出文件要求 `hardware.light.model` 必填，取 `light_strip`（灯光编号 0–16）或
`ruibote`（灯光编号 1–6），对应 `signal_outputs_light_strip.yaml` 和
`signal_outputs_ruibote.yaml` 两套配置；瑞博特配置需通过 `signal_outputs_file`
参数或配置对话框显式选择。编辑器只接受该新格式，不含 `model` 的旧文件会被拒绝。

声光配置修复及测试记录见 [修复结果](docs/signal_configuration_fix_results_2026-10-12.md)。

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

同一站点可以同时配置**动作属性**（`ACTION`）和**前置点属性**（`PRE_POINT`），
两者各自保存独立的 `actionRules`（前置点另有 `boundCarports`），新增、修改、删除
其中一条都不影响另一条。库位属性的“关联动作点”（`linkedActions`）新增可选
`bindingType` 字段，用来标明引用来自 `ACTION` 还是 `PRE_POINT`：

- 编辑动作属性或前置点属性时，自动重映射只调整 `bindingType` 与当前绑定一致的引用；
- 未标注 `bindingType` 的旧引用，只有在该站点不存在另一种动作类属性（即类型不冲突）时
  才继续自动调整（与原行为一致）；
- 站点同时有两种属性时，未标注类型的旧引用不会被自动修改，保存后会提示手动核对。

窗体头部“点云来源”左侧的 **避障范围显示** 复选框控制该功能：取消勾选后不再
绘制任何避障虚线，也不再随对话框参数刷新。每次启动默认关闭（不记忆上次状态）。
该开关仅在 JSON schema_v2 编辑页可用，TXT 编辑页会自动置灰。编辑器每次启动默认
进入 JSON 页，不沿用上次停留的协议页。

“避障范围显示”左侧的 **快速添加站点** 开关默认关闭，状态保存在
`QSettings`（`editor/json/quickAddStationEnabled`）。开启后，在 JSON
编辑页按 `A` / `a` 会在**车体当前位置**新增一个站点（订阅 `/current_pose`），
此时选中站点的 `A` 键旋转行为不生效；未收到车体位姿时只弹出提示，不会添加站点。
关闭开关后 `A` 恢复为逆时针旋转选中站点。TXT 编辑页同样会自动置灰。

左侧工具栏“添加曲线路径”下方的 **对齐站点**（仅 JSON schema_v2 编辑页）用于把多个
站点投影到一条参考直线上。参考直线过基准站点，方向取**基准站点的 8 个方向角**：
以基准朝向为 0°，前 0°、后 180°、左 +90°、右 −90°，四个斜向为 ±45°/±135°
（弹窗不再提供自定义绝对角）。基准站点本身不移动，Z、楼层与站点朝向保持不变，
曲线控制点也不变。弹窗支持两种模式：
模式1读取画布选区，基准站点可下拉选择或直接输入任意 ID；模式2手动输入基准站点 ID 与
目标站点 ID（英文/中文逗号、空格、顿号、分号均可分隔）。弹窗可拖动，不再显示坐标表格；
取消/关闭/Esc 会立即还原，应用后写入撤销栈。

JSON 编辑页中 **对齐站点** 下方的 **区域站点** 按钮打开非模态区域列表。列表按当前楼层
汇总 `node_group` 与 `polygon` 区域成员；支持关键字、区域类型和子类型
筛选。列表字段宽度按表头和内容自适应。点击区域行会在 RViz 中显示其会员站点周围的红色
不透明闪烁圆盘，半径为 `0.7 m`；
闪烁周期默认为 `600 ms`。切换楼层、区域数据变化或关闭列表时会同步更新或清除高亮。

“对齐参数”内的 **启用对齐** 控制是否做横向投影，其下方 **在地图上预览对齐效果**
单独控制该变换的地图预览；同一分组中的 **启用统一间隔** 与
**在地图上预览间隔效果** 同理（间隔控件与对齐控件合并显示在“对齐参数”内）。
两者互不影响：只勾选对齐预览时按原位置投影，
只勾选间隔预览时按原有相邻站点连线方向重排，两者都勾选时先投影再按间隔排布。对齐和间隔
均按站点相对基准点的距离从近到远排序，等距时按方位角排序，因此结果不受站点 ID 或输入/
选中顺序影响。统一间隔以基准站点为起点，第 1 个目标距基准 1 个间隔；后续间隔沿用排序后
相邻站点的原始连线方向，不受“对齐方向”选项影响。固定值可在 0.1–100 m 之间输入。两个启用开关都关闭时
没有可执行的位置调整，应用按钮会禁用并给出提示；
勾选统一间隔不会自动勾选启用对齐。应用时「启用对齐」和「启用统一间隔」只能选择一项；
若同时勾选，点击应用会提示“只允许一次操作”并保持弹窗打开，不会提交变更。

两个预览开关**默认开启**：切换对齐方向即可在画布上直接看到效果，无需先点“应用对齐”；
方向下拉的 tooltip 说明了各方向相对基准朝向的角度偏移；“基准朝向”“直线角度”两行
已从弹窗隐藏（控件与数值更新逻辑保留，需要时取消 `paramsForm->addRow` 那两行的注释即可）。
若所选站点本来就在该方向的直线上、投影不会产生任何位移，会自动改按 **固定间隔** 从基准
站点起沿该方向重排（校验区与日志标注“原位置已对齐，改按固定间隔重排”），因此切换方向
总有明确结果；只有当站点既已在该直线上、又与固定间隔完全一致时，才会提示无需移动。

当所选站点几乎垂直于对齐方向排布时（例如站点排成一列、却选择“左侧/右侧”），纯投影
会把它们全部压到基准站点同一点而重合，无法使用。此时改为 **列变行**：把各站点原有的
横向间距取绝对值后作为沿线间距，保持原来的顺序与相对距离，排成一条沿对齐方向的直线；
落点始终在该方向一侧（例如基准朝 −Y 时，左侧落在 +X、右侧落在 −X），方向不同结果不同。
校验提示会标注“已转为横向排布”。
沿线跨度大于横向跨度的常规情况仍按纯投影对齐。

楼层选择左侧的“模型”下拉框列出“不显示”、**项目 `models/` 目录内的模型**、
最近使用的模型文件和“导入模型…”。**生产环境的默认模型直接取自车辆参数目录
`~/work/PARAM/`**：该目录下只有一个 `*.STL` 时直接渲染它，有多个时取最新修改的一个；
每次启动都以该模型为准，忽略上次保存的手动选择。目录不存在或没有 STL 时默认不显示车体模型。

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

> 当前版本按需求**隐藏了模型相关控件**（“模型：”标签、模型下拉框与“调整模型位置”按钮），
> 默认模型仍按上面的规则自动加载并渲染；控件与逻辑均保留，
> 需要恢复时去掉 `editor_layout_manager.cpp` / `deploy_main_window.cpp` 中的 `hide()` 调用即可。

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
├── include/forklift_nav_deploy/
│   ├── enums.h              # 枚举定义
│   ├── nested_models.h       # 嵌套数据结构
│   ├── station.h             # 站点结构
│   ├── map_data.h           # 地图数据容器
│   ├── txt_loader.h          # TXT 加载器
│   ├── map_manager.h         # 地图管理器
│   ├── station_list_widget.h # 站点列表组件
│   ├── map_canvas_widget.h   # 地图画布组件
│   ├── property_panel.h      # 属性面板组件
│   ├── path_list_widget.h   # 路线列表组件
│   └── main_window.h         # 主窗口
├── src/
│   ├── data/                 # 数据结构实现
│   ├── loader/               # TXT 加载器实现
│   ├── manager/              # 管理器实现
│   ├── ui/                   # UI 组件实现
│   ├── main_window.cpp
│   └── main.cpp
├── launch/                   # 启动文件
├── config/                   # 配置文件
├── maps/                     # 地图数据目录
├── models/                   # 车体显示模型（内置文件列表，默认值见 models/README.md）
└── CMakeLists.txt
```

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
`vehicle_model_dir`、`vehicle_model_file` 均支持 `~` 和 `~/...`，
程序会按运行用户的主目录展开。容器中的 `~` 对应容器用户的主目录。
绝对路径和普通相对路径保持原值。

启动时默认车体模型按以下顺序确定：

1. `vehicle_model_file`（ROS 参数，非空时直接使用该 STL）；
2. `vehicle_model_dir` 指定的目录（默认 `~/work/PARAM`）下的 `*.STL`：
   只有一个时直接使用，多个时取最后修改时间最新的一个；
3. 以上都不可用时默认不显示车体模型。

```bash
# 启动编辑器
roslaunch forklift_nav_deploy forklift_nav_editor.launch

# 指定其他车辆参数目录（例如开发机上的仿真配置）
roslaunch forklift_nav_deploy forklift_nav_editor.launch \
  vehicle_model_dir:=$HOME/work_sim/PARAM

# 或直接运行
rosrun forklift_nav_deploy forklift_nav_editor
```

### 桌面快捷方式

通过 `colcon build`（或 `catkin_make install`）安装时，会在当前用户的应用程序菜单中自动创建或刷新
“部署工具”快捷方式，并在桌面目录创建快捷方式。图标和配置文件位于
`~/.config/forklift_nav_deploy/`；配置文件只在首次创建时复制，后续安装会保留用户修改。
桌面快捷方式会尝试自动标记为可信；如果桌面环境仍提示“设置启动”，可右键快捷方式并选择“允许启动”。
`catkin_make` 只构建 `devel` 空间时不会运行安装钩子，可手动执行：

```bash
bash src/forklift_nav_deploy/scripts/install_desktop_shortcut.sh
```

快捷方式打开终端并运行现有的 `forklift_nav_editor.launch`，因此可以查看 ROS 日志。
启动脚本会加载工作区的 `devel/setup.bash` 或 `install/setup.bash`；ROS 默认从
`/opt/ros/noetic` 或 `/opt/ros/melodic` 加载。自定义 ROS 安装位置时，可设置
`ROS_SETUP` 指向对应的 `setup.bash` 后再启动。

默认图标文件为 `~/.config/forklift_nav_deploy/ant_ranger.jpg`，同时用作应用窗口图标。默认配置模板为
[desktop_shortcut.yaml](config/desktop_shortcut.yaml)，首次安装时复制到
`~/.config/forklift_nav_deploy/desktop_shortcut.yaml`。配置中的 `icon_path` 支持 `~/...`、
绝对路径和相对工作区根目录的路径。修改配置后重新运行安装脚本，或再次执行安装，即可刷新快捷方式。

移除当前用户安装的快捷方式：

```bash
bash src/forklift_nav_deploy/scripts/install_desktop_shortcut.sh --remove
```

### NDT 初始定位自动写入

程序启动后会等待 `/current_pose`（`geometry_msgs/PoseStamped`）的第一帧，
读取原文件后，把消息里的 `position.x/y/z` 与 `orientation.x/y/z/w`
**原样**原子写入固定文件：

```
~/work/workspace/param/ndt_init_pose.yaml
```

数值不做任何变换计算（不做四元数归一化、不做精度截断），消息里是什么就写什么。
只更新 `position` 与 `orientation` 下的 7 个数值：文件中其他键、键顺序、注释与排版均原样保留，
不会被重写或丢失。标准单行流式格式示例：

```yaml
{position: {x: 1.0, y: 2.0, z: 0.0}, orientation: {x: 0.0, y: 0.0, z: 0.0, w: 1.0}}
```

启动时会自动写入一次。需要手动调整时，点击“初始化位置”按钮
（部署界面与地图编辑界面都有，位于“车体实时信息”按钮正上方）打开对话框，
填写位置与朝向的 7 个数值后点击“保存”即写入该文件。对话框是非模态独立窗口：
可按住窗体任意空白处自由拖动，不会阻塞或移动主界面；重复点击按钮只会聚焦已有窗口。

- 对话框默认用 `/current_pose` 最近一帧预填，也可点“使用当前车辆位姿”重新取值；
- 尚未收到 `/current_pose` 时改用文件中已有的位姿预填，都没有则用默认值；
- 数值按输入原文写入，不做归一化等变换；写入范围与自动写入一致，其他配置数据原样保留；
- 保存失败（文件无法解析等）时弹窗提示，且不关闭对话框、不改动原文件。
文件不存在时按标准格式创建；文件存在但无法解析（或根节点不是映射）时只记录错误并保留原文件，
不会用位姿数据覆盖其他配置。位姿含 `nan`/`inf` 时跳过写入，不做替换计算。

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
| `A` | 逆时针旋转选中站点；开启“快速添加站点”时改为在车体位置添加站点（不再旋转） |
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

# ant_ui

叉车上位机壳程序。不直接连接 ROS master，只通过 HP-Socket TCP 端口接收协议帧，按 topic 分发到各模块标签页。

菜单栏「日志 → 日志服务器」当前只显示**日志下载**页签：由 ANT 直接作为 HTTP 客户端连接中央日志服务器（默认 `:32180`）或车端日志服务（默认 `:32181`），不经过 HP-Socket 网关，不需要 API Key/签名/回调地址。**「日志服务器」菜单按钮显/隐由 `ant_ui.json` 的 `display.log_server.show_entry` 控制（默认 `true` 显示；设为 `false` 重启即隐藏按钮）；留存配置页签显/隐由 `display.log_server.show_retention` 控制（默认 `false` 隐藏；改为 `true` 重启后恢复显示）**。传输线路提供「中央服务器 / 车端局域网 / 网线传输」三项（网线传输使用车端同一 `:32181` 接口，推荐约 30 GB 大文件）；已连接车体时自动填入车体 IP，不覆盖手工输入。30 GB 级下载采用流式写盘 + 增量 SHA-256（不二次读盘）+ 约 10 Hz 限频进度/速度/剩余时间 + 磁盘空间预检；关闭日志窗口即 `WA_DeleteOnClose` 释放定时器/网络对象，主窗口关闭时先关闭它，修复退出卡住/资源残留。入口（服务器 IP / Base URL）、完整行为、配置与测试见 [docs/日志服务器接入说明.md](docs/日志服务器接入说明.md)。

## 运行

### 1. 构建（Ubuntu，catkin 工作区）

```bash
cd ~/catkin_ws
catkin_make -DCATKIN_WHITELIST_PACKAGES="ant_ui" -j8
```

> 本工作区的 `CATKIN_WHITELIST_PACKAGES` 可能被缓存成别的包名，
> 此时 `catkin_make --pkg ant_ui` 会报「没有规则可制作目标 ant_ui/all」。
> 用上面的显式传参覆盖缓存即可。

### 2. 启动

```bash
source ~/catkin_ws/devel/setup.bash
rosrun ant_ui ant_ui
# 或
~/catkin_ws/devel/lib/ant_ui/ant_ui
```

可选参数：

| 参数 | 作用 |
|---|---|
| `--listen <端口>` | 覆盖 TCP 监听端口（地址与端口默认取 `ant_ui.json` 的 `protocol.server` 段；无配置文件时取 `QSettings`，首次为 `0.0.0.0:9201`） |
| `--data-root <目录>` | 配置/数据根目录（替代 `ros::package::getPath`），默认程序目录 |
| `--selftest [端口]` | 无界面自检：本机起监听 + 回环发一帧，验证分帧链路 |
| `--config <文件>` | 指定一份统一配置（默认在程序目录/当前目录/用户配置目录找 `ant_ui.json`） |

**配置文件（统一 `ant_ui.json`）**

程序只需要一个 `ant_ui.json`，按模块管理现场配置（随包文件带完整注释与模块分隔）：

| 模块 | 作用 | 迁移前所在文件（已停用） |
|---|---|---|
| `protocol` | 协议模式、心跳、监听端点、文件分块、每通道帧上限 | `protocol.json` |
| `display` | 全局菜单栏各项显示/隐藏（`display.menus`）、模块页签启用/命名（`display.pages`）、点云抽稀、画布底色、车体显示方式（STL/PNG 图片）、界面字体、站点/路线显示尺寸 | `display.json` |
| `teleop` | 控制车辆控制页的移动速度（`max_linear_speed_kmh`，W/S 固定发送值；内部硬上限 `hard_max_linear_speed_kmh`，默认 6.5、只能调低）与起升/倾斜默认泵速（`lift_speed_percent` / `tilt_speed_percent`，0–100） | 新增 |
| `deployment` | 部署工具页「感知配置」候选的 runtime.yaml 来源：车体兜底相对/绝对路径 `perception_profile_vehicle_path`、本机路径 `perception_profile_local_path`；感知控制台「解锁编辑」管理员密码 `perception_admin_password`（默认 `1`，本机校验）；顶栏「切换本机文件/切换车体文件」按钮显隐 `show_file_scope_switch`、顶栏「图标调整」显隐 `show_vehicle_icon_adjust`、未连接车体提示重复间隔 `connection_prompt_interval_minutes` | 新增 |
| `topics` | 网关订阅过滤（`mode: all` / `list`） | `topics.json` |
| `logging` | 日志导出：`enabled` 默认 `true`（关闭时不采集并隐藏全局「日志」入口）；`file_name_format` 默认 `log%Y%m%d-%H%M%S`，如 `log20261218-091806.zip`（strftime 占位符或 Qt 日期时间格式） | 新增 |

- 查找顺序：`--config <文件>` > 程序目录 > 当前目录 > 用户配置目录；文件支持
  `//` 行注释与 `/* */` 块注释，改完重启生效；
- 单个模块可临时用 `--protocol-config` / `--display-config` / `--topics-config`
  指定一份统一格式的部分配置（只包含对应模块即可）；`teleop`、`deployment` 与
  `logging` 段没有专用参数，随 `--config` 或自动查找的 `ant_ui.json` 一起读取；
- **旧配置文件已停用**：`protocol.json` / `display.json` / `topics.json` 不再读取，
  启动时若在配置目录里发现它们只打印一条提示；请把需要保留的值迁移到
  `ant_ui.json` 后删除旧文件；
- 完整示例见 [ant_ui.json](ant_ui.json)。

### 3. 打开地图

「部署工具」页启动默认是**车体文件**来源，不会再自动打开上次本机目录；
点左侧「导入地图」或按 Ctrl+O 时**每次都先选来源**：「车体」走车体文件浏览器
（可选车体上的 `.zip` 或旧六文件目录；未连接车体时先弹未连接提示，不继续），
「本机」再选本机 `.zip` 或旧六文件目录。地图最终只认**一个 `.zip` 压缩包**，
包内是**平铺**的六个 JSON
（`meta.json` / `nodes.json` / `edges.json` / `bindings.json` / `zones.json` / `landmarks.json`）；
读取按 basename 匹配，兼容 zip 内带子目录的写法，也兼容旧的六文件目录导入。

仓库内可直接用的样例：

```
../forklift_nav_deploy/schema/schema_v2/converted
```

窗口内可切换楼层（F1/F2…）、切换 `俯视（编辑）` / `透视（观察）`、点顶栏「定位车体」自动取景。
**未连接车体时点击「定位车体」只弹统一的「未连接车体」连接提示窗并写状态，不移动相机；
已连接且收到 `/current_pose`（画布已渲染车体）后，定位车体与导入地图/切楼层/首次显示的
自动取景优先以车体当前位置为中心（约 19 m 视野）；已连接但没有车体位姿时仍按当前楼层
站点包围盒居中适应。**
本机「打开/导入地图」与「导入点云」的文件对话框默认从 **exe 所在目录** 开始，不沿用上次
访问目录；选择结果仍写入 `QSettings` 供其他入口参考。

> 全局菜单中的「视图 → 地图视图…」入口已移除：地图编辑统一在「部署工具」页内完成。
> `--open-map <目录>` 仍可直接打开该目录（编入工具源码时进入部署工具页；回退构建时
> 打开只读地图窗口）。

若该目录（含子目录）里有 `.pcd` / `.ply`，会一并加载点云并在状态栏报告点数与加载耗时。
地图窗口按原始点数显示（顶点只在点云变化时上传一次显存，不每帧重传）。

**部署工具里「导入点云」**同样**每次都先选来源**（车体 / 本机；选车体但未连接时先弹
未连接提示、不继续），并走显示抽稀：按 `ant_ui.json` 的
`display.pointcloud_decimation`（默认 `5`，即每 5 个点保留 1 个）等步长降采样，导入后
自动把相机对准点云包围盒（每轴至少 2 m），不需要手动点「定位车体」。

> **默认只接收 `pcd转png` 生成的 PNG**：`deployment.pointcloud_image_import_format`
> 默认为 `1`（见下文「点云图导入格式开关」）。下面先说明设为 `0` 时的现有逻辑
> （PCD/PLY、常见光栅图片与坐标 JSON）；默认 `1` 下这些非 `pcd转png` 来源会被拒绝。

**图片点云图替代（本机/车体）**：同一个「导入点云」还支持常见光栅图片（PNG、JPEG、
BMP、GIF 首帧、WebP、TIFF）和同名坐标 JSON。图片没有内嵌坐标时，可像原有 PNG+JSON
一样配对 pcd2grid metadata JSON（例如 `66.png` + `66.json`；只选图片会自动读同目录同名
JSON，只选 JSON 会按 `image` 字段找图片）。JSON 使用 `origin_lower_left_xy_m` +
`resolution_m_per_pixel` 精确贴到世界坐标：645×1033 px、0.05 m/px 的图片会得到
`(-8.5, -225.2, 32.25, 51.65)` m 的图层。PNG 被规范成透明背景的 RGBA 点图
（无 alpha 时黑=障碍/白=背景，`colors` 约定优先；画布仍按点云图主题色着色），
**没有点云点数据**但会作为当前楼层的“导入”来源显示，可直接用橡皮擦编辑，保存地图时
沿用「另存编辑点云图」提示并写同名坐标 JSON，便于再次导入。本机「导入点云」可一次
多选图片，每张独立按自己的内嵌坐标或同名 JSON 定位；全部校验成功后才用这些独立
图层替换当前楼层的导入内容，任一张缺坐标、尺寸不符或没有可见像素时整批不改画布。
图片仍不能和 PCD/PLY 混批选择。图片/JSON 原文件、PCD、地图 JSON 都不修改。车体文件
浏览器「车体文件 → 导入 → 点云图…」仍一次下载一张，同样接受这些图片/JSON。
**只选图片时，图片自带世界坐标优先于自动发现的同名 JSON**（明确同时选择同名 JSON
时以该 JSON 为准）；没有任何世界坐标的图片会明确拒绝并保留当前图层，不会按视口
中心猜测位置。图片全部归当前楼层，不读取 `map_transforms.yaml` 的 `floor` 或位置变换。

**点云图导入格式开关（`deployment.pointcloud_image_import_format`）**：**默认 `1`**——
「导入点云」（本机 / 车体）与「车体文件 → 导入 → 点云图…」**只接收本程序「pcd转png」
生成的 PNG**：文件必须是 PNG，并同时内嵌 `ant_ui.world_rect_m` 与
`ant_ui.point_cloud_colors` 两个文本块（当前 `pcd转png` 的固定产物特征）。PCD/PLY、
坐标 JSON、JPEG/BMP/GIF/WebP/TIFF 等其它图片格式、普通 PNG+JSON、保存后另存的编辑
点云 PNG、导出点云 PNG 都会被拒绝并保留原图层；本机多选中只要有一张不合格就整批
拒绝。默认模式下 `pcd转png` 的 PNG 只使用内嵌坐标（同目录同名旧 JSON 不参与定位）。
车体文件浏览器的「导入 → 点云图…」同样只把 `.png` 标为可选；连接车体后的自动点云
加载仍按原逻辑查找 PCD，但同样受该格式限制（默认 `1` 时会被拒绝）。设为 `0` 恢复
上面的现有逻辑。只接受整数 `0`/`1`，缺省/非法值告警并回退 `1`；读取时实时取值，
改完配置文件重新启动生效。

**地图组「pcd转png」**：按钮在「导出地图」正下方，默认文案 `pcd转png`，图标为双箭头
首尾相接的圆形循环标识，始终可见，不要求先打开地图。点击后先选本机 `.pcd` 文件，再在保存对话框中选择 PNG 保存位置和
文件名；默认建议 PCD 同目录的 `<源文件主名>.png`，可改到任意目录并自定义名称，
未写扩展名时自动补 `.png`。随后用**完整 PCD**（不按导入显示上限做体素降采样）固定取
Z=0 为地面、只保留 `0.10 m < z ≤ 0.40 m` 的点，并在转换副本上应用同目录
`map_transforms.yaml` 的平移/旋转。过滤后的点从俯视正交方向（+X 向右、+Y 向上）
栅格化：最终 PNG **不透明**，背景是点击时的当前画布底色，点使用当前配置（含主题/
本机覆盖）解析后的点云图颜色，每个保留点 1 px、不抗锯齿。**不设点数或像素总量上限**，
不自动调大分辨率，只受进程内存与 QImage 尺寸等运行环境限制。结果写到所选路径，目标
已存在时先确认覆盖。**只写 PNG，不写 JSON**；世界矩形 `[x,y,w,h]` 以
`ant_ui.world_rect_m`、最终画布配色以 `ant_ui.point_cloud_colors` 写入 PNG，因此单独
导入仍回到调整后的世界位置，并按配色元数据精确恢复点掩码。转换在后台执行，不改当前
画布、地图、相机或已导入数据。

**导入点云后自动生成画布点图（「导出点云」入口默认显示，`deployment.show_export_image=false` 可隐藏）**：取当前楼层「导入」点云的
**未抽稀完整副本**，应用 `map_transforms.yaml` 的仅显示偏移后，用随源码编入的 pcd2grid
做**固定 Z=0 地面 + 高度带过滤**（剔除 z≤0.10 m，只保留 0.10 m<z≤0.40 m 的点），把最终**保留点**画成
**透明背景的 RGBA 点图**（每个点 1 px，同像素多点合并；点本身为白色，画布按主题着色），
再按真实世界坐标贴到画布。图片生成成功后该楼层导入点云不再绘制，但点云数据仍保留
（统计、重新生成与程序化转换仍可用）。自动出图**不写任何 PNG/JSON**，原 PCD/地图 JSON/既有图片
都不修改；只有地面或换算失败时回退显示点云，并在状态栏/操作日志给出中文原因。默认
0.05 m/px、Z=0 地面、10–40 cm 高度带；点云范围过大时自动调大分辨率（`maxCells` 与单边 ≤8192 px
双重上限），日志会说明调整值。手动「导出点云」按当前画布范围与固定米制比例导出 PNG，不再走 pcd2grid 对话框；
上述地面/高度带参数只影响导入后的自动出图。图层按楼层缓存；橡皮擦与保存后另存编辑点云 PNG 已实现
（见下），整体移动/整体复制仍为后续功能，数据模型与更新接口已预留，见
[docs/点云栅格图层与后续编辑扩展.md](docs/点云栅格图层与后续编辑扩展.md)。
透明背景只表示“该像素没有保留点”，不代表已验证可通行。pcd2grid 的上游文件与校验和见
[third_party/pcd2grid/VENDORED.md](third_party/pcd2grid/VENDORED.md)。

**地图组「导出点云」（默认显示，`deployment.show_export_image=false` 可隐藏）**：只有一个入口。
点击时**先锁定画布当前可见范围**，再让用户选择目录和文件名；文件对话框期间或之后改缩放、平移、
旋转、窗口尺寸都不会改变这次导出。

- **俯视正交（含 Alt 平面旋转）**：记录当前可见范围的中心、沿视图轴的宽高和旋转角，按固定
  **1 m = 80 输出像素**重绘。这个 80 px 与标尺主刻度目标间距共用同一常量。输出宽高 =
  可见米数 × 80 后四舍五入，只由范围决定，**不再按屏幕 DPR、2 倍物理像素、4K 长边或点云图
  原生分辨率调整**，因此同一范围在不同缩放/DPI 下得到相同尺寸和构图。保留旋转、范围内留白，
  范围外内容不进入；站点、路线、标签、点云图/点云按当前楼层和显示变换重绘，点云图仍用
  最近邻放大。站点 ID 等屏幕空间装饰按目标图 1:1 像素尺寸重排，不继承当前屏幕 DPI。
- **透视视角**没有统一 m/px，继续走原按当前相机投影的高清导出（DPR/4K/视野内点云原生分辨率
  规则不变），界面提示会说明它不套用 1 m 比例。
- **导出图默认忽略车体**：即使画布上有车体位姿/车体 PNG 图片，成图也不画车体图标、STL/方块
  箭头和中心红点；实时画布上的车体仍正常显示。现场需要保留车体时，在配置
  `deployment.export_pointcloud_include_vehicle` 设为 `true`（默认 `false`）。该配置在启动时
  读入，只影响导出图，改完重启生效。
- 不先分配整幅地图位图；“整图按标准比例渲染后裁切”用等价方式实现：只渲染记录范围内的分块。
  渲染继续用 1024×1024 分块 FBO、固定相机和 NDC 裁剪，整图文字/站点标签统一画一次；GL 在
  GUI 线程按 16 ms 时间片分段并让出事件循环，可选源分辨率更高的点云图按目标密度采样。
  PNG 由后台线程经 `QSaveFile` 原子写入，渲染阶段可取消。导出期间画布只读，期间到达的点云/
  位姿等更新排队到成图后补放。无 GL、上下文丢失、内存不足或 FBO 创建失败时直接报错，
  不回退截屏或静默降分辨率。
- 默认文件名是 `png<本地年月日_时分秒>.png`（精确到秒，例如 `png20261217_091208.png`），
  不沿用地图的 `map<时间>.zip` 前缀。可在保存对话框改自定义文件名和目录；确认路径后记住目录
  （`deployTool/lastPointCloudExportDirectory`），下次不沿用自定义文件名。缺 `.png` 后缀自动补齐。

**旧 pcd2grid「导出点云栅格图」入口与菜单项已按现场要求隐藏**（转换/对话框代码保留），导入点云后
的自动出图不受影响；`display.export_image_long_side` / `display.export_image_max_pixels` 为旧键，
当前导出不再读取。

**地图组「橡皮擦」（默认隐藏，`deployment.show_eraser=true` 才显示）**：导入点云出图后，左侧栏「地图」分组显示「橡皮擦」。
主区域点击进入/退出橡皮擦，右侧箭头打开笔刷菜单：小（半径 6 屏幕 px）/ 中（12，默认）/
大（24）、撤销上一笔（Ctrl+Z）、退出（Esc）。激活后按住左键在点图上拖动，按当前屏幕
笔刷半径连续擦除；拖动过程中用局部纹理补丁即时显示，松开后把图层 `userModified=true`
并递增 `revision`，之后点云显示变换变化不会覆盖擦除结果。橡皮擦只改内存中的 RGBA 点图，
不写 PCD/PNG/JSON，也不重新运行 pcd2grid；PCD 重新导入仍可恢复。每笔擦除保留撤销补丁，
当前楼层最多保留 20 笔，Ctrl+Z 仅在橡皮擦激活时接管，工具原有地图撤销暂时让位，退出后
恢复。没有点图、点云来源为隐藏/外部、切到无图楼层时 action 自动禁用并退出。详细契约见
[docs/点云栅格图层与后续编辑扩展.md](docs/点云栅格图层与后续编辑扩展.md) 4.1。

**保存后另存编辑点云图**：点击顶栏「保存」/Ctrl+S（含站点页 Ctrl+S）或「另存为
（Ctrl+Shift+S）」把当前地图写成一个 `.zip` 压缩包成功后，页面**先**
发布「已保存/已另存/已切换」状态，**随后**才在当前楼层有 `userModified` 点图时弹出
PNG 另存对话框；默认路径为 **exe 所在目录**、`<地图目录名>_F<楼层>_edited.png`，用户
可改到任意路径，并在同目录写同名 `.json` 记录世界矩形（可直接按 PNG+JSON 再次导入）。
只导出当前楼层最上层的编辑图层；取消或 PNG 写盘失败**不会回滚已保存的
地图**，状态栏会追加「已跳过」/失败原因。编辑图在别的楼层时当前楼层不弹窗，操作日志会
提示切回该楼层再保存。PNG 目录默认从 exe 目录开始。

> **点云偏移由 `map_transforms.yaml` 配置。** JSON v2 地图一个文件可包含多个楼层，
> 各楼层使用**各自独立的坐标帧**（样例 `load` 图三层分别位于 y≈+300 / y≈0 / y≈-197，
> 整个文件 42.5 m × 502 m）。每次导入点云（本机/车体/连接车体后的自动加载）都会重新读取
> 该配置：按点云文件名（不含扩展名）匹配 `from`，把 `translation` + `rotation`（只取平面
> yaw）作为**仅显示**偏移应用到画布；配置里的 `floor` 决定点云归属楼层。**PCD 文件与地图
> JSON 全程不写**，原始点云仍在内存中保留。详见下文「点云偏移与多楼层」。
画布**不画网格**，底色默认白色且可配：`"display": {"canvas_background": "#ffffff"}`
（支持 `#RRGGBB` / `#AARRGGBB` / 颜色名，默认白底 `#ffffff`）。

`display` 模块还可配置模块页签启用/命名、窗口标题、字体、界面配色、图标、地图显示尺寸、站点标签颜色与点云颜色（长度=米，字号=磅，图标=px；直接改文件后重启生效；界面字体/界面配色/画布配色/站点名颜色可在设置窗口保存后立即生效；点云颜色既可在本文件设置、也可在设置窗口改，后者立即生效）：

| 键 | 默认 | 说明 |
|---|---|---|
| `window_title` | `部署工具 v2.3.0` | 主窗口**自绘标题栏/任务栏**文字；空/缺省回退默认，改完重启生效（生效的是 **exe 同目录**那份 `ant_ui.json`） |
| `pages` | 五页都启用、默认页名 | 模块页签的**启用与命名**：`deployment` / `calibration` / `tool1` / `tool2` / `perception` 各自的 `visible` / `title`，见下表；改完重启生效 |
| `font_family` | 空（系统字体） | 所有**界面**控件（含列表/表格/日志内容条目）的字体；空则不改，多个候选取第一个；可在「设置 → 主题 → 界面字体」修改 |
| `font_size` | `0` | 所有**界面**控件的字号（磅）；`0` 表示保留各控件原字号层级；非 0 时统一为该字号；可在「设置 → 主题 → 界面字体」修改。左侧工具栏按钮例外：由 `sidebar_text_size` 独立控制，不受本项覆盖 |
| `icon_size` | `36` | 部署工具页**左侧分组动作栏**按钮的图标边长（px，8–64）；缺省/`0`/非法回退默认；仅在配置文件中调整，改完重启生效 |
| `toolbar_icon_size` | `44` | 部署工具页**顶栏** action 的图标边长（px，8–64）；与左侧图标互相独立；仅在配置文件中调整，改完重启生效 |
| `toolbar_height` | `0` | 顶栏高度下限（px，0=随内容，或 64–240）；图标和文字需要更大空间时自动增高；仅在配置文件中调整，改完重启生效 |
| `toolbar_text_size` / `sidebar_text_size` | `12` | 顶部/左侧 action 按钮显示文字的字号（px，8–32）。左侧按钮字号由独立配置控制，即使全局 `font_size` 非 0 也按 `sidebar_text_size` 生效；仅在配置文件中调整，改完重启生效 |
| `sidebar_width` | `80` | 左侧分组动作栏宽度（px），默认 80，正整数不设上限；宽度固定、页面内没有拖动条，设置窗口也不提供该项，仅可在配置文件中调整。`0`/缺省/非法回退 80；改完重启生效。侧栏按钮文字按宽度自动换行（显示不全就换行、不省略），折行后按钮自动增高；侧栏变宽后自动回到单行 |
| `tooltip_font_size` | `0` | action 悬停提示字号（px，0=跟随应用界面字体，或 8–32）；仅在配置文件中调整，改完重启生效 |
| `property_tab_height` / `property_tab_min_width` / `property_tab_text_size` | `0` / `0` / `12` | 右侧页签栏高度（0=自动或 24–72）、单个页签最小宽度（0=自动或 40–300）、页签文字（8–32 px）；仅在配置文件中调整，改完重启生效 |
| `station_route_panel_width` | `280` | 右侧属性工具栏宽度（px，280–640），默认贴最小宽度；页面内仍可拖动；仅在配置文件中调整，改完重启生效 |
| `route_list_height` | `90` | 右侧路线页「路线列表」高度（px，40–300）；默认 90（原 180 的一半），不写/非法/越界回退 90；改完重启生效 |
| `door_box_size_m` / `elevator_box_size_m` | `1.2` | 门控/梯控方框显示边长（米）；缺省/非法回退 `connect_box_size_m`，单点门控/梯控按此尺寸显示。同一 code 下只有动作里双向互相引用的一对端点会合并为一个覆盖两点的框；未形成双向配对的端点各自显示本地框，不能仅因复用 code 就跨站合并。门控/梯控文字在画布上固定隐藏 |
| `charge_box_size_m` / `stop_box_size_m` | `1` | 充电点/停止点方框显示边长（米）；默认 `1` = 1m 正方形（不透明度见下一行）；`0`=沿用原有尺寸（同站点有 STOCK 库位几何时用其长宽，否则用 `connect_box_size_m`）；`>0`=强制为指定边长的正方形，朝向不变。缺省/负值/非法回退默认 `1`，`0` 或小于 0.05 的非负值按 `0` 处理；改完重启生效 |
| `charge_box_alpha` / `stop_box_alpha` | `0.5` | 充电点/停止点方框不透明度（0.05–1.0）；默认半透明 `0.5`，两类独立配置；配置文件里存在该键时优先用配置值，缺键才用默认 `0.5`；改完重启生效 |
| `connect_box_alpha` | `1.0` | 普通对接点方框不透明度（0.05–1.0）；默认不透明，改完重启生效 |
| `door_box_alpha` / `elevator_box_alpha` | `0.5` | 门控/梯控方框不透明度（0.05–1.0）；默认半透明 `0.5`（不再回退 `connect_box_alpha`），配置文件里存在该键时优先用配置值，可独立调整，改完重启生效 |
| `theme_top_bar_bg` / `theme_top_bar_fg` | `#ffffff` / `#35475a` | 顶部系统栏（主窗口自绘标题栏、菜单栏及「部署工具 / 调试台」模块页签栏）背景/前景；标题栏文字/按钮与页签栏右侧空白区、页签按钮底色统一取该背景和前景色 |
| `theme_tool_menu_bar_bg` / `theme_tool_action_bar_fg` | `#2e3235` / `#cfd7df` | 部署工具页顶部工具栏背景（`deployToolMenuBar` 容器与内部 `deployToolActionBar` 统一使用）/按钮文字及着色图标；旧 `theme_tool_action_bar_bg` 已并入本键 |
| `theme_station_route_bg` / `theme_station_route_fg` | `#2b2f33` / `#ffffff` | 站点/路线页（右侧属性页签及站点页、路线页）背景/前景 |
| `theme_tool_sidebar_bg` / `theme_tool_sidebar_fg` | `#262a2d` / `#d6dde4` | 画布左侧工具组子栏目背景、文字及着色图标 |
| `theme_status_bar_bg` / `theme_status_bar_fg` | `#ffffff` / `#526274` | 底部状态栏背景/前景 |
| `theme_accent` | `#4a90d9` | 六个区域共用的选中/悬停强调色；边框、悬停、选中底、禁用文字等由这些颜色派生 |
| `style` | `0` | 界面风格：`0` = 原有 `theme_*` 配色保持不变（默认）；`1` = 风格 1：顶部系统栏（页签切换/菜单栏/标题栏）背景 `#1c2431`、工具栏 `#343841`、画布左侧各工具组 `#181f29`、右侧站点/路线/控制车体页 `#242c39`、底部状态栏 `#27313b`，站点页「站点操作」「属性操作」按钮可点击 `#1F8996`、不可点击 `#24505E`、可点击态鼠标悬停 `#DBA45B`（原前景色对比不足时自动取可读色，不改写 `theme_*` 配置值）。仅支持 0/1，缺省/非法回退 0；改完重启生效 |

| `vehicle_display_mode` | `png` | 车体显示方式：`stl` = 用「车体文件 → 导入 → 模型…」的 STL 模型；`png` = 用 `vehicle_image` 的图片贴地显示（随 `/current_pose` 平移/旋转，叉子朝车头）。缺省/未知值按 `png`；图片读不到时告警并回退 STL/方块+箭头；改完重启生效 |
| `vehicle_image` | `:/agv-6.png` | `png` 模式图片：默认是编进 exe 的 `resources/agv-6.png`；也可写绝对路径或相对程序目录的路径；留空 = 内置图片 |
| `vehicle_image_length_m` | `2.0` | `png` 模式图片沿车头方向的世界长度（米，0.2–20）；宽度按图片宽高比自动计算；不写/非法回退 2.0 |
| `vehicle_center_dot_size` | `8` | 车体中心（base_link 原点）半透明红点的直径（逻辑像素，0–40）；`0` = 不显示；不写/非法回退 8。屏幕固定大小，不随地图缩放变化；改完重启生效 |
| `pointcloud_color_mode` / `pointcloud_color` / `pointcloud_color_low` / `pointcloud_color_high` | `single` / `#55aaff` / — / — | 点云颜色：`single` = 单色（用 `pointcloud_color`）、`gradient` = 按高度渐变（用 `_low` / `_high`，两色都有效才生效）、`auto` = 跟随画布底色；颜色支持 `#RRGGBB` / `#AARRGGBB` / 颜色名，非法模式/颜色回退默认单色 `#55aaff`。本机 QSettings 覆盖值（`param/pointcloud_color*`）优先于本文件，且只在设置里真的改动点云颜色时才写入；改完重启生效 |
| `station_size` | `0.12` | 站点球直径 |
| `line_width` | `0.024` | 路线线宽；不写则自动取 `0.20 × station_size` |
| `selection_size` | 自动 `2.5 × station_size` | 选中站点红色高亮球直径（米）；不写或 `<= 0` 时自动跟随站点大小 |
| `label_text_height` | `0.35` | 站点标签文字高度（默认不显示库位名/编号；`show_stock_label=true` 时库位站点为 `ID(库位名称)`；普通站点为 `ID(名称)`/`ID`；任何缩放下都显示，最小 10 px） |
| `label_color` | `#9f28a9` | 站点标签文字颜色（含 ID 与括号内名称）；支持 `#RRGGBB` / `#AARRGGBB` / 颜色名，非法值告警并回退默认。可在「设置 → 主题 → 地图画布 → 站点名颜色」修改，保存后立即生效；本机覆盖值 `param/label_color` 优先于本文件，直接改本文件需重启 |
| `show_stock_label` | `false` | 画布是否显示库位名称/编号：`false`（默认）**不显示**——库位站点的标签只显示站点 ID，库位框上方也不画库位名；`true` = 站点标签为 `ID(库位名称)`、库位框上方显示库位名（旧行为）。改完重启生效 |

> `display.theme_*` 只影响上述六块界面区域（主窗口自绘标题栏参与；仍带原生系统
> 标题栏的其他窗口不参与，无法用 Qt 样式表着色）；颜色支持 `#RRGGBB` / `#AARRGGBB` /
> 颜色名，缺省或非法值回退内置默认值。也可在
> 「设置 → 主题 → 界面配色」修改并保存，立即应用到当前界面；直接改配置文件后仍需重启。
> `display.style=1` 是叠加在 `display.theme_*` 之上的配色预设：只覆盖上表所列区域背景与
> 站点页两组操作按钮颜色，其余仍取 `theme_*` 设置；`style=0`（默认）完全沿用原设置。

> 充电点 / 停止点 / 门控 / 梯控四类方框不透明度内置默认 `0.5`（半透明）；普通对接点
> `connect_box_alpha` 仍默认 `1.0`。上表只是缺省值：`ant_ui.json` 的 display 段里
> 存在 `charge_box_alpha` / `stop_box_alpha` / `door_box_alpha` / `elevator_box_alpha`
> 时优先按配置文件的值，缺键才回退默认；设置窗口保存其它显示项（界面配色/字体）
> 只定点改写对应键，不会把这几项改回默认值。旧全局键 `attribute_box_alpha` 已废弃
> 且不再读取；属性点方框透明度按类型分别由 `charge_box_alpha` / `stop_box_alpha` /
> `connect_box_alpha` / `door_box_alpha` / `elevator_box_alpha` 控制，避免一个全局值
> 同时压暗所有类型，便于后续扩展。

> **车体显示方式**（`vehicle_display_mode`）：默认 `png`，用内置 `resources/agv-6.png`
> （qrc `:/agv-6.png`，480×270 透明底）贴地显示。图片显示前先把内置图旋转 180°
> （叉子朝车头），宽度映射为 `vehicle_image_length_m` 米、高度按宽高比；透视视角下
> 按该点局部投影做仿射近似。**内置图的默认锚点是显示图中两叉臂黑色标记的中点**
> （归一化约 `(0.8, 0.5)`），该点对齐 `/current_pose` / base_link，而不是图片中心；
> 自定义图片仍以图片中心为默认锚点。改 `stl` 则恢复「导入的 STL 模型」；STL 只在
> `stl` 模式绘制（导入/记忆仍保留，切换后重启生效）。**STL 的默认 base_link 锚点
> 优先取两叉臂轮组的中点**：`loadStlFile()` 识别独立、接地、三轴跨度接近的小型
> 轮状部件（如 `叉车01.STL` 的 4 只叉臂轮，轮组中点约为模型坐标 `(0, 11.62) mm`），
> 以该点对齐车体位姿，底面仍贴 z=0；识别不到轮组的模型回退到包围盒中心。
> 图片缺失/损坏时只告警，
> `GlMapView::vehicleImageError()` 给出中文原因，并回退 STL 或「方块+箭头」。
>
> **图标调整**（`deployment.show_vehicle_icon_adjust`，默认 `false` 隐藏按钮；设 `true` 显示）：
> 顶栏「保存」右侧的「图标调整」打开当前会话内的微调面板：每次旋转
> 5°、沿车体前后左右每次移动 0.05 m，旋转围绕锚点，方向以车头为基准；“重置”回到
> 默认锚点并清零旋转/偏移。只影响 PNG 图标的显示，不移动 base_link 红点、不改地图
> 或车体文件，重启后恢复默认值。

> **base_link 中心预览点**：位姿有效时（`/current_pose`，无实时位姿时用
> `ndt_init_pose.yaml` 的启动位姿），画布在车体中心 = base_link 原点叠加一个
> **半透明红色圆点**（纯红 `#ff0000`、α=140/255 ≈ 55%、抗锯齿实心圆无描边）。
> 直径由 `display.vehicle_center_dot_size` 配置（逻辑像素，默认 **8**，允许 0–40，
> `0` = 不显示，不写/非法回退 8 并告警）；**屏幕固定大小**，不随地图缩放变化，
> 随系统 DPI 缩放。PNG 图片、STL 模型、回退的「方块+箭头」三种显示都画；
> 无位姿不画，中心超出视口时跳过。点画在车体图形**之上**、站点标签与框选矩形
> **之下**。它只是显示参考，不写地图/点云/位姿数据，也不参与拾取、框选、选中与保存；
> 改配置后重启生效。透明度仍是代码常量 `kVehicleCenterDotAlpha`。

`pages` 的 5 个 key 固定对应 5 个模块页签（`deployment` 部署工具、`calibration`
标定工具、`tool1` 工具1、`tool2` 工具2、`perception` 感知控制台），每项支持：

| 键 | 默认 | 说明 |
|---|---|---|
| `pages.<key>.visible` | `true` | 是否启用该页；`false` 时页签和「窗口」菜单都不出现，页面对象、该页专属的协议帧投递、点云/位姿处理、定时器与 worker 都不启动（工具1 调试台启用时仍会记录原始帧）。所有模块页都设 `false` 时强制启用 `deployment` 页并告警 |
| `pages.<key>.title` | 内置默认页名 | 页签与「窗口」菜单名称；空串/纯空白/非字符串回退默认。命名不影响 topic 前缀路由；状态栏版本号按页面身份显示（部署工具改名后仍是 `v2.3.0`） |

```json
"display": {
  "pages": {
    "tool1": { "visible": true, "title": "协议调试台" },
    "tool2": { "visible": false },
    "perception": { "visible": true, "title": "感知控制台" }
  }
}
```

> **感知控制台显示开关**：`ant_ui.json` 的 `display.pages.perception` 控制感知控制台页签。
> `"visible": true` 显示，`"visible": false` 禁用（不是仅隐藏页签：`PerceptionPage`、
> `PerceptionController`、场景/定时器和本地训练都不创建，`FrameDispatcher` 不转发
> `op=subscribe` 的控制帧，也不解析通道 3 的感知点云）；`title` 可改页签与「窗口」菜单的
> 名称，缺省为「感知控制台」。该页需要车体网关在 pong 的 `capabilities` 中声明
> `perception-console`，页内协议见 [docs/感知控制台适配协议.md](docs/感知控制台适配协议.md)。
> 改完重启生效；`ant_ui.json` 模板及随包配置已带 `perception` 项。

**感知控制台套件库读取 `perception/profiles`**：进入「离线训练」后，左侧套件库列出
所选文件位置 `perception/profiles/` 下每个含 `profile.yaml` 的套件目录。**列表项名称就是
`profiles/` 下的目录名**（`display_name` 放在第二行并回填「概览 → 名称」）。目录内规范 YAML
为 `profile.yaml`、`forklift_perception_filter.yaml`、`forklift_3d_protection.yaml`、
`op_trajectory_evaluator_v2.yaml`；工况套件可以只含其中部分（如雨天/雪天只有 filtering，
自转/卸货/取货接近只有 protection），缺席的组件不伪造，路线文件缺席时路线显示关闭。
属性栏的概览/雷达/防护/路线控件从这些实际存在的 YAML 字段回填并可编辑，保存时只写回
属性栏涉及字段及现有组件文件，未建模的 YAML 字段保留。另存新套件写到
`profiles/<profile_id>_v<version>/`（版本从 1 开始）；删除会删除整个套件目录。
文件位置仍在进入离线训练、刷新套件库、保存、另存为、删除时由用户在「车体文件 / 本机文件」
中选择，首次默认本机并在本次运行内沿用上次选择（取消不切换来源）；选车体但未连接时先提示
未连接、不继续。车体根与配置包同源（默认 `fs_root/workspace/config/perception`，pong /
`ant_ui.json` 路径优先）。**本机套件库读取最近成功导入配置包的目标目录**（QSettings
`perception/lastLocalImportedDirectory`，升级时回退旧的 `perception/lastLocalBundleDirectory`；
都没有时才取本机 perception 目录）。本机/车体配置包导入成功后立即刷新套件库并切到导入
目标，训练草稿干净时自动载入导入包首个/同 id 套件回填属性栏（有未保存修改则仅刷新列表）。
左侧「套件文件位置」实时显示当前
`profiles` 目录；离线训练按钮的保存套件只写套件文件，不改运行配置。
运行「编辑套件」仍通过感知专用 RPC 读取/保存车端运行套件；在其中点保存、另存为或删除时
同样先选位置，选本机只写同 ID 的训练副本，不改运行草稿、不提交或删除车端运行配置。
完整字段映射与保存语义见 [docs/感知控制台套件库.md](docs/感知控制台套件库.md)。

**感知配置目录配置包导入/导出（ZIP 或文件夹）**：页头「导入配置包」「导出配置包」管理整个
感知配置目录。每次操作由用户选择来源/目标是「车体文件」还是「本机文件」，选择框默认选中
「车体文件」；默认车体请求目录为 `fs_root/workspace/config/perception`（若 pong 的
`perception_config.path` 或 `deployment.perception_profile_vehicle_path` 指向 `runtime.yaml`，
则取其父目录）。选「车体文件」后会打开车体文件窗口：导入时在车体上选择 `.zip` 压缩包或
配置文件夹（进入某个文件夹且未选中条目时可直接导入当前文件夹），
导出时选择车体目录并输入文件名后直接写入车体（走 `RemoteVehicleFs` 文件服务）。
选「本机文件」后，**不再先弹目录选择框**。本机当前感知配置目录 = 本机套件库正在使用的
位置（最近成功导入/采用的本机目标目录；没有时为 `deployment.perception_profile_local_path`
对应的 perception 目录 / 默认目录）。导出只选本机 ZIP 保存位置。导入选中**文件夹**时
只读取、校验该文件夹（或其 `perception` 子目录），不弹确认框，不复制、不替换、不改写
文件，直接把它设为当前本机感知配置目录并刷新套件库；不涉及默认 `~/work/...` 路径。
导入 **ZIP** 时，后台把压缩包里的 perception 配置解压到压缩包同级的 `perception`
目录（如 `D:\cfg\perception.zip` → `D:\cfg\perception`；已存在则原地覆盖同名文件并
清掉包内没有的旧文件/目录，不重命名旧目录），随后直接采用该文件夹为当前本机感知配置
目录并刷新套件库；不弹确认框或目录选择框，也不涉及默认 `~/work/...` 路径。
导出把该目录（含 `profiles/`、`templates/`、`calibration/` 等子目录和空目录）完整打成 zip
并保存到所选位置；该目录也可以是包含 `perception/` 的父目录（如解压配置包的桌面或
`workspace/config`），此时只自动定位并打包其中整个 `perception` 目录（没有同名子目录时接受
唯一含 `runtime.yaml` 的子目录），同级其它文件不会进入 zip；车体导入（ZIP 或文件夹）
先完整校验来源（根目录须有 `runtime.yaml`，也接受整体位于单一 `perception/` 下的包或
只含 `perception/` 的父文件夹；拒绝越界/重复/符号链接和超限归档），再在目标同级
staging 解包并通过 rename 整目录换入；失败保留原目录、原样回滚，配置包有而旧目录没有
的旧文件会被清掉。车体选择文件夹来源会先完整读入并打成内存 ZIP，再走同一替换/回滚
流程。本机 ZIP 导入完整校验后，直接把 perception 内容原地解压到压缩包同级
`perception` 目录（覆盖/清理旧条目，不做目录 rename）；本机选择文件夹来源只读校验
直接采用，不改写文件、不做替换/回滚。
路径名含「复件」的 Windows 副本文件/目录在导入和导出时都会被忽略。该功能只管理文件，
不调用 `apply_config`/`save_suite`，不修改运行草稿/基线；导入后需重启或重新加载感知程序。
详见 [docs/感知控制台配置包.md](docs/感知控制台配置包.md)。

> `visible=false` 是**禁用页面**，不是仅隐藏页签：该页不会创建，页面专属的
> 协议帧不再投递给该页，调试记录、点云/位姿处理、定时器与 worker 都不会运行
> （工具1 调试台启用时仍会记录原始帧，供协议排查）；`topics` 为 `mode=list`
> 时，该页专属的订阅规则（`/calib/*`、`/tool1/*`、`/tool2/*`、`/chassis/*`、
> `/nav/*`、`/map/*`、`/current_pose`、`/ant_ui/pointcloud`）也不再下发。
> `/signal_controller/*` 等主窗口全局话题、连接/心跳和车体文件浏览器不受影响。
> 改页面开关后需重启程序。

`deployment` 段（部署工具页）还可配置顶栏文件来源按钮与未连接车体提示（改完重启生效）：

| 键 | 默认 | 说明 |
|---|---|---|
| `show_file_scope_switch` | `false` | 顶栏「切换本机文件 / 切换车体文件」按钮是否显示：`false`（默认）隐藏，顶栏仍可使用「保存」（文件的读写位置改为每次导入/保存时询问）；`true` 显示旧按钮，兼容旧的切换来源操作。文件来源默认仍是「车体文件」，隐藏按钮不影响默认保存位置与导入默认项；接受 `true`/`false`、`1`/`0`、`on`/`off`、`yes`/`no`，非法值告警并按 `false` 处理 |
| `show_eraser` | `false` | 左侧「地图」分组「橡皮擦」按钮是否显示：`false`（默认）隐藏（功能/菜单/撤销代码保留，当前楼层有点图时也不显示入口）；`true` 显示。接受 `true`/`false`、`1`/`0`、`on`/`off`、`yes`/`no`，非法值告警并按 `false` 处理 |
| `show_vehicle_icon_adjust` | `false` | 顶栏「保存」右侧「图标调整」按钮是否显示：`false`（默认）隐藏按钮，车体 PNG 图标仍按默认锚点显示，只是不提供旋转/四向移动面板；`true` 显示。接受 `true`/`false`、`1`/`0`、`on`/`off`、`yes`/`no`，非法值告警并按 `false` 处理。改完重启生效 |
| `show_export_image` | `true` | 左侧「地图」分组「导出图片/导出点云」按钮是否显示：`true`（默认）显示，点击先锁定当前画布范围再选目录/文件名；俯视（含平面旋转）按 1 m = 80 px 固定比例出图，尺寸只由范围决定，默认名 `png<时间>.png`；透视沿用当前相机投影；见上文「地图组『导出点云』」。`false` 隐藏手动导出入口（导入点云后的自动出图不受影响）。旧 pcd2grid「导出点云栅格图」入口已隐藏，不随本开关恢复。接受 `true`/`false`、`1`/`0`、`on`/`off`、`yes`/`no`，非法值告警并按 `true` 处理 |
| `export_pointcloud_include_vehicle` | `false` | 导出点云 PNG 时是否绘制车体：`false`（默认）忽略车体——即使当前画布有车体位姿/PNG 图片，导出图也不出现车体图标、STL/方块箭头或中心红点，实时画布不受影响；`true` 保留画布上的车体显示。接受 `true`/`false`、`1`/`0`、`on`/`off`、`yes`/`no`，非法值告警并按 `false` 处理；改完重启生效 |
| `pointcloud_image_import_format` | `1` | 点云图导入格式：`1`（默认）= 只接收由 `pcd转png` 生成的 PNG（必须同时内嵌 `ant_ui.world_rect_m` 与 `ant_ui.point_cloud_colors`）；`0` = 现有逻辑（PCD/PLY、常见光栅图片和坐标 JSON）。`1` 下 PCD/PLY、坐标 JSON、其他图片格式、普通 PNG+JSON、编辑点云另存 PNG、导出点云 PNG 均拒绝并保留原图层；本机多选任一张不合格则整批不改画布；车体文件浏览器只允许 `.png`，车体自动加载 PCD 同样被拒绝。只接受整数 `0`/`1`，缺省/非法值告警并回退 `1`；改完重启生效 |
| `button_import_map` / `button_export_map` / `button_import_pcd` / `button_export_pointcloud` | `导入地图` / `导出地图` / `导入点云` / `导出点云` | 左侧「地图」分组按钮的文案，改配置文件即可改名（空串/缺键回退内置默认）；同组还有 `button_eraser`（默认 `橡皮擦`）。只影响部署工具页内按钮，不改工具独立界面；改完重启生效 |
| `button_pcd_to_png` | `pcd转png` | 「导出地图」下方「pcd转png」按钮的文案；空串/缺键回退 `pcd转png`。只改名称，不改转换规则；保存位置与文件名由用户每次选择；见上文「pcd转png」 |
| `connection_prompt_interval_minutes` | `2` | 未连接车体提示窗的重复间隔（整数 1–1440，单位分钟，默认 2）：启动时未连接，约 0.8 s 后首次提示；断开连接立即提示；之后按该间隔重复。点「关闭弹窗」只关闭当前窗口，间隔后继续提示；点「我已知晓，开启离线连接」后本次运行不再自动提示（不写配置、不持久化），直到成功连接后再次断开才恢复；非法/越界告警并回退 2 |
| `perception_admin_password` | `"1"` | 感知控制台「解锁编辑」的管理员密码。由 ANT 从本机 `ant_ui.json` 读取并在本地比对，通过后才申请网关临时编辑令牌；缺省/空串回退默认 `"1"`，填写字符串（如 `"1234"`）即可修改；改完重启 `ant_ui` 生效。车端不再读取/处理 `perception_admin_password` ROS 参数，网关只校验车辆新鲜空闲与编辑令牌，不校验密码 |

`ant_ui.json` 支持 `//` 行注释和 `/* ... */` 块注释（解析前自动剥离，字符串里的
`//` 不会被误删）；显示模块的完整键位说明见 [ant_ui.json](ant_ui.json) 的
`display` 段。启动时也可用 `--display-config <文件>` 指向另一份显示配置。

> 现场改显示配置时注意：程序按 `--display-config` → `--config` → 程序目录（exe 同目录）
> → 当前目录 → 用户配置目录的顺序查找 `ant_ui.json`，**发布包运行时生效的是 exe 旁边那份**，
> 改仓库里的模板不会影响已部署程序。从 cmd 启动时日志会打印实际使用的文件
> （`显示配置：<路径>`）；主窗口标题只在启动时设置一次，改完必须重启程序。

字体在控件 `Polish/Show/StyleChange` 时统一应用，并剥离样式表里的
`font-size`/`font-family` 声明；日志 HTML 也移除了内联字体，所以列表、表格、
日志等内容条目会和菜单/面板保持一致。`font_size` 非 0 时所有界面控件统一为该字号，
`font_size: 0` 则只替换字体族、保留原有字号层级。例外：左侧工具栏按钮由
`display.sidebar_text_size` 单独控制，声明为保留作者字号的区域，不受全局 `font_size` 覆盖。

「设置 → 主题 → 界面字体」提供同样的字体族下拉与字号数字框，并显示保存目标路径。
保存时把这两项写回 `ant_ui.json` 的 `display` 段：只替换这两个值的文本，保留注释、
键顺序、其他 display 键与 protocol/teleop/topics 段；文件不存在时新建，没有 `display`
段时插入。字体未改动时不会写文件；写入失败会弹框提示且不破坏原文件。
保存成功后主窗口立即调用 `FontSettings::reload()`，把新字体应用到当前已存在的
所有控件（无需重启）；直接手改 `ant_ui.json` 仍需重启。控件首次被应用字体时会在
动态属性里记录自己的原字体/原样式表，取消字体配置（留空 / 字号 0）时据此还原：
显式设过字体的控件恢复原 `QFont`，继承字体的控件清除显式字体后重新继承父控件。

字体设置**只作用于 Qt 界面控件**：地图画布上的站点名和标尺刻度固定使用应用配置
之前的系统基础字体（标尺字号也固定），不会被 `font_family`/`font_size` 改变；
地图标签大小仍由 `label_text_height` 控制，但缩小到字高不足 10 px 时按 10 px 绘制，
不会因缩放或窗口调整而隐藏。

站点标签颜色由 `display.label_color` 控制（默认 `#9f28a9`，作用于站点标签文字：ID 与
可选的括号内名称；括号内的库位名/编号默认不显示，见 `display.show_stock_label`）：
「设置 → 主题 → 地图画布 → 站点名颜色」保存后写本机覆盖值 `param/label_color` 并立即
重发画布 Marker，不重启即可看到新颜色；直接改 `ant_ui.json` 则该值需重启生效。
它与界面字体互不影响，也不会写地图 JSON。

**字体设置的作用范围（不会「影响其他」）**

- 只作用于**本进程内本项目的 Qt 控件**（含列表/表格/日志等内容条目）；
- `FontSettings::install()` 本身**不写**注册表、系统级 `QSettings`、环境变量、字体库，
  也不主动改任何配置文件；只有设置窗口「主题 → 界面字体」点保存时，才把
  `display.font_family` / `display.font_size` 点名写回 `ant_ui.json`（保留注释），
  并清掉旧的 `QSettings param/font_family|font_size` 覆盖，保证配置文件值生效；
- `QSettings` 只用 `ANT` / `ANT UI` 这一对名字；字体键启动时只读；
- 未设置 `organizationName`/`applicationName` 时**不读写** `QSettings`——否则会落到
  与其他 Qt 程序共享的默认位置（`ConfigStore::install()` 里有防呆并打一条警告）；
- 唯一被改变的全局量是本进程的 Qt application font（进程即本程序，不会传给别的程序）；
- 地图画布/标尺用的基础字体只在**首次**安装时捕获，重复安装/运行时 `reload()`
  不会把"已配置的字体"当成基础字体；取消配置时 application font 也回到该基础字体；
- 主题页保存后**无条件刷新一次画布**：主窗口调用 `view::refreshAllCanvasPalettes()`
  （内部对每个已创建的 `GlMapView` 执行 `reloadCanvasPalette()` + `update()`），
  字体走 `FontSettings::reload()`，两者互不依赖，也不写任何新的共享位置；
  刷新不依赖“颜色差异”判断，只改启动页/网络/监听时保存也会重绘一次。
- 画布清屏色在 `paintGL()` 中**每帧**按 `palette_.background` 设置（`initializeGL()`
  只设初始值）；只重载调色板而不同步 `glClearColor` 会导致“状态栏说已生效、屏幕
  底色却不变”，务必保持每帧设置。

对应回归测试：`ant_ui_font_scope_test`（CMake/GTest）与
`test/qmake/font_scope_smoke`（不依赖 GTest，可单独跑）；地图画布/点云的运行期重载
（含“保存后刷新全部已创建视图”“无颜色变化也刷新”“无画布返回 0”）见
`test/gui/map_view_smoke_test.cpp` 与 `test/qmake/theme_live_smoke`；
真实帧缓冲换色见 `test/qmake/theme_gl_palette_smoke`（需要桌面/GL，无桌面时自动 SKIP）。
点云导出由 `test/qmake/viewport_export_smoke` 覆盖：真实 GlMapView 在 30° 平面旋转下按
1 m = 80 px 导出（40×30 m → 3200×2400 px），验证冻结范围后改实时相机不影响成图、站点投影
位置、点云图/标签绘制、画布外裁剪、车体默认忽略/配置开启后保留、透视回退、PNG 后台原子写盘、取消和场景快照排队；
运行需要桌面/GL，环境不支持时打印 SKIP。
线条抗锯齿（屏幕帧缓冲、视野导出瓦片、旧视口快照）由 `test/qmake/canvas_antialias_smoke`
覆盖：读真实像素确认斜线边缘有 4× MSAA 灰阶；同样需要桌面/GL，offscreen 会自动 SKIP。

图标大小同样只作用于部署工具页的界面：`icon_size` 调左侧分组动作栏（默认 36px），
`toolbar_icon_size` 调顶栏分组入口、「切换本机文件 / 切换车体文件」（默认隐藏，见 `deployment.show_file_scope_switch`）、「控制车辆」「定位车体」与「保存」（默认 44px），两者互不影响。
高度、按钮/提示文字、右侧页签尺寸与右侧工具栏宽度统一在 `ant_ui.json` 的 `display` 段配置，设置窗口不提供这些项，修改后重启生效。
侧栏按钮高度会跟随图标放大（`max(64, 图标 + 40)`），文字不会被挤掉；取值限
8–64 px，`0`、缺省或非法值都回退默认并在日志里告警，改完重启生效。文字放不下时
按内容区宽度自动折行（`heightForWidth`），按钮高度随行数增大，不出现省略号。

### 4. 单元测试

```bash
cd ~/catkin_ws/build && ctest -R ant_ui --output-on-failure
```

| 测试 | 覆盖 |
|---|---|
| `ant_ui_protocol_test` | 20 | 协议分帧、路由、`content.mode=file` |
| `ant_ui_view_test` | 48 | 相机坐标换算（含 Alt+左键平面旋转的换算/平移/取景/矩阵一致性）、Marker 增量语义、米制标尺（旋转/透视边缘刻度、90° 比例尺回退）、**点云导出固定 1 m=80 px 尺寸与目标相机**（无 GL，可无显示器） |
| `ant_ui_point_cloud_test` | 25 | PCD/PLY 解析（含 `binary_compressed` 的 LZF 解压与字段优先布局）、抽稀、体素降采样、高度过滤；**点云按楼层挑选/合并**（本层命中、回退全部楼层、空点云、顺序与点数）；**坐标系匹配**（XY 包围盒、包围盒最近距离、当前层/最近层/歧义/本层无站点）；**显示变换**（平移、绕坐标原点旋转、dz、z/intensity 保留、identity） |
| `ant_ui_point_cloud_grid_test` | 10 | 点云栅格导出（pcd2grid）：固定地面去地面、XY 栅格像素位置/灰度、PNG+同名 JSON 写盘、只有地面/空点云/超尺寸的错误分支；**世界矩形换算**、**按 maxCells/单边上限自适应分辨率**、**maxCells=0 不限制像素数**、**透明背景 RGBA 点图（只画最终保留点、背景 alpha=0）**、**自动出图固定 Z=0 的 0.10–0.40 m 高度带** |
| `ant_ui_config_test` | 49 | 配置替代 rosparam、原子写、冲突检测、备份、窗口标题、模块页启用/命名（`display.pages`，含非法值回退与全部禁用兜底）；**全局菜单栏显隐**（`display.menus` 默认值/布尔与字符串写法/非法值回退/全部隐藏）；**teleop 段**（移动速度上限、内部硬上限、起升/倾斜泵速、只含 teleop 的统一配置、缺段报错、默认值、install 自动加载）；**deployment 段**（感知配置模板两条路径、只含 deployment 的统一配置自动查找、缺段报错、install 自动加载）；**字体配置写回**（读取/默认值/非法值回退、保留注释与其他段、缺键插入、缺 display 段插入、新建文件、非法 JSON 拒绝覆盖、保存路径优先级） |
| `ant_ui_font_scope_test` | 6 | **字体配置作用域**：不写 QSettings/不改环境变量/不改字体库；只改本进程 application font；重复安装不污染基础字体；未设应用身份时不碰共享设置位置；标记为作者字号区域的控件及后代保留样式表字号 |
| `ant_ui_tool_portable_test` | 7 | 工具业务层：TXT→JSON、Marker 生成→视图、Publisher→Sink |
| `ant_ui_zip_test` | 11 | 地图 zip 归档（`storage/zip_archive`）：内存打包/解包往返、按 basename 匹配（兼容 zip 内带子目录的写法）、必需文件缺失/重复 basename/损坏压缩包报错、白名单落盘、非法条目名（`..`/绝对路径/盘符/反斜杠）拒绝、单条目与总大小上限、目录打包缺文件报错 |
| `ant_ui_connection_prompt_test` | 10 | 未连接车体提示窗与调度器：字段/对象名/端口范围/连接按钮门控、连接与离线信号、启动约 0.8 s 首次提示、关闭弹窗后按间隔继续、离线连接后不再提示（不写配置）、成功连接后清离线并停表、连接后再断开恢复提示、主动 showNow 无视离线、宿主隐藏时跳过本轮、**Esc 紧急断开后 suppressUntilReconnect 抑制到下次重连** |
| `ant_ui_map_view_smoke` | 11 | 真实 JSON 地图 + 点云 → 视图（offscreen）；Alt+左键平面旋转 / 透视 yaw 手势 / 近 0° 吸附与复位；**栅格图层多图层状态/顺序/清空**、**图层深拷贝像素独立** |
| `ant_ui_status_popup_test` | 2 | 状态消息弹窗：非模态系统窗体外观、不自动消失、必须点「确定」关闭、`dismissed` 信号；筛选器只放行保存成功且带保存位置的消息，导入/导出/进度/失败等其它消息不弹窗 |
| `ant_ui_teleop_test` | 20 | 键盘点动：W/S→`linear.x`（固定设定值，发送 km/h，无斜坡）、A/D→`angular.z` 转向角 ±π/2、1/2→`lift` 枚举、3/4→`tilt` 枚举、0/5→`TILT_ZERO`、反向相消、`warehouse_msgs/KeyboardControl` 编码（`content.mode` 与 `content.msg.mode` 分层、mode/lift/tilt 整数、两个泵速百分比）、controller 启停/首帧 mode=1/停止补 mode=0/未连接拒绝启动/发送失败退出/无 Sink 拒绝；**移动速度上限配置**（非法回退、硬上限夹取、0 合法、**运行期内部硬上限 6.5 km/h 可调低且不可超过**）、**泵速夹取**与**命令遥测**（启动安全零帧、tick 线速度固定值/转向/lift/tilt、停止归零）；**失焦只清键不退出控制**、**页面隐藏暂停驾驶键但保持控制**、**0/5 双回零键**；**保存设置内部重启**（mode=0→mode=1 两帧、不广播 stopped、重启后新速度/泵速、未控制拒绝、断链失败回非控制态）；**控制页编辑暂停发送**（补一帧 mode=0、`active()` 保持、暂停期 tick 不发帧、重复暂停幂等、保存 restart 恢复新设置、暂停后 stop 仍补零）；**控制中 Esc 紧急停止**（含设置编辑暂停/驾驶键禁用时仍生效、停止后驾驶键不再发帧） |
| `ant_ui_json_page_test` | 214 | 工具编辑器页：打开→图元→保存→重载、布局与工具逐项对应、全部快捷键已接线、**Tab 快速连线**、三层 Marker 互不干扰、车体位姿进 pose sink、右键与 Tab 经替身转发、选中高亮/旋转预览/库位的颜色与尺寸约束、**箭头外径/长度按工具实测比例、箭体由路线承担**（batched 几何与 legacy ARROW 两条路径）、线宽透传到顶点、全景下小箭头自动隐藏、线段四边形展开（宽度/拐角/下限）、标尺在 0°/旋转/90°/透视下都有刻度且角标同步；**快捷键目录表 31 行/冲突标注、一览窗口（AntInput 搜索框、分组过滤、白/浅黄隔行交替）、菜单栏「快捷键」直点入口**；**初始化位置（ndt_init_pose.yaml 解析/生成/冲突/完整四元数、启动时按文件位姿初始化（车体/本机路径、不覆盖实时位姿、坏文件忽略、重连重试、只摆画布不写 `/current_pose`））、顶栏保存、P 键快速添加站点、顶栏「控制车辆/失去控制」默认态/顺序/勾选/切页保持控制并暂停键盘输入/WASD 覆盖、控制态自动出现并选中「控制」页/退出恢复原页签/移动速度上限与夹取/**内部硬上限配置夹取**/单位切换不重发/运行数据改为行进方向与当前转向/门架角度隐藏输入框与回零/固定角度读取/起升与倾斜泵速/控制页默认锁定输入/窄侧栏控制页自适应（280px：状态行与移动速度行自动换行、单位按钮折行不裁字）/「编辑」在「保存设置」左侧/编辑请求信号与暂停后解锁/编辑态控制页签保持/保存按钮门控与成功失败状态行/全部控制按钮 tooltip、新增站点菜单非阻塞（popup + 延迟执行）、每次选来源（车体/本机）的 zip 导入与保存（导入地图先选来源、车体未连接时弹提示；保存单 zip 落盘、车体写失败暂存 `pending-zips`）、顶栏来源切换按钮默认隐藏/配置显示、画布左上角连接状态角标（未连接 = 红图标 + 「未连接车体」；已连接 = 只留绿图标；断开恢复）、未连接时选车体只发提示信号不继续导入/保存、车体保存操作日志、图标边长可配（icon_size/toolbar_icon_size，非法值回退默认）、定位车体与打开地图/切楼层/首次显示的自动取景优先车体位置（含无地图）、点云坐标系（跨帧导入告警 / 同帧不告警 / 切楼层刷新）、点云偏移（map_transforms.yaml 本机/车体读取、floor/平移/yaw、每次导入重读、坏配置回退原始、隐藏入口的对画框预览/取消、PCD 文件不变）、**地图/点云按钮文案由 deployment.button_* 配置覆盖**、**导出点云默认文件名/目录回退**、**导出点云快照使用抽稀前完整点云并保留显示变换**、**路线页（关联/全部与关键字筛选、楼层筛选行隐藏、删除、曲线定位）与站点选择自动切页**、**导入点云自动生成栅格图并替换点云显示（按楼层缓存、Z=0 的 10–40 cm 高度带、「导出图片」入口默认隐藏、失败回退点云、userModified 图层不自动重生成）、**橡皮擦 action/笔刷菜单/拖动擦除/逐笔撤销与快捷键让位（默认隐藏、可配置显示）**、**保存/另存为/切换文件来源后另存编辑点云 PNG（先状态后弹窗、可选路径；取消/失败不回滚地图）**、**PNG+JSON 点云图导入/纯图片显示/橡皮擦/保存回转（本机与车体、PNG-only 与 JSON-only 配对）**、**侧栏视图组三个按钮（楼层：x楼 / 避障范围显示 / 快速添加站点）按宽度折行不省略、按钮高度跟随行数、侧栏加宽后恢复单行** |

合计 **321** 个用例（上表所列核心套件；另有文件服务 / 链路健康 / 跨语言互操作等 4 个套件共 24 项）。
车体显示另见 `ant_ui_vehicle_model_test`：STL 解析/变换 6 项 + PNG 配置/资源/屏幕放置 10 项
（含 base_link 中心预览点的屏幕位置/非法位姿与 `vehicle_center_dot_size` 解析/越界回退用例）。

独立冒烟（不依赖 GTest/CMake，可单独跑）：`test/qmake/shortcut_overview_smoke`
验证快捷键目录表（31 行 / 27 条有键位 / 分组顺序 / 另存为的平台兜底）、一览窗口的五列表头与 31 行、
AntInput 放大镜按钮/`searchTriggered`/Esc 清空、搜索（键位 `ctrl`、语义 `撤销`）、分组过滤、空态、复位、
不注册任何 `QShortcut`、非模态无遮罩与 `Esc` 关闭；可传一个截图路径输出窗口截图。

独立冒烟（不依赖 GTest/CMake，可单独跑）：`test/qmake/ant_message_smoke`
验证活动错误码使用的旧式状态消息条：四种类型、目标底部居中、向上堆叠、最多 3 条、重复文案去重、
底部边距提供者（状态栏上方定位）、清空、超时清理与目标 resize 后重新居中；
可传一个截图路径输出 `host.grab()` 截图。

独立冒烟（不依赖 GTest/CMake，可单独跑）：`test/qmake/status_message_popup_smoke`
验证保存成功位置弹窗：不自动消失、必须点「确定」关闭、系统窗体外观、非模态与不抢焦点，
以及筛选器只放行保存成功且带保存位置的消息；
`test/qmake/teleop_emergency_smoke` 验证控制中 Esc 的紧急停止路径（含设置编辑暂停态）。

独立冒烟（不依赖 GTest/CMake，可单独跑）：`test/qmake/window_title_bar_smoke`
验证主窗口自绘标题栏：图标/标题显示、最小化/最大化/还原/关闭按钮、窗口状态切换时的
按钮显隐、双击最大/还原、标题变化刷新与主题颜色注入。

独立冒烟（不依赖 GTest/CMake，可单独跑）：`test/qmake/zip_archive_smoke`
验证地图 zip 的打包/解包往返（六个 JSON 平铺、zip 内子目录兼容、非法条目名拒绝）；
`test/gui/vehicle_connection_prompt_test.cpp` 覆盖未连接提示窗的按钮语义与离线抑制。

独立冒烟（不依赖 GTest/CMake，可单独跑）：`test/qmake/log_export_smoke`
验证日志导出：默认开启/默认命名 `log20261218-091806.zip`、`logging.file_name_format`
配置覆盖与非法值回退、Qt 日期格式与 strftime 占位符、Windows 文件名字符清理、
后台输出缓冲（原始输出/通信日志/Qt 消息/关闭开关）、TXT 两节正文与 ZIP 读回。

另有 `test/qmake/point_cloud_grid_export_smoke`（无 GTest 的点云栅格冒烟）：
合成点云断言 + 导出对话框默认值/联动 + 栅格图层世界矩形/自适应分辨率/深拷贝；
含 4501×4501（2026 万像素）的「导出图片不限制像素数」用例；
可传 `<input.pcd> <output.png> [maxHeight] [resolution]` 把真实 PCD 转成 PNG/JSON，
见工程文件头注释。

### 5. 无 ROS 构建（Linux 本机）

```bash
cmake -S src/ant_ui -B build-ant-ui \
      -DANT_UI_WITH_ROS=OFF -DHPSOCKET_ROOT=/path/to/hp-socket
cmake --build build-ant-ui -j8
```

加 `-DANT_UI_WITH_TOOL=OFF` 可只构建壳（不编入部署工具源码）。

Ubuntu 笔记本（不装 ROS、保留部署工具页）：**一条命令即可**

```bash
cd ~/catkin_ws/src/ant_ui && ./install_ubuntu_laptop.sh --yes
```

它会装依赖、下载并解压 HP-Socket Linux SDK、构建、自检。分步用法见
[安装编译使用-Ubuntu笔记本.md](docs/安装编译使用-Ubuntu笔记本.md)；
也可用 `./tools/setup_ubuntu_laptop.sh --all`（已备好 SDK 时）。
纯 CMake 构建的测试同样注册到 ctest：`cd build-ant-ui && ctest -R ant_ui --output-on-failure`。

### 6. 在 Ubuntu 上交叉编译出 `ant_ui.exe`（已跑通）

**不需要 Windows 机器。** 一条命令产出一个可直接双击的绿色包。

#### 6.1 首次准备（全部装在用户目录，不需要 sudo）

```bash
cd src/ant_ui
./tools/setup_mingw_toolchain.sh          # 安装缺失项
./tools/setup_mingw_toolchain.sh --check   # 只检查
```

它会准备四样东西：

| 组件 | 来源 | 位置 |
|---|---|---|
| MinGW 交叉编译器 | apt 的 .deb（`apt-get download` + `dpkg-deb -x`） | `~/toolchains/mingw64/usr/bin` |
| Qt5 Windows MinGW 包 | `aqtinstall`（Qt 官方源，只取 qtbase） | `~/QtWin/5.12.8/mingw73_64` |
| HP-Socket Windows SDK | gitee 镜像（GitHub release 常被阻断） | `~/sdk/hp-socket-win` |
| yaml-cpp / libyaml | 源码交叉编译 | `~/sdk/yaml-cpp-win`、`~/sdk/libyaml-win` |

检查是否就绪：`./tools/setup_mingw_toolchain.sh --check`

#### 6.2 每次构建

```bash
cd src/ant_ui
./tools/build_mingw_cross.sh        # 编译 + 收集运行库 + 导入表自检
./tools/package_windows.sh         # 打 zip + 一键安装脚本 + 文件清单
```

路径默认与 `setup_mingw_toolchain.sh` 一致，全部可用环境变量覆盖
（`MINGW_PREFIX` / `QT_WIN` / `HPSOCKET_ROOT` / `ANT_UI_YAML_CPP_ROOT` / `ANT_UI_LIBYAML_ROOT`）。

脚本流程：前置检查 → 配置 → 编译 → **按导入表收集运行库** → **objdump 依赖自检**。

#### 6.3 产物

```
src/ant_ui/build-mingw/
├── dist/                                约 31 MB，整目录拷到 Windows 即可
│   ├── ant_ui.exe                       8.3 MB  PE32+ GUI x86-64（双击不弹黑框）
│   ├── HPSocket4C.dll
│   ├── Qt5Core/Gui/Widgets/Network.dll
│   ├── libwinpthread-1.dll
│   ├── platforms/qwindows.dll           ← 缺它 Qt 会报找不到平台插件
│   └── imageformats/qjpeg|qgif|qico|qsvg.dll ← 导出 JPG/GIF/ICO、SVG 图标、窗体 logo（qico）
└── ant_ui-win-x64-<版本>.zip            发布包（含安装脚本 + 文件清单 + SHA-256）
```

已用 `-static-libgcc -static-libstdc++`，因此**不需要** `libstdc++-6.dll` /
`libgcc_s_seh-1.dll`；但 pthread 实现仍是独立 DLL（Qt 也依赖），故带 `libwinpthread-1.dll`。

#### 6.4 Windows 端安装

解压 zip（整个文件夹）→ 双击 `install_ant_ui.bat`：

- 默认装到 `%LOCALAPPDATA%\ant_ui`，建桌面快捷方式，并跑一次 `--selftest`；
- `install_ant_ui.bat /portable` 只生成启动脚本、不复制文件（U 盘直跑）；
- `install_ant_ui.ps1` 是同功能的 PowerShell 版。

完整的**需要转移的文件清单**、验收表与排障见
[docs/Windows部署与验收.md](docs/Windows部署与验收.md)。

#### 6.5 验证方式

| 检查 | 命令 |
|---|---|
| 确实是 Windows 程序 | `file ant_ui.exe` → `PE32+ executable (GUI) x86-64` |
| 依赖齐全 | 构建脚本自动用 `objdump -p` 核对导入表 |
| 协议链路 | `cd build-mingw/dist && wine ant_ui.exe --selftest` |
| 界面能起 | `wine ant_ui.exe`（wine 只作冒烟，最终仍需真机验收） |

> 主路径是上面这条交叉编译脚本（可在无 Windows 的 Linux 上完整产出发布包）。
> 若将来需要在 Windows 本机构建（MSVC/MinGW），业务代码同样零分支：
> 差异只在编译选项、库格式与运行时 DLL（`crt/` 与 `Qt5*.dll` 的收集方式）。

### 7. 显示要求

3D 视图需要 **OpenGL 3.3 Core**。拿不到时窗口内显示降级提示，不崩溃；
其余功能（协议、地图数据加载）不受影响。
远程桌面 / 虚拟机若只有软件 GL，会走这条降级路径。

## 已知问题修复记录

### 区域站点：`node_group` / `polygon` 成员与子类型增强（2026-12-22）

- 新建区域时按选择方式写入成员类型：Ctrl 拖框选中 **≥ 3 个站点** 为 `polygon`
  （至少 3 个有效节点，按相对质心的极角排序；同角度按距离、ID）；
  Ctrl 逐点选择、右键单选或框选少于 3 个站点为 `node_group`。
- 「区域站点」列表同时展示 `node_group` 与 `polygon` 成员；表头与单元格文字居中。
- `GENERIC` 新增子类型 `DEADLOCK_AVOID`（避让区）；`WORKSPACE` 支持
  `WORKSPACE`（工作区域）与 `STAGING`（暂存区）。筛选下拉补齐全部子类型，
  并支持按子类型过滤非 `GENERIC` 区域。
- 区域名称强制唯一（去除首尾空白比较）：新建时重名提示并聚焦名称输入框；
  校验器报告空名称、重复名称；保存/另存前逐个弹窗修正，取消则中止保存，
  修正结果作为单个「修正区域名称」撤销步骤提交。

### 「设置」里改画布配色，点保存后画布不变（已修）

现象：设置 → 主题 → 地图画布 保存后，状态栏提示「画布配色已生效」，但画布底色不变，
重启后才按新配置显示；点云颜色、界面字体等其它项正常。

原因（两层）：

1. `GlMapView::paintGL()` 的清屏色只在 `initializeGL()` 里用 `glClearColor()` 设置一次，
   之后每帧只 `glClear()`；`reloadCanvasPalette()` 更新 `palette_` + `update()` 并不会
   改清屏色——调色板状态是对的（`canvasBackground()` 断言能过），帧缓冲里画出来的仍是
   GL 初始化时的颜色，属于“状态已生效、画面没生效”；
2. 保存后的刷新又被 `canvasChanged || pointColorsChanged` 门控，差异标志用 `QSettings`
   旧值算，和画布实际读取的运行期 `ConfigStore` 可能不一致。

修法：

- `paintGL()` 每帧按 `palette_.background` 重新设置 `glClearColor()`；
- 保存后**无条件**调用 `view::refreshAllCanvasPalettes()`（遍历所有已创建 `GlMapView`，
  重载调色板 + 请求重绘），不再按颜色差异门控；
- 差异判断改为比较运行期 `ConfigStore` 实际值，只用于状态栏文案；
- 状态栏按“实际刷新到几个画布”措辞，无画布时提示“当前无画布，打开画布后生效”。

验证：新增 `test/qmake/theme_gl_palette_smoke` 用 `grabFramebuffer()` 读真实像素
（初始 `#2b2f33` → 保存后 `#ffffff`）；把每帧 `glClearColor()` 去掉时该用例失败，
与现场现象一致。`theme_live_smoke` 31 项、`settings_dialog_smoke` 均通过。

### 「导出图片」被 2000 万像素上限拦下（已修）

> 历史记录：本节描述的是旧 pcd2grid 手动导出对话框。当前「导出图片」已改为直接导出画布
> 图片，pcd2grid 入口隐藏，不再经过本节的对话框与 m/px 设置；转换核心仍供导入后自动出图使用。

现象：点云范围大或把分辨率调小时，「导出图片」直接失败并提示
「约需 N 万像素，超过上限 2000 万像素」，无法按用户选择的 m/px 出图。

原因：`PointCloudGridOptions::maxCells` 默认 2000 万，导出对话框 `options()` 原样沿用；
`buildPointCloudGrid()` 在转换前按该上限拦截。

修法：

- `maxCells=0` 约定为**不限制像素数**；`buildPointCloudGrid()` 接受 0，转换前不再拦截，
  并给 pcd2grid 传 `uint64` 上限值；
- 导出对话框 `options()` 显式置 0（导入后自动出图仍用默认 2000 万 / 单边 8192）；
- 解除上限后真正的失败点是内存/QImage 分配失败：透明点图先判空再画，灰度图把
  `failed to allocate QImage` 翻成中文提示，`bad_alloc` 也提示调大分辨率；
- 对话框说明补充「导出不限制像素数」。

验证：`point_cloud_grid_export_smoke` 新增 4501×4501（2026 万像素，超过旧上限）转换 + 存盘用例，
同时断言默认 2000 万仍拦截自动出图；另有 `options().maxCells==0`、`maxCells=0` 不按像素数
抬分辨率两条断言。

### 「导出图片」得到全透明 PNG（已修，2026-12-14 现场）

> 历史记录：本节描述旧的整幅点云边界导出。当前导出已改为点击时记录画布可见范围，
> 俯视按 1 m = 80 px 重绘、透视沿用当前投影；FBO/离屏 QPainter 的经验仍适用于新实现。

现象：点「导出图片」选 4096 保存，PNG 尺寸正确但**所有像素 alpha=0**（打开是空白/透明），
画布上的站点、路线、点云一个都没有。

原因：`renderSnapshot()` 先把自定义 FBO 绑定，再调用 `paintGL()`；但 `paintGL()` 内部用
`QPainter painter(this)`，`QOpenGLWidget` 的绘制设备在 `begin()` 时会把 Qt 自己的 FBO
重新绑回去（`ensureActiveTarget()`），GL 与文字都画到了控件 FBO，导出 FBO 从未被写入，
`toImage()` 自然全透明。旧自检只断言“返回的 QImage 非空”，没有检查像素，所以漏过。

修法：导出时改用 `QOpenGLPaintDevice`（其 `ensureActiveTarget()` 为空实现，沿用当前绑定的
导出 FBO）承载 `QPainter`；目标像素按 2048×2048 分块、用负 `glViewport` 原点取整幅画面的
子矩形后拼接，QPainter 叠加层在拼好的整图上统一画一次；空图（采样点 alpha 全 0）拒绝写盘。
导出同时取消长边对话框与像素上限，并改为**整幅点云画布**：边界取画布上实际显示的点云像素
范围（点云图非透明像素的世界 min/max；无点云图时退回完整点云 min/max），渲染时临时正交俯视
适配点云矩形；整幅导出的文字按输出像素限幅（12–96 px）、分辨率再放大 2 倍、线宽按输出
像素计算，避免标签被 dpr 放大成巨块、路线被放大成粗黑线。

### 「添加站点」菜单选中后整窗卡死（已修）

现象：部署工具页点侧栏「添加站点」→ 菜单能弹出，但选任意一项（包括不触发任何业务的
「手动点击添加站点」）后主窗口无响应，只能强杀进程。

原因（代码路径层面）：该按钮走的是工具旧路径——可勾选 `QAction` 的 `toggled` 一路传到
`JsonEditorWidget::showAddNodeMenu()` 里的 `QMenu::exec()`：菜单在按钮 `mouseRelease`
的调用栈里又开一层嵌套事件循环，选项回调里再 `setChecked()` 回灌同一个 action/按钮，
形成"菜单/按钮/勾选态"互相重入。同一侧栏的「楼层 / 点云来源」用
`action->setMenu()` + `QToolButton::InstantPopup`，所以不受影响。

修法：

- 菜单只在 `JsonEditorWidget::ensureAddNodeMenu()` 建一次并挂到 `addStationAction()` 上，
  侧栏按钮自动 `InstantPopup`（`JsonEditorPage::createEditor()` 调 `installAddNodeMenu()`）；
  宿主页断开 `toolStationToggled → showAddNodeMenu`；
- 独立工具的画布按钮路径也改为 `QTimer::singleShot(0)` + `QMenu::popup()`，删除所有
  `QMenu::exec()`；
- 选项处理只记录选择，延迟到菜单/按钮事件收尾后再执行（`applyAddNodeChoice()`），
  并用 `addNodeActionPending_` 防重入；勾选态同步改为 `QSignalBlocker`；
- 取消菜单（点外部/Esc）在 `aboutToHide` 里退出手动加点模式；
- 「基于车辆位姿添加站点」缺 `/current_pose` 时不再弹模态询问框，改由 `statusMessage`
  交页面状态栏提示，与 P 键快速添加行为一致；
- 顺带把 `EditorLogWidget` 的 `updateLogDisplay()/emit` 移到 `mutex_` 锁外，
  避免槽里再记日志时在非递归锁上自锁。

验证：新增 `JsonEditorPage.AddStationMenuIsNonBlockingPopup`（旧实现会直接卡死在这条用例）；
手工点三项菜单 + 有/无地图 + 有/无位姿 + 独立工具各验一遍。

### 退出时崩溃（已修）

现象：关闭窗口时打印
`QOpenGLVertexArrayObject::destroy() failed to restore current context`，随后段错误。

原因有两个，都是**析构时上下文已不可用**：

1. `GlMapView::~GlMapView()` 是默认析构，VAO/VBO 成员的析构函数在没有当前上下文时
   调用 `destroy()`；
2. `deploymentPage_` 在 JSON 部署页模式下为 `nullptr`，但收帧链路仍直接调用
   `showMessagePanel()` / `appendCommLog()`。

修法：

- `GlMapView` 析构**主动**在上下文仍有效时 `makeCurrent()` → 释放 → `doneCurrent()`；
  上下文已失效则只复位状态（显存随上下文回收），并用 `glReleased_` 保证幂等；
- 所有 `deploymentPage_->` 调用一律判空，通信日志走 `appendCommLogSafe()`，
  无该页时写 stderr。

验证：`--connect <网关> --open-map <真实地图>` 连续 3 次自动退出，退出码 0，
日志中无 GL 警告、无 SIGSEGV。

> 冒烟钩子：设置 `ANT_UI_EXIT_AFTER_MS=<毫秒>` 可在指定时间后关闭所有窗口并退出，
> 用于脚本化验证"退出不崩"；不设置时行为不变。

### 地图与点云争抢画布、切楼层只显示一层（已修）

现象：地图图元与点云像是互相抢显示权；切换楼层后只有一个图层跟着换楼层。

原因（数据层，不是渲染层）：

1. 画布替身里「导入」点云只有**一个槽位**（`std::unique_ptr<PointCloud>`），
   在 F2 导入会把 F1 的那份**覆盖掉**，切回 F1 就没有点云了；
2. 工具切楼层时会调 `PointCloudManager::instance().setCurrentFloor()`，替身只把
   楼层号记进成员、**没有任何消费者**，所以地图按楼层重建了、点云却始终是原来那份；
3. 切楼层的自动取景只按当前楼层**站点**包围盒算，点云容易被框到画面外。

修法：

- 点云改为**按楼层存**（`QMap<int, PointCloud> imported_by_floor_`），导入时记到
  「当前楼层」；`kAllFloors`（=0，与工具同值）那一份对所有楼层可见（旧接口默认行为）；
- `PointCloudManager` 新增 `currentFloorChanged` 信号，画布替身据此重新挑选该层点云
  并推给 `GlMapView`，切楼层只改「显示哪一份」，**不删数据**；
- 楼层挑选/合并抽成纯函数 `view::selectPointCloudsForFloor()` / `view::mergePointClouds()`
  （`include/ant_ui/view/point_cloud.h`），可在无显示器环境下单测；
- 工具/页面三条导入路径都带上楼层：工具控制器（`importPointCloud(currentFloor)`）、
  页面本机与车体导入（异步加载在**发起时**捕获楼层）。外部实时点云不分楼层，
  在所有楼层可见；
- 切楼层的自动取景把「该层站点包围盒 ∪ 该层实际显示的点云包围盒」一起纳入
  （`JsonEditorPage::fitCurrentFloorWithPointCloud()`，在工具取景之后追加）；
  已连接车体时显式「定位车体」仍以地图为准；未连接时点击只提示连接、不移动相机；
- 渲染层未改：点云与 Marker 本来就在同一帧里顺序绘制，互不清除。

验证：`ant_ui_point_cloud_test` 新增 4 例（本层命中 / 回退全部楼层 / 空点云 / 合并顺序），
`ant_ui_json_page_test` 新增 3 例（F1/F2 各导一份互不覆盖、切楼层不丢地图、
外部点云全楼层可见且自动取景同时框住地图与点云）；
`test/qmake/point_cloud_floor_smoke` 不依赖 GTest，可单独跑纯逻辑。

### 点云坐标系与多楼层："明明是同一层，为什么不在同一点"

现象：导入/自动读取的地图与点云在画布上相距几百米，怎么缩放都看不出重合。

原因（数据层，不是渲染错位）：

- JSON v2 一个地图文件可以包含多个楼层，**每个楼层使用各自独立的坐标帧**。样例
  `MAPS/load` 实测：F-1 在 y≈+292…+303、F1 在 y≈-15…0、F10 在 y≈-196.7…-199.3，
  整图包围盒 42.5 m × 502.1 m；三层 z 都在 -2.4…-0.9，说明不是上下叠层；
- 点云按 PCD 原始 x/y/z 导入；同一份点云用哪套坐标帧、属于哪一层，由车体/本机的
  `map_transforms.yaml` 描述。匹配依据可对照车体 `/current_pose`：
  车体在 F10 时 pose 与 F10 站点坐标重合。

现在的行为（**配置驱动，不做包围盒猜测**）：

- **每次导入点云都重新读取 `map_transforms.yaml`**（本机/车体/连接车体后的自动加载
  都一样，改完配置再导入即生效）：按文件名（不含扩展名、大小写不敏感）匹配
  `from`，把 `translation: [x,y,z]` 与 `rotation: [qx,qy,qz,qw]` 的**平面 yaw**
  作为仅显示偏移应用；`floor` 决定点云归属楼层（优先于导入时所在的当前楼层）。
  状态栏/操作日志写「点云偏移」并注明 PCD/地图 JSON 未修改；
- **查找位置**：
  - 本机：PCD 同目录的 `map_transforms.yaml`；
  - 车体：先找 PCD 同目录，再找 `MAPS/pointcloud_map/map_transforms.yaml`、
    `pointcloud_map/map_transforms.yaml`（相对 `fs_root`，兼容 `~/work` 与 `~/work/MAPS`）；
  - 自动加载点云同样走这条链路；
- **配置缺失、解析失败或没有匹配的 `from`**：按原始坐标显示，差异提示写入操作日志
  （属性页「点云坐标系」分区已按需求隐藏，控件与刷新逻辑保留）；
- 导入/切楼层/收到外部点云时仍会计算并更新「导入点云 / 外部点云 / 本层地图 /
  显示变换 / 判定（一致 / 相距 xx m、更像 Fx）」，但该分区当前不显示；
  切楼层、外部点云逐帧到达同样刷新，日志按结论去重；
- 切楼层的自动取景**只并入与当前楼层同帧/已偏移的点云**；远处未偏移的点云不再把地图缩成一个点；
- 手动「点云对齐…」入口已**隐藏**（动作/对画框代码保留但不出现在侧栏，`setVisible(false)`）；
  偏移以 `map_transforms.yaml` 为准，不再写回 PCD；
- 判定/变换为纯函数：`view::pointCloudXyBounds()` / `view::xyGapMeters()` /
  `view::matchPointCloudFloor()` / `view::alignPointCloudToBounds()` /
  `view::applyPointCloudDisplayTransform()`（`include/ant_ui/view/point_cloud.h`）；
  `test/qmake/point_cloud_floor_smoke` 覆盖同帧 / 更像他层 / 无匹配 / 本层无站点 / 歧义 /
  平移、绕原点旋转与 dz。

`map_transforms.yaml` 格式（与工具 ROS 版一致；样例见
[samples/pointclouds/map_transforms.yaml](../../samples/pointclouds/map_transforms.yaml)）：

```yaml
transforms:
  - from: "floor10"            # 点云文件名（不含扩展名）
    floor: 10                  # 归属楼层
    translation: [0.0, -200.0, 0.0]
    rotation: [0.0, 0.0, 0.0, 1.0]   # qx, qy, qz, qw
    init_poses: [...]          # 忽略（预留给初始化位姿）
```

显示变换语义为 `p' = R_yaw · p + (x, y, z)`（绕坐标**原点**旋转）；文件里若有 roll/pitch
会被忽略（平面显示只支持 yaw），`init_poses` 不参与显示。

## 部署工具页（工具的编辑器原码，1:1 复刻）

工具里的 **TXT 编辑链路已废弃**，因此不再吸收；只保留 JSON v2。
页面本身只有一层外壳：[src/tool/json_editor_page.cpp](./src/tool/json_editor_page.cpp)
（约 1200 行），画布与全部编辑逻辑都是**工具自己的控件**：

```
JsonEditorPage（外壳：顶部分组菜单栏（切换文件来源默认隐藏）+ 左侧分组动作栏 + 右侧属性/站点/路线页（控制态临时增加控制页；配置组含车体实时信息；顶栏「操作日志」打开非模态 Ant 浅色窗口）+ 米制标尺 + Marker 路由 + 单个 zip 的地图读写 + 画布左上角连接状态角标 + 未连接车体提示）
└── forklift_nav::JsonEditorWidget        ← 工具原码；新增右侧站点页的桥接接口
    ├── EditorLayoutManager               ← 工具原码（浮层工具栏/楼层/视角/日志/车体信息；日志由页面接管到属性页）
    ├── 全部对话框（曲线/属性/绑定/选择性删除/搜索…） ← 工具原码
    └── RvizEmbedWidget（tool_shim 替身） ──► GlMapView（ant_ui 渲染）
```

部署工具页的**最顶部**是工具菜单栏（`deployToolMenuBar`，横贯整页、位于画布之上），
栏内是分组工具栏（`deployToolActionBar`，图标在上、文字在下；图标边长由
`display.toolbar_icon_size` 决定，缺省/0/非法 = 44px）：

- 顶栏有 **站点路线 / 地图 / 视图 / 配置** 四个分组入口，分组之间有 1px 分隔线，
  当前分组用蓝色下边线标出（`QActionGroup` 互斥，默认「站点路线」）；「配置」右侧
  是 **保存**按钮（`saveMapAction`，打开地图后启用，点击保存当前 JSON v2 地图；
  快捷键仍为 Ctrl+S）。**「切换车体文件 / 切换本机文件」按钮默认隐藏**
  （`switchFileScopeAction`，由 `ant_ui.json` 的 `deployment.show_file_scope_switch`
  控制：`false` 默认隐藏、顶栏只留「保存」；`true` 显示旧按钮），
  **文件来源默认仍是车体文件**：
  - 新的导入/保存流程**每次都先选「车体 / 本机」**（见下文「导入地图」「导入点云」
    与「保存」），不再依赖顶栏切换；隐藏按钮不影响默认保存位置与导入默认项；
  - 地图最终只落盘为**一个 `.zip` 压缩包**：本机写文件，车体只写一个文件；
    zip 内是**平铺**的六个 JSON（`meta.json` / `nodes.json` / `edges.json` /
    `bindings.json` / `zones.json` / `landmarks.json`），**不再写六个 JSON 目录**；
  - 车体端**不做自动解压**：车体侧运行时若只认六文件目录，需要用户自行解压或用本
    工具重新导入（导入时先解压到本机缓存 `<cache>/map-imports/` 再加载）；
  - 显示旧按钮时，它只切换默认来源并保留当前地图内容，不写六个 JSON 目录；
    车体写入仍带 `expect_sha256` 冲突检测，车体侧覆盖前自动备份；
  - 切换来源/导入地图都不清空已导入点云（点云是独立显示层，与地图叠加）；
    只有重新导入点云会替换显示内容；「点云来源」按钮已隐藏、默认「自动」，
    「隐藏」模式只关闭显示、不丢数据；
  - **点云按楼层归属（`map_transforms.yaml` 的 `from` → `floor`）**：本机「导入点云」
    可多选 PCD/PLY，每个文件按自身同目录 yaml 中 `from` 命中的 `floor` 归到对应楼层。
    **本机只导入用户选中的文件**，不扫描或自动带入同目录的其它点云；车体文件浏览器仍是
    单文件选择，手动下载兼容既有的同目录 yaml 自动带入。已选文件没有 yaml 归属时仍导入
    当前楼层。同层多份文件先分别应用自己的显示变换再合并显示。
    切楼层只切换显示哪几层的数据，其他楼层的点云**留在内存、不删除**，切回去立即恢复；
    车体协议下发的**实时点云不区分楼层**，在所有楼层可见；`同时` 模式下外部与导入两份
    叠加显示；
  - **点云偏移由 `map_transforms.yaml` 配置**：JSON v2 一个文件可包含多个楼层，
    各楼层使用**各自独立的坐标帧**（样例 `load` 图三层分别位于 y≈+300 / y≈0 /
    y≈-197，整个文件 42.5 m × 502 m）。每次导入点云都会重新读取配置，按文件名匹配
    `from`，把 `translation` + `rotation`（仅纯平面 yaw）作为**仅显示**偏移应用到
    画布；配置里的 `floor` 决定点云归属楼层，覆盖当前楼层。点云原始坐标、PCD/地图 JSON 都不写；
    查找顺序：本机 PCD 同目录；车体 PCD 同目录 → `MAPS/pointcloud_map/` →
    `pointcloud_map/`（相对 `fs_root`）。配置缺失/损坏/没有匹配 `from` 时按原始
    坐标显示并给差异提示。单条配置的数值无效、同一 `from` 重复或四元数含明显
    roll/pitch 时只回退该条并提示，不阻断同文件中的其他有效条目；`init_poses` 不参与显示；
  - 手动 **「点云对齐…」入口已隐藏**（动作/对画框代码保留，侧栏不再出现）；
    偏移以 `map_transforms.yaml` 为准，应用结果写入操作日志「点云偏移」；
  - **「点云来源」入口已隐藏**（`pointCloudSourceAction`/菜单/原下拉框保留为状态载体，
    视图组不再出现；来源默认「自动」，恢复显示只需 `setVisible(true)`）；
  - 导入/切楼层/收到外部点云时仍会刷新点云坐标系判定，但属性页「点云坐标系」分区
    已按需求隐藏（控件与刷新逻辑保留）；跨坐标系的差异仍写操作日志「点云坐标系」，
    切楼层、收到外部点云同样刷新（日志按结论去重，不刷屏）；
  - 切楼层的**自动取景**把「该层站点包围盒 ∪ 该层实际显示的点云/栅格图包围盒」一起纳入
    可视区（该层没有站点时只按点云/栅格图取景）；**远处未偏移的点云不并入**，避免地图被缩成
    一个点。已连接时显式点「定位车体」仍以地图为准（未连接时点击只提示连接、不移动相机）；
  - 「导入地图」/Ctrl+O 与「导入点云」**每次都先选来源**：选「车体」走车体文件浏览器
    （未连接车体时先弹未连接提示、不继续），选「本机」走本机文件对话框；
    地图导入支持 `.zip` 与旧的六文件目录，点云导入支持 PCD/PLY（本机可多选，只导入
    选中文件；车体单文件下载仍兼容同目录 yaml 带入）与
    PNG+JSON 点云图（本机可一次多选，整批校验后提交）；全局菜单「车体文件 → 导入」仍是显式车体入口；
  - **连接车体后自动读取默认文件**：网关 pong 报出 `file-service`、来源仍是「车体文件」
    且页面仍为空白（未打开地图、未导入点云）时，首次连接自动按 `fs_root` 相对路径读取
    `MAPS/load`（兼容 `load`，再兜底含 `meta.json`+`nodes.json` 的 fs_root 根目录或根目录里的 `.zip`）
    与 `pointcloud_map` 下第一个 `.pcd`（兼容 `MAPS/pointcloud_map`）。地图按车体来源
    打开，并把该位置作为下次保存的默认目标（保存仍每次询问来源与文件名）；点云来源保持「自动」，不弹模态框，结果写状态栏
    与操作日志；**自动读取的点云同样读取 `map_transforms.yaml` 偏移配置**；
    已有地图/点云时绝不覆盖，断线重连时页面仍空白才会重试；
- 菜单栏下方、画布左侧是**分组动作栏**（`deployToolSidebar`，`QStackedWidget`
  切换四个页）；侧栏与画布间不提供可拖动 handle，宽度固定但可由配置文件
  `display.sidebar_width` 调整（默认 80px），组内动作按顺序自上而下排列为
  **图标在上、文字在下**的按钮（图标边长由 `display.icon_size` 决定，缺省/0/非法 = 36px）；按钮文字按
  内容区宽度自动换行、不做省略号截断（显示不全就换到下一行并撑高按钮，侧栏加宽后
  自动回到单行）。默认 80px 窄栏下 `楼层：x楼`（在冒号后换行）、`避障范围显示`、
  `快速添加站点` 均完整分行显示，菜单箭头与图标垂直居中而不压住文字：
  - `站点路线`：添加站点（checkable，点击即弹菜单：车辆位姿 / 批量 / 手动点击）、添加直线路径（工具里的 action 文本为「添加路径」，
    嵌入页显示为更明确的「添加直线路径」）、添加曲线路径、对齐站点；
  - `地图`：导入地图、导出地图、pcd转png、导入点云（PCD/PLY 或带坐标的图片）、橡皮擦（默认隐藏，
    `deployment.show_eraser=true` 才显示）、导出点云（默认显示，`deployment.show_export_image=false`
    可隐藏；**点击锁定当前画布范围**：俯视含旋转按 1 m = 80 px 固定比例重绘并裁到该范围，
    输出尺寸只由范围决定，保留旋转与留白；透视沿用当前相机投影。分块渲染、后台线程原子写
    PNG，默认名 `png<时间>.png`，渲染阶段可取消，无 GL/写盘失败不留文件；旧 pcd2grid
    「导出点云栅格图」入口已隐藏；
    导入后的内部自动出图逻辑不受影响，仍保留 2000 万像素/单边 8192 的显示上限）；
    「定位车体」已移到顶栏（控制车辆与保存之间）；
  - `视图`：楼层：x楼（菜单）、避障范围显示（checkable）、
    快速添加站点（checkable，开启后按 P 在车体位置添加站点；关闭时 P 不再添加站点，A 仍为逆时针旋转）；
    「点云来源」按钮已隐藏（来源固定默认「自动」，action/菜单/下拉框保留为状态载体）；
  - `配置`：车体配置、初始化位置；
- `对齐站点`：JSON schema_v2 编辑页「站点路线」组、添加曲线路径下方的入口（TXT 编辑页
  不创建该按钮；独立 JSON 工具画布同样保留）。对多个目标站点做**位置整理**。基准站点可
  从已选站点下拉框选择，也可直接输入站点 ID；基准站点的位置和朝向作为锚点保持不变。
  目标站点**先按距基准点由近到远排序，距离相同时按地图方位角（+X 起逆时针 0–360°）
  排序**，操作结果与站点 ID、输入顺序、选中顺序无关。
  方向为前/后/左/右/左前/右前/左后/右后（以基准站点自身朝向为基准，共 8 个方向；弹窗
  不显示自定义角度）；只改 XY，Z、楼层、站点朝向、曲线控制点不变，基准站点与所有目标
  站点必须同楼层。弹窗可拖动、带尺寸手柄；取消/关闭/Esc 立即还原预览且不标脏，应用后
  写入撤销栈并记录操作日志。
  - 弹窗只保留：选择/输入站点、基准信息、启用对齐、对齐方向、对齐预览、启用统一间隔、
    固定间隔、间隔预览和一条排序提示；不显示自定义角度、基准朝向和坐标表。
  - 模式2「输入站点」支持直接输入基准站点 ID 与目标站点 ID（英文/中文逗号、空格、顿号、
    分号、换行均可），效果与模式1一致；首次切到该页会用当前选区预填（第一个为基准，其余
    为目标）。
  - **互斥应用**：「启用对齐」和「启用统一间隔」只能启用一项。两项同时勾选时仍可点击
    「应用对齐」，但校验区会提示「只允许一次操作」并阻止提交；两项都关闭时视为无可执行
    操作，应用按钮禁用且不产生预览。
  - 「启用对齐」（默认关）：勾选后按几何顺序把目标站点投影到「过基准站点、沿所选方向」
    的参考线上，保留各目标原有沿线距离。方向下拉始终可用。
  - 「启用统一间隔」（默认关）：勾选后启用「固定间隔」（0.1–100.0 m，默认 2.00 m，
    2 位小数）。按几何顺序，沿「基准点到最近目标」的**实际位置方向**，把第 1 个目标放到
    距基准 1 个间隔处，之后依次递增；该方向**不受对齐方向影响**（方向下拉仍显示，但不参与
    间隔计算）。基准点不移动，目标点不得与基准点重合；目标与基准点重合时校验失败。勾选
    本项不会自动开启「启用对齐」。
  - 「在地图上预览对齐效果」「在地图上预览间隔效果」默认关闭，勾选后分别控制对应效果的
    预览；只有当前启用模式的预览开关生效。两项同时勾选时无最终结果可预览，预览恢复原位，
    请先取消其中一项。
- `定位车体`（顶栏，原「适应视图」）：**未连接车体时点击只弹统一的「未连接车体」连接提示窗
  并写状态，不移动相机，也不回退到地图取景**（按钮保持可点，tooltip 提醒未连接）；已连接后，
  有有效车体位姿（已收到 `/current_pose` 或手工初始化）时，以**车体当前位置**为中心放大到
  车体附近（约 19 m 视野，地图只显示局部）；此时没有地图/当前楼层没有站点也能取景。
  已连接但没有车体位姿时，以**当前楼层站点包围盒中心**取景并完整显示地图，地图与点云同时
  存在时点云不参与取景（无位姿时导入点云后可用它快速回到地图中心）；已连接、既没有地图
  （或当前楼层没有站点）又没有位姿时只在状态栏提示，不改相机。打开地图、切楼层、首次显示后
  的自动取景不要求连接，同样优先车体；
- 顶栏与侧栏图标使用 `:/icons/fa-*.svg`（Font Awesome Free 6.5.2 solid，白色），
  不使用文字占位图标；`resources/icons/NOTICE.md` 记录 CC BY 4.0 许可；
- `点云来源`按钮/菜单已隐藏：来源固定为默认「自动」，界面不再提供切换；
  `自动 / 外部 / 导入 / 同时 / 隐藏` 菜单 action 与原下拉框仍保留为状态载体
  （协议/测试仍可改，恢复显示只需 `setVisible(true)`）。其中 `自动` 仍按**当前楼层**
  是否真有导入点云来选（本层没有就回退到外部），因此切楼层不会出现“选中导入但该层
  空空如也”；连接车体后自动读取的车体点云也走「导入」数据槽，但**不改来源**；
- `避障范围显示`按下即显示避障范围虚线，再按取消；与隐藏的旧复选框双向同步；
- `车体配置`打开工具原生的「声光配置」对话框：连上车体后始终编辑**车体上的**两份
  YAML（声光输出/业务约束），不再读写笔记本本机文件：
  - 网关 pong 上报了 `signal_config` → 使用上报的车体绝对路径；
  - 没上报（旧网关/独立网关/`bus.yaml` 未配 `signal_config`）→ 显示车体统一布局
    `~/work/workspace/config/sensor/...`，经文件服务按 `fs_root` 相对路径
    `workspace/config/sensor/...` 读写（要求 `fs_root` 覆盖 `~/work`）；
  - 打开前校验注入的车体文件访问；文件服务不可用/access 无效时取消打开并提示，
    **不会**退回工具的本机文件模式；
  - 保存带 SHA-256 冲突检测、车体侧自动备份；网关末块返回的 SHA-256 与提交内容
    不一致、或只确认了部分分块时按保存失败处理（旧网关没有该字段时兼容放行）；
  - 保存关闭后状态栏列出本次编辑的两条车体路径；路径框不再出现
    `C:/Users/<用户>/...` 之类的本机展开路径；
  - 未连接车体时只提示这两条车体路径并要求先连接，不打开本机文件；
- `感知配置模板`（「修改路线 / 批量修改路径属性」的“感知配置”下拉）候选来自
  `runtime.yaml` 的 `business.route_profile_selection.profiles[].profile_id`：
  - 连接车体时读**车体上的**文件：网关 pong 上报 `perception_config.path`
    （车体 `bus.yaml` 的 `perception_config`，文件服务白名单，可在 `fs_root` 之外）
    时优先用它；未上报时用 `ant_ui.json` 的
    `deployment.perception_profile_vehicle_path`（相对 `fs_root` 或车体绝对路径），
    再退到内置 `workspace/config/perception/runtime.yaml`；
  - 路径来源见 `ant_ui.json` 的 `deployment` 段；未连接车体时读本机
    `perception_profile_local_path`（相对 HOME/`~/`/绝对路径），默认
    `~/work/workspace/config/perception/runtime.yaml`；
  - 连接车体时 fail-closed：读取/解析失败只写「属性」页操作日志、不弹窗，
    下拉按 `default` + `自定义…` 显示，**不会**回退笔记本本机文件；断开后回退本机；
  - 每链路首次 pong 读一次，页面每次显示重读（车体上更新 runtime.yaml 后切回
    部署工具页即可生效）；地图里已有的 `perception.name` 始终保留；
- `初始化位置`打开「位置 + 朝向（四元数）」对话框，读写车体上的
  `~/work/workspace/param/ndt_init_pose.yaml`（嵌套 `position` / `orientation`）：
  - 打开时读取原文件并回显；文件不存在/为空时用最近一次已知位姿预填，保存时新建；
  - 启动时的冷启动位姿也来自该文件（不需要打开弹窗）：恢复车体模型后若还没有
    `/current_pose`，先读本机，首次连上车体文件服务后再读一次车体文件；成功后车体
    模型（未导入模型时为回退图标）显示在该位姿并按车体取景；已有实时位姿或手工
    初始化时绝不覆盖；文件缺失/损坏只写日志、不弹窗（见
    [docs/init-pose-file.md](docs/init-pose-file.md) §2.3）。**只摆画布**：文件位姿
    不写入进程内 `/current_pose`，调试台/独立工具的位姿弹窗/「在车辆当前位置添加站点」
    仍只认真实位姿，实时帧到达后覆盖显示值；
  - 「使用当前车辆位姿填入」使用最近一次完整 `/current_pose`（含 z 与四元数）；
    按钮为浅蓝色底（`#dbeafe`），与底部白底「取消」、深蓝「保存」区分；
  - 保存经车体文件服务分块写入（带 SHA-256 冲突检测、车体侧自动备份）；未连接车体时
    写运行用户 HOME 下的本机文件，状态栏明确提示车体/本机；
  - 保存成功后同时更新画布车体图标和进程内 `/current_pose`，工具的「基于车辆位姿
    添加站点」与 P 键快速添加立即可用；真实 `/current_pose` 到达后会覆盖手工值；
  - 前置条件：车体 `bus.yaml` 的 `fs_root` 设为 `~/work`（详见
    [docs/init-pose-file.md](docs/init-pose-file.md)）；文件在默认 `~/work/MAPS`
    沙箱之外时，文件服务会拒绝写入并提示 `sandbox-violation`；
- `保存`（顶栏最右）、Ctrl+S 与站点页 Ctrl+S 走同一条保存链路：**每次都先让用户选
  「车体 / 本机」并自定义文件名**，再把当前地图写成**一个 `.zip` 压缩包**。本机用
  `QSaveFile` 原子写（临时文件 + rename）；车体先用文件服务 `stat` 读目标
  快照，再以 `writeAtomicallyAsync` 写**单个 zip 文件**（带 `expect_sha256` 冲突检测，
  车体侧覆盖前自动备份），不再逐文件写六个 JSON。两侧都先把六个 JSON 提交到暂存目录
  （`<cache>/map-saves/<地图名>-<uuid>`），六个 JSON 只作为 zip 的**包内布局**，
  磁盘上最终只有用户选的那一个压缩包；
  新建地图还没有保存目录时同样每次询问来源与文件名，且任何时候只存在一个保存窗口；
  空白新地图（无目录且没有任何站点/路径等图元）时按钮禁用，新增内容后立即可用；
  每次车体侧写入都会在「属性」页底部操作日志追加“保存地图压缩包”记录，含车体目标
  （`vehicle:/...` 与 zip 文件名）、大小与冲突/失败说明；
- 车体写失败（冲突/断线/文件服务不可用）时，把这一份 zip 暂存到应用缓存
  `<cache>/pending-zips/`（本地保留待回传副本），状态栏与操作日志给出中文原因；
  本机写盘失败不产生 pending 副本，当前地图与脏标记保持原状；
- 新建地图（还没有保存目录）在**车体文件**来源下：新增/移动站点、写回站点属性只会
  触发 `documentChanged`，**不会**把来源切回本机文件（旧实现按“当前目录为空”判断换图，
  新建地图在第一次保存前恒为空，一编辑就回本机）；第一次保存仍先问来源与文件名，
  保存成功后后续保存默认沿用上次选择；只有工具「新建」（Ctrl+N，
  `JsonEditorWidget::documentReplaced`）或打开另一张地图才清退旧保存目标，
  避免新图误写进旧目录；
- Ctrl+Shift+S（另存为）：与「保存」一样**先选「车体 / 本机」+ 自定义文件名**，
  再写一个新的 `.zip`；成功后后续保存默认沿用该目标。工具自带的
  Ctrl+S / Ctrl+Shift+S 在部署工具页被页面层接管（工具只写本地，不能感知车体回写），
  独立运行工具时行为不变；
- 画布**左上角常驻连接状态角标**：未连接车体 = 红色插头图标 + 文字「未连接车体」；
  已连接 = 只显示绿色图标（无文字）。图标为 `resources/icons/vehicle-link-off.svg` /
  `vehicle-link-on.svg`；
- 未连接车体时的**提示窗**显示目标 IP + 端口，按钮为「连接车体」/「我已知晓，开启
  离线连接」/「关闭弹窗」：启动后约 0.8 s 首次提示，之后按
  `deployment.connection_prompt_interval_minutes`（默认 2 分钟）重复；断线立即提示；
  「关闭弹窗」只关当前窗口、间隔后继续提示；选「离线连接」本次运行不再自动提示
  （不写配置），直到成功连接后再次断开才恢复；
- `退出编辑`保留为隐藏 action（暂无业务需求，恢复只需 `setVisible(true)`）。

画布左侧的三个按钮、右上角「楼层 / 模型 / 视角」浮层都已隐藏：楼层入口统一到左侧动作栏，
模型选择与「调整模型位置」不再显示；操作日志不再叠在画布右上角，也不挂「属性」页，
而是改由顶栏「操作日志」按钮打开非模态 AntDialog 浅色窗口（搜索 / 类型过滤 / 自动滚动 /
复制 / 关闭；清空日志入口仅隐藏保留，关闭只隐藏、历史保留）；「车体实时信息」入口在「配置」分组。
原来的“点云来源下拉框 / 避障范围显示复选框”
页头行也已隐藏（控件保留为状态载体；避障仍由左侧栏按钮驱动，点云来源侧栏按钮也已隐藏，
来源固定默认「自动」），菜单栏下方直接是左侧动作栏与画布；独立运行工具时仍使用它自己的
按钮、楼层/模型/视角控件，日志也仍在右上角浮层。原部署主界面的「车体配置」按钮已
`setVisible(false)`（控件与槽保留），该功能入口统一到部署工具页的「配置」分组。

![分组工具栏与左侧动作栏](docs/tool-groups-preview.png)

> 截图：左上/右上/左下/右下分别是站点路线、地图、视图、配置四个分组；顶栏「配置」
> 右侧依次是「切换车体/本机文件」与「保存」，配置组新增「初始化位置」、视图组新增
> 「快速添加站点」。**截图摄于「点云来源」按钮隐藏前；当前视图组不再显示该按钮**；
> **「切换车体/本机文件」按钮现在也默认隐藏**（`deployment.show_file_scope_switch=true`
> 才显示），顶栏只留「保存」。完整单图见
> `docs/tool-groups-station.png`、`docs/tool-groups-map.png`、`docs/tool-groups-view.png`、
> `docs/tool-groups-config.png`（部署工具页实际运行截图）。

画布上的库位站点标签默认只显示站点 ID；把 `display.show_stock_label` 设为 `true` 后才显示
库位名称：库位站点为 `ID(库位名称)`（例如 `N001(Cc5)`），普通站点始终为 `ID(名称)`/`ID`，
名称与 ID 相同或名称为空时只显示一次。库位名称/编号默认不上画布，库位框上方也不画库位名。
标签在**任何缩放级别和窗口大小**下都不隐藏：字号低于 10 px 时按 10 px 绘制，贴到视口
边缘时整体推入视口。文字叠加绘制前会显式关闭 GL 深度/模板/裁剪测试并解绑 VAO，避免
标签被点云或地图几何遮挡而出现“拖动地图时 ID 时有时无”。

### 右侧属性栏与米制标尺

属性栏位于部署工具画布右侧，用可拖动分隔条与画布相连，分为「属性 / 站点 / 路线」三个标签页。

**「属性」页（只读统计）**

- 地图名称、坐标单位、楼层数；
- 全部楼层站点的轴对齐包围盒：宽/高、最小/最大坐标、面积；
- 图元数量：站点、路径、库位、绑定；
- 光标 X/Y（鼠标在画布上移动时实时更新，离开画布显示 `—`）。

数据直接取自工具的内存 `JsonMapWorkspace`（通过 Qt 子对象查找），
因此打开地图、增删改站点/路径、撤销重做后都会实时刷新。按当前界面配置，
地图基本信息不显示版本/分辨率，图元数量不显示区域/地标/反光板/二维码；
「面积」是包围盒面积，不是可通行面积。

**车体实时信息与操作日志（当前入口）**

- 「车体实时信息」在「配置」分组：点击打开声光控制实时状态弹窗，不再显示车体
  位姿。弹窗按截图字段显示连接状态、当前 code、报警等级、状态名称、错误信息、
  配置来源、配置文件和毫秒级接收时间；/signal_controller/active_code 与车体链路
  的新鲜度驱动连接状态，车体声光输出 YAML 在每次打开时异步读取，读取失败不回退
  本机文件。独立运行的 `forklift_nav_deploy` 仍保留原来的位姿弹窗。
- 原画布左下角的圆形「车体实时信息」按钮继续隐藏，避免同一功能出现两个入口。
- 操作日志改由顶栏「操作日志」按钮打开**非模态 AntDialog 浅色窗口**
  （`OperationLogDialog`）：标题/副标题 + `AntInput` 关键字搜索 + `AntComboBox`
  操作类型过滤 +「自动滚动」+ 底部「复制 / 关闭」（清空日志入口按需求隐藏）；日志条目按操作类型着色并显示
  时间、类型徽标、描述与详情。关闭只隐藏窗口，不删除控件/历史；`Ctrl+F` 聚焦搜索框。
- 数据源仍是工具的 `EditorLogWidget`（浅色主题、500 条上限），工具原有 `log*` 调用点
  保持；页面额外在车体侧写入完成后追加“保存车体文件”记录（目标 + 实际写入文件 +
  无变化/冲突/失败说明）。属性页不再承载日志/车体实时信息按钮（页面已隐藏）。
- 「清空」只清日志视图，不影响地图文档或撤销栈；画布右上角不再有日志浮层；
  独立运行 `forklift_nav_deploy` 时仍使用原来的右上深色浮层。

**「站点」页（只读信息 + 操作）**

- 显示当前选中站点的 ID、名称、X/Y/Z、Qx/Qy/Qz/Qw、楼层；ID 永远只读。
- 站点信息默认只读，「只读」状态行右侧提供 `修改` 按钮进入编辑，编辑态在同一位置
  换成 `保存` / `取消`；「已配置属性」并入「站点信息」，
  逐条给出 `修改` / `删除` 按钮，不再使用嵌套菜单。
- `保存` 只把草稿写回内存地图（写盘仍是页面顶部「保存」/ Ctrl+S）。数字框关闭了
  键盘跟踪，且本页按钮一律不抢焦点，所以点 `保存` 前会先提交输入框里未回车的文字，
  楼层等字段不会再被当成「无修改」退回原值；焦点在「站点」页时按 Ctrl+S 会先写回
  草稿，再走与工具栏完全相同的保存链路。
- 「站点操作」全部平铺为功能按钮，不再收进「更多操作」菜单：`删除站点`、
  `删除关联路径`、`修改关联路径`、`修改楼层`（多选）、`创建直线路径`（多选）、
  `创建/编辑曲线路径`（多选）、`按库位 yaw 调整前点`（库位站）、`关联区域`
  （下拉列表：添加到区域 / 从区域移除 / 移除整个区域 / 新建关联区域并添加...）；
  `修改站点属性` 入口已隐藏。
- 「属性操作」把 8 种属性类型全部平铺成添加按钮（动作 / 前置点 / 充电点 / 停止点 /
  识别点 / 对接点 / 等待点 / 库位）。
- 无选中时显示「未选中站点」；多选显示数量并禁用单站点操作，但可批量删除站点、
  修改楼层、创建路径。
- 选中、文档变化、换图通过工具新增的 `selectionChanged` / `documentChanged` 桥接信号刷新；
  属性修改仍复用工具现有实现，不复制站点编辑逻辑。

地图统计、顶栏操作日志窗口与站点页互不影响：站点页的属性修改只改内存文档，
地图统计和画布标记会随之刷新；「清空」只清日志视图。

**「路线」页（站点关联路线 + 全部路线筛选）**

- 有站点选区（单选/多选）时，默认显示所有端点命中选中站点的「关联路线」，多选取并集；
  没有站点选区时显示全部路线。范围下拉框可随时切到「全部路线」，关键字框按路线
  ID/起点/终点/名称/类型/方向过滤。
- 路线页**不再显示楼层筛选下拉框**（按 UI 要求隐藏；控件与筛选代码保留，便于以后恢复）。
  列表始终覆盖当前范围里的全部楼层；需要切换查看楼层时，用左侧「视图 → 楼层」切画布
  （会清空站点选区）。「路线信息」分区按要求整块隐藏（标签与刷新逻辑保留）。
- 列表每项只显示「起点 → 终点 · 方向」；选中一条后，下方「路线属性」用**单一只读文本
  视图**逐行显示该路线已设置的属性。字段按固定顺序连续输出：ID、名称、起点、终点、
  边类型、最大速度、方向、允许旋转、允许车辆、最大加速度/减速度/负载、避障、感知配置、
  禁用传感器、曲线采样间距/控制点，最后是 schema 之外的顶层扩展字段。**不显示模块标题，
  字段/分组之间不插空行，但每行之间额外空出 0.3 倍行距（line-height 130%，自动换行后的行
  同样生效）**；一级字段行顶格。同一字段的多个子项在 1–2 项时
  同行用「、」连接，3 项及以上才让标签独占一行、子项各占一行并在行首空两个全角字符。
  边类型只显示中文名（映射不到的类型回退原 key）；避障的四向距离是「启用避障」的子项
  （四向都有值时逐行），曲线控制点按同样规则展示坐标。**未设置/空值字段不显示**（例如
  名称为空、没有最大负载、没有感知配置或没有曲线时，不出现对应行；未知扩展字段保留
  原键名）。文本可鼠标选中复制，窄面板自动换行、不出现横向滚动条；切换路线即时更新。
- 「路线属性」不提供页内 `编辑` / `保存`，也不再嵌入结构化表单；修改仍走「路线操作 →
  修改路线属性」对话框（与「修改路线」共用 edges.json 写入链路）。
- 「路线操作」提供 `修改路线属性`（复用工具现有的 edges.json 边属性对话框）、
  `编辑曲线路径`（在画布上打开曲线面板并定位到当前路线）与 `删除路线`（确认后走
  工具现有的 `deleteEdges()` 写入/撤销链路）。
- 每次出现非空站点选区（包括重复点击已选中的同一批站点）右侧页签都会自动切回
  「站点」页；清空选区不强制切页。路线页的列表/详情随站点选区、地图文档和换图信号刷新。

**「控制」页（只在控制车辆状态出现）**

- 点击顶栏「控制车辆」成功进入控制态后，右侧页签临时变为「属性 / 站点 / 路线 / 控制」，
  并自动选中「控制」；只有点击「失去控制」、断链或发送失败退出后才移除，恢复进入前
  停留的页签（例如原来停在「站点」就回「站点」）。**失焦、最小化、切换主页面、焦点进入
  输入框、系统卡顿都不会退出控制**：控制器只清空按住的驾驶键并补一帧 `mode=1` 零帧；
  切走部署页时还会暂停键盘驾驶，返回页面后自动恢复。
- **进入控制时自动打开「快速添加站点」**（视图侧栏开关，P 在车体位置加站点）；
  退出控制时恢复进入前的勾选状态。控制中按 **Esc 紧急断开**：立即退出键盘控制、
  补一帧 `mode=0` 零速帧后断开 TCP；之后 WASD/1–5 不再发送点动帧，不自动重连，
  并抑制本次断开的自动「未连接车体」提示（重连成功后再断开才恢复提示循环）。
- 页内「速度」分区设置 W/S 的固定移动速度：
  - 进入控制后设置默认**锁定**（防止驾驶中误改）：移动速度、单位按钮、起升/倾斜
    泵速与隐藏的「门架角度」都不可改；「编辑」可用、「保存设置」置灰。
  - 点击「编辑」后控制器**暂停发送**：先补一帧 `mode=0` 零速（等同失去控制），
    随后停止 20 Hz 定时器与应用级事件过滤；编辑期间不发送任何点动帧。输入框与
    单位按钮解锁，状态行显示“编辑中（已暂停发送）”。**控制态、顶栏「失去控制」与
    控制页签保持不变**。
  - 点「保存设置」把当前速度/起升/倾斜泵速写入控制器，并内部执行一次
    **“失去控制 → 控制车辆”**：补一帧 `mode=0` 零速、再补一帧 `mode=1` 零速，
    恢复 20 Hz 定时器与事件过滤后按新设置发送；随后重新锁定输入，状态行回到
    “设置已生效/设置已保存并生效”。重启期间会清空按键表。重新取得控制失败时
    按正常停止路径退出控制，状态栏显示具体原因。
  - 移动速度：`0 ≤ v ≤ teleop.max_linear_speed_kmh`，且不超过内部硬上限
    `teleop.hard_max_linear_speed_kmh`；单位可切 `km/h` / `m/s`；
    发送时按设定值固定输出（内部 m/s × 3.6 → `twist.linear.x` km/h），第一帧就是
    目标速度，不再逐 tick 斜坡递增；
  - 转向角固定 **90°**（A/D 分别写 `+90° / -90°` 到 `twist.angular.z`，单位 rad），
    控制页不再显示「转向角度」行；
  - 起升泵速 / 倾斜泵速：0–100% 输入（请求值，0 = 不动作），默认取配置 50；
  - 「门架角度」是**可填具体角度值的输入框**，当前整行（label + 输入框）**暂时隐藏**，
    控件和数值保留、没有删除；只在按住 `0`/`5` 回零（`tilt=TILT_ZERO`）或松开进入
    固定角度（`tilt=TILT_STOP`）时读取一次该值并缓存，编辑本身不会实时生效。
    当前 `KeyboardControl` 没有角度字段，该值不随点动帧发送；`0/5` 键原有的 `tilt`
    命令不受影响。隐藏行可通过 `setTiltAngleRowVisible(true)` 恢复显示；
  - 编辑态可直接点击数值框输入，按 `Enter` 或点击画布后键盘焦点恢复；输入框
    获得焦点不会退出控制，只是暂时收不到驾驶键；
  - 修改立即写入 `TeleopController`；暂停发送期间只更新限值，保存重启后按新值发送。
- 「编辑」按钮位于「保存设置」左侧；状态行显示“设置已生效 / 已暂停发送（失去控制）：
  修改后点击「保存设置」恢复控制 / 设置已修改，点击「保存设置」保存并恢复控制 /
  设置已保存并生效 / 保存失败：原因”。“编辑”“保存设置”、速度、单位按钮、
  门架角度都有 tooltip。
- 控制页顶部的操作说明与底部的速度上限/泵速说明默认**隐藏**（控件与动态文案保留），
  不再占用侧栏空间；各按钮和输入框的 tooltip 仍然可用。
- 速度上限与默认泵速来自 [`ant_ui.json`](./ant_ui.json) 的 `teleop` 段：
  - `hard_max_linear_speed_kmh` 是客户端内部硬上限，默认 **6.5 km/h**、允许
    0.1–6.5；配置只能调低、不能超过 6.5，控制页可选速度会被它夹取；
  - `max_linear_speed_kmh` 是控制页默认/可选最大速度（默认 1.8 km/h、50%/50%
    为泵速默认），不能超过内部硬上限；
  - 配置值非法时回退默认，超出范围会夹取。改配置文件后需重启；「保存设置」
    只对本次运行生效，不写回 `ant_ui.json`。
- 发送到车体的 `twist.linear.x` **固定为 km/h**（内部 m/s × 3.6），
  `twist.angular.z` 是转向角 rad；`mode/lift/tilt` 为 `warehouse_msgs/KeyboardControl`
  的 uint8 枚举，另发 `lift_speed_percent`/`tilt_speed_percent`。界面单位只影响显示/输入。
- 「运行数据」显示发送意图：行进方向（前进/后退/静止）、当前转向（左转/右转/直行）、
  起升状态（上升/下降/保持）、倾斜状态（前倾/后倾/回零/停止）和当前动作；
  不再显示线速度数值和转向角度数值。它是发送给车体的请求值，不是底盘实测反馈。
- 编辑态移动速度、起升泵速、倾斜泵速、门架角度四个输入框可点击聚焦（`ClickFocus`，
  门架角度行当前隐藏）；「编辑」「保存设置」按钮和单位按钮保持 `NoFocus`，不抢画布
  键盘。单位切换只改显示，不改变实际速度，也不会重复发速度设置信号。
- **窄侧栏自适应（同「路线」页）**：状态行与各项输入共用 `QFormLayout`
  （`AllNonFixedFieldsGrow` + `WrapLongRows`）。280px 侧栏（`station_route_panel_width`
  的默认值）下，标签 + 字段放不下时整行自动换到标签下一行，字段占满整行；
  「移动速度」这一行放不下“数值框 + km/h + m/s”时，两个单位按钮自动换到数值框
  下一行并靠右（数值框独占整行），所以 3.00 km/h 的文字和单位按钮都不会被右边缘
  裁掉。编辑态的「编辑中（已暂停发送）」按单行文字宽度把整行换到「控制状态」下方，
  字号放大到单行都放不下时再在字段列内 `wordWrap` 折行；出现竖向滚动条（宽度
  270px 左右）时同样不会撑破内容宽度。字号 12/14/16 的放大场景也不裁字。
  回归用例：`JsonEditorPage.TeleopControlPageFitsNarrowSidebar`。

画布上方与左侧是**米制标尺**：主刻度按 `1/2/5 × 10^n` 自动选择（目标间距约 80 px），
每格再细分 5 个次刻度；平移、缩放、窗口尺寸变化都会重绘。
刻度数值取标尺所在画布边缘的世界坐标（上标尺取顶边的 X、左标尺取左边的 Y），
因此**透视视图和 Alt+左键平面旋转之后仍然有刻度**，不会留下空白底条；
旋转时左上角 `m` 会显示当前角度（如 `m·20°`，透视显示 `m·3D`），把画布拖回
0° 附近（±1°）松手会自动吸附回正。旋转接近 90° 时某一世界轴与标尺几乎平行，
该标尺退化为米制比例尺（主刻度形如 `10 m`），仍然有刻度可读。
**双击标尺或右键「复位画布旋转」**可立即把旋转角归零；光标蓝色指示线只在
俯视正交且未旋转时显示（其余状态标尺按边缘取值，线和指针不重合）。

### 为什么这样能"完全复刻"

与 rviz 有冲突的只有**渲染后端**，不涉及界面：

| rviz 侧 | ant_ui 侧 | 处理 |
|---|---|---|
| `RvizEmbedWidget`（rviz/Ogre/TF/`*.rviz`） | `GlMapView`（Qt + OpenGL 3.3） | `tool_shim` 提供同名同命名空间替身，18 个方法、12 个信号签名不变；内部托管 `GlMapView` |
| `PointCloudManager`（PCL） | `view::loadPointCloudFile`（自研 PCD/PLY） | 替身只保留 `instance()`/`setCurrentFloor()` |
| `EditorPointCloudController`（PCL + OpenCV 出图） | 自研解析 + `QOpenGLWidget::grab()` | 替身实现同名方法 |
| `ros::Publisher` 发 Marker | `MarkerSink` 进程内转发 | 三个话题分三层存：`map→Base`、`overlay→Overlay`、`curve_preview→Preview` |
| `ros::Subscriber` 订阅 `/current_pose` | 协议收帧（v1/v2）→ 进程内 pose sink | compat 提供最小 `Subscriber`；页面 `setVehiclePose()` 推动 |
| 程序化打开目录（工具只有弹框） | — | 工具侧**只增不改**一个公开方法 `JsonEditorWidget::loadDirectory()` |

### ant_ui 的渲染实现（不是 rviz）

| | 部署工具（`forklift_nav_deploy`） | ant_ui |
|---|---|---|
| 画布控件 | `RvizEmbedWidget`（`rviz::RenderPanel`） | `GlMapView`（`QOpenGLWidget`） |
| 图形 API | Ogre3D，经 rviz 的 `VisualizationManager` | **OpenGL 3.3 Core**（`QOpenGLFunctions_3_3_Core` + 自带 GLSL） |
| 坐标/相机 | rviz `ViewController`（`TopDownOrtho`/`XYOrbit`） | 自研 `Camera`（正交/透视，屏幕↔世界换算，滚轮以光标为锚缩放，Alt+左键平面旋转） |
| Marker 来源 | `ros::Publisher` → rviz 订阅 | 工具仍在 `publish()`，compat 把 `MarkerArray` 直接送进 `MarkerSink` |
| Marker 存储 | rviz 内部按 `ns+id` 维护 | `MarkerStore`（同样 ADD/MODIFY/DELETE/DELETEALL 增量语义，底图/叠加/曲线预览三层） |
| 球/方块/箭头 | Ogre Mesh | 实例化渲染：球、立方体、圆柱、圆锥各一套 VBO，一次 `glDrawElementsInstanced` |
| 方框集合（对接点 `CUBE_LIST`） | Ogre 批量立方体 | `MarkerStore` 把每个 `point` 展开成一个 `BoxInstance`（保留逐点颜色与 alpha），半透明橙色方框因此能在画布显示 |
| 三角形集合（文字箭头、库位面） | Ogre ManualObject | `GL_TRIANGLES` + 逐顶点颜色 |
| 线 | Ogre 线段（线宽取 `scale.x`） | **展开成四边形**（[line_geometry.h](./include/ant_ui/view/line_geometry.h)）：世界线宽 → 两个三角形，`minWorldWidth` 保证全景 ≥1.2 px |
| 文字（站点 ID/名称） | `TEXT_VIEW_FACING` + Ogre 字体 | `QPainter` 叠加（`drawTexts`），因此文字永远是清晰 2D；任何缩放下都显示，最小 10 px |
| 站点标识图标（停止点/充电点） | 另发 `json_v2_editor_station_icons` 的 `TEXT_VIEW_FACING` 请求，pose 在站点位置正上方（独立 rviz 下显示 `CHARGE`/`STOP` 文字） | `MarkerStore` 按 marker id 把图标并入同 id 的站点标签并保留图标锚点；`drawTexts` 在站点位置正上方一点点用 `QPainter` 画矢量图标（充电=绿底闪电、停止=红底八边形「停」，颜色取 `charge_color`/`stop_color`），标签整体上移让位；站点本体仍是普通球 |
| 点云 | rviz `PointCloud2` Display + PCL | 自研 PCD/PLY 解析（`DATA ascii` / `binary` / `binary_compressed` 均支持，后者内置 LZF 解压）+ `GL_POINTS`（默认单色 #55aaff；可在设置 → 主题改为单色/高度渐变/跟随画布） |
| 抗锯齿 | Ogre MSAA | QOpenGLWidget 的 FBO 4× MSAA（`QSurfaceFormat::setSamples(4)`）；`paintGL()` 原生绘制前每帧 `glEnable(GL_MULTISAMPLE)`（QPainter 会把它关掉）；导出 FBO 显式请求同档 MSAA |
| TF | 完整 TF 树 | 无 TF：车体位姿由协议 `/current_pose` 直接驱动 |

> 所以同样是 `visualization_msgs::Marker`，**语义相同、像素结果取决于各自的绘制规则**。
> 之前"箭头过大 / 线只有 1px"的根因就在这里：`scale.x` 被忽略、箭头外径用的是工具里
> 也没人看的默认值。现在两边的比例已按截图对齐（见下节）。

因此下面这些能力**是工具的行为本身**，不是仿写：

| 能力 | 说明 |
|---|---|
| 打开 / 保存 / 另存为 | JSON v2 六个文件（zip 内平铺）；保存前自动校验；部署工具页每次先选「车体 / 本机」，最终只落盘一个 `.zip` 压缩包 |
| 撤销 / 重做 | 工具的 `QUndoStack`（每一步一条记录） |
| 站点 | 添加（**车辆位姿 / 批量 / 手动点击**三种）、拖动、整体移动、旋转、改名、楼层、XYZ/朝向 |
| 路径 | 直线路径、**曲线路径**（控制点、二次编辑、采样间距）、类型/限速/方向、批量修改 |
| 区域 | 由选中站点创建、加入/移出、移除整个区域 |
| 属性与绑定 | 充电/检测/连接/停止/等待/车位；**完整 JSON 记录**可编辑 |
| 选择 | Ctrl 单击逐个多选、**Ctrl+拖动框选**、框选**整体旋转** |
| 测量 | 标尺测距（`M`） |
| 虚拟路径 | 方向循环（`Shift`）、提交（`Tab`）、预览 |
| 搜索定位 | 名称/ID 过滤，双击居中 |
| 右键菜单 | 工具的**全套菜单**（删除入/出站路径、修改、属性操作、关联区域、路径操作、选择性删除…） |
| 显示 | 楼层切换、俯视/透视、定位车体（未连接车体时点击只弹连接提示、不移动相机；已连接后有位姿优先车体位置）、导入地图后自动居中取景（有位姿时优先车体）、避障范围虚线预览、车体实时信息（配置分组）、操作日志（顶栏按钮打开 Ant 浅色非模态窗口：搜索/类型过滤/自动滚动/复制；清空按钮隐藏保留） |
| 车体联动 | `/current_pose` 画车体并驱动"基于车辆位姿添加站点"；可从车体读写地图（协议 v1.2 文件服务；单个 zip 写入，带哈希冲突检测） |

### 话题订阅（`ant_ui.json` 的 `topics` 模块，方案 3）

网关负责发现并接收车体上的全部话题，软件侧只用一份配置决定"我要哪些"，
**没有任何话题操作界面**。`topics` 模块示例：

```json
"topics": {
  "version": 1,
  "mode": "list",
  "topics": [
    { "name": "/task/*", "rate_hz": 5 },
    { "name": "/current_pose" }
  ]
}
```

- 精确名或 `/task/` 后接 `*` 的前缀模式；新增话题落在已声明的前缀下**无需改配置**；
- 没有该模块、或 `mode:"all"` = 全收；`topics` 为空数组 = 一条都不收；
- `display.pages` 禁用的页面，其专属规则（`/calib/*`、`/tool1/*`、`/tool2/*`、
  `/chassis/*`、`/nav/*`、`/map/*`、`/current_pose`、`/ant_ui/pointcloud`）
  不会下发；全部被过滤时发一条永不匹配的占位规则，避免网关把空列表当成全收；
- 路径优先级：`--topics-config <文件>` > `--config <文件>` >
  程序目录/当前目录/用户配置目录的 `ant_ui.json`（有 `topics` 段时）；旧 `topics.json` 不再读取；
- 只有网关 pong 声明了 `dynamic-topics` 能力才会下发订阅，旧网关不受影响。

完整示例见 [ant_ui.json](ant_ui.json)，协议细节见 [协议v1规范.md](docs/协议v1规范.md) §5.6。

### 车体文件路径（content.mode:"file"）

车体也可以只发路径（大文件不必塞进帧里）：

```json
{"topic":"/ant_ui/pointcloud","op":"publish",
 "msg_type":"ant_ui/PointCloud",
 "content":{"mode":"file","filepath":"/home/robot/work/MAPS/a.pcd"}}
```

路径是**车体侧**的绝对路径（或相对 `fs_root`）：ant_ui 读到 `content.mode == "file"`
后取 `content.filepath`，通过文件服务分块异步读取。读取失败（`sandbox-violation`、
不存在、超时）只记日志，不会清空现有点云或断链。

### 右键菜单跟随鼠标指针

`GlMapView` 实现 `contextMenuEvent()`，直接用 **Qt 给的 `globalPos`**
（`contextMenuRequested(worldPos, globalPos)`），替身原样转发给工具的
`showMapContextMenu(world, globalPos)`。因此：

- 菜单项贴着**指针**弹出，不再有 `mapToGlobal` 二次换算的偏移；
- 右击后轻微抖动（旧实现在松开时判定，超过 ~10 px 就吞掉菜单）不会让菜单消失；
- 有自动化用例覆盖：`GlMapView.ContextMenuUsesQtGlobalPosition`、
  `CanvasShim.ForwardsContextMenuGlobalPosition`。

### 快捷键与画布手势（工具 `EditorActionSet` 原表 + 画布旋转）

| 键 | 动作 |
|---|---|
| Ctrl+O / Ctrl+S / Ctrl+Shift+S | 打开 / 保存 / 另存为（Ctrl+O 先选来源；保存/另存为每次选车体/本机与文件名，只写一个 `.zip`） |
| Ctrl+F | 搜索定位 |
| Ctrl+Q | 标尺测距 |
| Ctrl+Z / Ctrl+Y / Ctrl+Shift+Z | 撤销 / 重做 |
| Delete | 删除选中 |
| Esc | 取消当前工具 / 清空选择；**控制车辆时改为紧急断开（退出控制、补零速帧并断开连接）** |
| 方向键 / Ctrl+方向键 | 微调 0.05 m / 沿车头前后 0.05 m |
| A / D | 控制车辆时：转向 +90° / -90°（写入 `KeyboardControl.twist.angular.z`，单位 rad；松开 0°）；非控制态仍为逆时针/顺时针旋转 5° |
| P | 快速添加站点（视图侧栏「快速添加站点」开启后，在车体位置添加站点；进入控制车辆时自动开启） |
| W / S | 抬升 / 下降 |
| 1 / 2 | 控制车辆时：起升上升 / 下降（`lift=RAISE / LOWER`，松开 `HOLD`） |
| 3 / 4 | 控制车辆时：倾斜后倾 / 前倾（`tilt=TILT_BACKWARD / TILT_FORWARD`，松开 `TILT_STOP`） |
| 0 / 5 | 控制车辆时：门架回零（`tilt=TILT_ZERO`，松开 `TILT_STOP` 固定当前角度） |
| Shift / Tab | 循环虚拟路径方向 / **Tab 立刻连成直线路径** |
| Ctrl+左键 | 逐个多选站点（"自定义选择"） |
| **Alt+左键拖动** | **平面旋转画布**：俯视视图绕视图中心转（0.4°/px，拖右 = 顺时针）；透视视图只改 yaw、不改俯仰 |

> **Alt+左键**是画布旋转手势，不是站点旋转：它不改变任何站点数据，也不进撤销栈，
> 只改相机；拖完松手不会产生选中/取消选中。`Ctrl+左键`（框选）优先于 `Alt+左键`。
> 标尺在旋转状态下仍显示刻度（数值按画布边缘取值），松手时 0°±1° 会自动吸附回正；
> 双击标尺或右键「复位画布旋转」可立即归零（见上文）。
> 旋转角属于相机：俯视↔透视切换、切楼层、重新取景都不会清零，切回俯视后保持。

> **路径编辑期间 `Ctrl+左键` 暂时让位**：曲线路径面板打开时，`Ctrl+左键拖拽`优先拖拽控制点，
> 不再启动框选；`Ctrl+左键单击`切换站点仍保留。确定/取消面板后框选恢复。

> **Tab 是"快速连线"键**：选中 ≥2 个站点后按 Tab，工具立刻按选中顺序（沿走向）建立
> 直线路径，方向取当前虚拟方向（`Shift` 可循环）。这是 `forklift_nav_deploy` 里的原有
> 快捷键，ant_ui 保持同一行为。
>
> 注意：Qt 的 `QWidget::event()` 会在 `keyPressEvent` 之前把 Tab 拿去切换焦点，
> 因此画布替身的 `eventFilter()` **先**截获 Tab 再 `emit keyPressedSignal()`，
> 与 rviz 版实现（在渲染面板上截获）语义一致。用例覆盖：
> `CanvasShim.ForwardsTabKey`、`JsonEditorPage.TabCreatesStraightPathsBetweenSelectedNodes`。

> **菜单栏「快捷键」**：和「设置」一样是**直接点击**的入口（不是下拉菜单），点击打开只读的
> 「快捷键一览」窗口：31 行 × 5 列（分组/动作/快捷键/生效位置/条件与让位），搜索框用开源组件
> **AntInput**（输入框内嵌放大镜按钮，点击/回车触发搜索、Esc 清空），可按分组过滤；数据行
> 白/浅黄隔行交替（首行白色，筛选后按当前可见行重新起算）。
> 窗口非模态、不注册任何快捷键。完整清单、让位关系与实现说明见
> [docs/shortcuts.md](../../docs/shortcuts.md)。

> 页面不可见时快捷键自动停用（`deactivateSession()`），避免在其它页签误触。

### 显示调整（在 ant_ui 里做的可读性调整）

这些是**颜色/尺寸**层面的微调，改在工具的 Marker 生成器里，因此工具自身也同步生效：

| 项 | 原来 | 现在 | 原因 |
|---|---|---|---|
| 选中站点高亮 | 直径 0.5 的纯红球（`1,0,0`，不透明） | 直径默认 `2.5 ×` 站点直径（站点 0.12 时为 0.3）、`(0.90,0.18,0.12)`、α=0.95；大小可用 `ant_ui.json` 的 `display.selection_size` 调整 | 0.5 的球比站点球（0.12）大 4 倍，会盖住相邻站点、路径与库位 |
| 框选整体旋转 · 原位置预览点 | 直径 0.32 的**艳蓝**球 + 0.6 长箭头 | 直径 0.18 的**灰色**球（`0.62`，α=0.55）+ 0.45 箭头 | 预览点只是"参考位置"，不应抢主视图 |
| 库位（stock）填充 | `(0.08,0.42,1.0)`，α=0.28 | `(0.55,0.78,1.0)`，α=0.18；描边 α=0.85 | 深蓝大面积铺在路面上，站点/路径看不清 |
| 下拉框 | 系统浅色（与深色画布不一致） | 深灰底 `#3a3a3a` + 深色下拉列表 | 页面级样式，工具内所有 `QComboBox` 统一生效 |
| 「调整模型位置」按钮 | 系统浅色 | 与下拉框同色 | 紧邻下拉框，浅色块突兀 |
| 路线线宽 | 0.05 m；渲染层还固定 1 px | **0.024 m**（= 0.20 × 站点直径）；渲染层把线**展开成四边形**，并保证 ≥1.2 px | 比例按部署工具实测；忽略 `scale.x` 会让放大后线仍是 1 px |
| 方向箭头 · 外径 | 0.275 m（站点球的 2.3 倍） | **0.130 m**（= 1.08 × 站点直径） | 与工具截图逐像素测量一致 |
| 方向箭头 · 长度 | 0.275 m | **0.101 m**（= 0.78 × 外径） | 同上 |
| 方向箭头 · 箭体 | 0.05 m 独立圆柱 | **不单独画**（`kDirectionArrowShaftWidth = 0`） | 路线四边形本身就是箭体，等宽由几何保证；曲线段也不再发零宽箭体线段（否则画布会回退到 0.05 m 默认线宽） |
| 小箭头 | 一直画 | 头部 < 3 px 或长度 < 6 px 时**隐藏** | 缩到全景时箭头会退化成线上的噪点 |

**尺寸从哪来**：对用户提供的部署工具截图做像素测量（629×163）：

| 量 | 像素 |
|---|---|
| 路线宽 | 6 px |
| 站点绿球直径 | 29–30 px |
| 箭头最大宽度 | 32 px |
| 箭头长度 | 25 px |

→ `路线/站点 = 0.203`、`箭头外径/站点 = 1.085`、`箭头长度/外径 = 0.781`。
代码里全部由 `kNodeMarkerDiameter` 派生，改站点大小会自动跟随；选中高亮球默认也按
`2.5 × station_size` 跟随，若显式写入 `selection_size` 则以配置值为准。

> **箭体为什么是 0**：路线按世界线宽展开成四边形后，它本身就是箭体。
> 再画一根独立圆柱只会在拐角/缩放处露出错位，因此只画三角头。曲线段同理：
> 零宽 `LINE_LIST` 会被画布当成“未设置线宽”回退到 0.05 m，所以曲线箭头不输出箭体线段。

> **为什么线不用 `glLineWidth`**：OpenGL 3.3 Core 里 `glLineWidth > 1` 是弃用/受限特性，
> 多数驱动把宽线按**无抗锯齿**光栅化（即使开了 MSAA）。`line_geometry.h` 把每段线
> 展开成两个三角形：MSAA 对三角形边缘完全有效，线宽也不再受
> `GL_ALIASED_LINE_WIDTH_RANGE`（通常 1–10 px）限制；`extendCap` 还顺手补掉拐角缺口。

> **线条平滑**：QOpenGLWidget 的 FBO 开了 4× MSAA，线段是三角形所以 MSAA 对边缘生效；
> 不再需要 `GL_LINE_SMOOTH`（它只对 `GL_LINES` 有效，且与 MSAA 同开会发暗）。
> 但 QPainter 的 GL 引擎会关闭 `GL_MULTISAMPLE`，`beginNativePainting()` 只切回原生
> 绘制、**不恢复 GL 状态**，因此 `paintGL()` 每帧在原生绘制前都要
> `glEnable(GL_MULTISAMPLE)`；漏掉这一句时 FBO 虽有 4× 样本，路线仍按单采样光栅化
> （表现为线条硬台阶）。离屏导出的 FBO 也不能用 `context->format().samples()`：
> QOpenGLWidget 会把上下文格式的 samples 清成 0（样本数只在请求格式里），必须用
> `kCanvasMsaaSamples` 显式请求同一档样本数。

> 半透明要真的看得出来，前提是 GL 混合状态正确：`QPainter::beginNativePainting()`
> **不会**替调用方恢复 GL 状态，所以 `paintGL()` 每帧开头重新声明
> `GL_BLEND / blendFunc / depthMask / depthTest`。此前只有 `initializeGL()` 设了一次，
> 画过文字后混合就被破坏，库位填充会被画成不透明。

### 下一阶段

W0–W5 已完成；W6 的任务拆解与落点在总计划的
[附录 N：下一阶段（W6）启动包](/home/dry/plan/2026-11-16-ant_ui跨平台与集成架构方案.md)：

| 编号 | 任务 | 状态 |
|---|---|---|
| N0 | 版本标记 + 依赖清单固化 | ✅ 完成（不建 git 仓库，改为文档固化，见 [docs/阶段B自检.md](docs/阶段B自检.md) §4） |
| N1 | 车体 STL/PNG 显示 | ✅ 完成（`src/view/stl_mesh.cpp`、`src/view/vehicle_image.cpp`；STL 6 项 + PNG 10 项几何/配置/中心红点测试） |
| N2 | 车体外部点云接线 | ✅ 完成（`/ant_ui/pointcloud`，`data`/`file` 两种载荷） |
| N3 | 性能（1 万站点 ≥ 50 FPS） | ✅ 完成（见下节「性能」） |
| N4 | HiDPI + 上下文丢失恢复 | ✅ 代码就绪（DPR 变更重算、上下文重建复位）；观感待真机 |
| N4b | 断网补存 | ✅ 完成（`pending-upload.json` + 重连自动补传） |
| N5 | Windows 真机验收 | ⬜ 待真机打勾（打包/安装脚本已就绪，清单见 [docs/Windows部署与验收.md](docs/Windows部署与验收.md)） |

阶段 C（= W6）的逐项取舍与证据见 [docs/阶段C验收.md](docs/阶段C验收.md)。

## 性能（W6 / N3）

判据与脚本：`./tools/perf_check.sh`（门 1 无显示器即可跑；门 2 需 `DISPLAY`，
以"纯绘制耗时"为准，因为帧率会被合成器钳在 ~46 FPS）。
数据来自 `ant_ui_render_bench`（Release，1 万站点 + 1.5 万路径 + 1 万标签，1600×1000）：

| 阶段 | 改动前 | 改动后 | 说明 |
|---|---|---|---|
| 每帧实例数组（球/盒/箭头矩阵构造） | 每帧重建 | **仅图元或缩放变化时重建** | 静止帧零开销 |
| 文字排版（10000 条，可读缩放） | 每帧全量：**31 ms** | 冷 7.4 ms / **热 0.035 ms** | 尺寸缓存（字号+文本）+ 按字号分桶 |
| 文字排版（全景，全部标签保留） | 全量 31 ms | **热 ~0.04 ms** | 仍走字号缓存；不再裁掉小字标签 |
| 线四边形展开（1.5 万条） | 1.1 ms | 1.1 ms（本就轻） | 保留；相机不变时不重做 |
| 文字实际绘制（QPainter，117 条可读） | — | 2.1 ms | 每个字号只 `setFont` 一次 |
| 文字实际绘制（QPainter，全景 1 万条） | 原为 0（字高 <7 px 被裁掉） | 新增，见基准输出 `[bench] 全景 QPainter 文字…` | ID 始终显示后无法再省这笔绘制 |
| 静止帧 CPU 合计（不含 QPainter 栅格化） | ~31 ms（≈32 FPS 上限） | **0.037 ms** | 仅指排版/布局；全景文字绘制成本另计 |
| 最坏单帧（图元重建+缩放+首帧文字） | — | 25 ms | 仅发生在编辑/缩放那一帧，无 >100 ms 卡顿 |

> **行为变更（2026-11-22）**：站点 ID 不再因缩小而隐藏。任何缩放下都绘制，
> 字号夹在 10–96 px；仅空文本和视口外标签被忽略。代价是全景下 `QPainter`
> 要绘制全部可见标签（1 万站点时明显高于“裁掉小字”的旧路径），因此
> “1 万站点 ≥50 FPS”只对不含文字栅格化的 CPU 侧排版成立。
> 若后续必须优化，请做文字缓存/合批，不要重新隐藏站点 ID。

### 与工具的差异

| 项 | 说明 |
|---|---|
| TXT ↔ JSON 切换按钮 | 不提供（TXT 链路已废弃） |
| 工具菜单栏 | 部署工具页最顶部是 `deployToolMenuBar`：栏内有站点路线/地图/视图/配置四个分组入口（分组间分隔线、当前分组高亮），配置右侧是「切换车体文件/切换本机文件」（默认隐藏，`deployment.show_file_scope_switch=true` 才显示）、「控制车辆/失去控制」、「定位车体」（未连接车体时点击只弹连接提示、不移动相机；已连接后有位姿优先车体、无位姿按当前楼层地图取景）、「保存」（打开地图后启用；保存/另存为成功后若当前楼层有编辑点云图，会先报保存状态再提示另存 PNG）及「图标调整」（保存右侧，默认隐藏，`deployment.show_vehicle_icon_adjust=true` 才显示；旋转/前后左右微调车体 PNG 图标，仅当前会话显示，不改位姿或地图）；「控制车辆」点击后按钮变为「失去控制」，W/S 前后（固定设定值，发送 km/h）、A/D 转向 ±90°（`angular.z` rad）、1/2 起升、3/4 倾斜、0/5 回零，右侧「控制」页默认锁定速度/泵速，点「编辑」暂停发送后可改，「保存设置」内部重启一次控制并恢复发送，再次点击立即停发并补一帧 `mode=0` 安全零帧；进入控制时快速添加站点自动打开（P），按 Esc 紧急断开（退出控制、补零速帧并断开 TCP），失焦/切页不退出控制，只清键补零并暂停键盘输入，**只有已连接车体才进入控制**，未连接时点击只提示并回滚，不缓存按键、不在重连后自动补发；未点时**不发送任何点动数据**；客户端不判断车体手动/急停/故障，由网关与车体处理。组内动作在下方左侧 `deployToolSidebar` 中按顺序排列（站点路线：添加站点/添加直线路径/添加曲线路径/对齐站点；地图：导入地图/导出地图/导入点云（PCD/PLY 或 PNG+JSON）/橡皮擦（默认隐藏，`deployment.show_eraser=true` 才显示）/导出点云（默认显示，`deployment.show_export_image=false` 可隐藏；点击锁定当前画布范围后按 1 m = 80 px 重绘并裁切，点云栅格图入口已隐藏）；视图：楼层/避障/快速添加站点（点云来源按钮已隐藏，来源默认「自动」）；配置：车体配置/初始化位置）。侧栏按钮为图标在上、文字在下（图标边长由 `display.icon_size` 决定，缺省/0/非法 = 36px；顶栏见 `display.toolbar_icon_size`，缺省/0/非法 = 44px），侧栏默认固定 80px 宽（可由 `display.sidebar_width` 在配置文件中调整；不提供拖动调宽）；「定位车体」有车体位姿（`/current_pose`）时以车体位置为中心放大取景，无位姿时以当前楼层地图站点包围盒为中心，点云不参与。画布左上角常驻连接状态角标（未连接 = 红图标 + 「未连接车体」，已连接 = 只显示绿图标）；画布原按钮与右上楼层/模型/视角浮层隐藏，左下「车体实时信息」按钮隐藏，入口移到「属性」页底部、操作日志上方；工具左上面板在嵌入页隐藏，独立工具的其它入口保持原样（仅「车体配置」按钮改为隐藏，入口统一到本页「配置」分组） |
| 「退出编辑」 | 入口已隐藏（QAction 保留、信号仍在，暂无业务需求；恢复只需 `setVisible(true)`） |
| 车体 STL/PNG 显示 | 已实现（N1）。默认 `display.vehicle_display_mode=png` 用内置图片；改成 `stl` 后按 `ant_ui` 的轮组锚点规则把叉臂轮组中点对齐 base_link（工具仍按包围盒居中）；另有“面数 >20 万时拒绝并提示抽稀”（工具会硬画）的差异 |
| 车体外部点云 | 已接线（N2）：`/ant_ui/pointcloud`，`同时` 模式外部+导入叠加 |
| 断网保存 | 额外能力：失败时暂存并重连补传（工具直接报错） |

## 阶段 A：ROS 隔离与协议统一（已完成，待验收）

车体侧用**已有的** `forklift_bus_gateway` 作为唯一 ROS 隔离层，笔记本 `ant_ui` 以
**客户端**身份连它取数。协议只有一份：见 [协议v1规范.md](./docs/协议v1规范.md)。

> **协议 v2（同端口三条连接 + 16 字节头 + channel 1/2/3）是默认标准**：
> **默认 `v2`**：直接建立三连接；连到旧 v1 网关（不推 v2 帧）时收到 v1 帧会
> 立即回退单连接，或主连接连续断链 3 次后回退，并在通讯日志写明原因。
> 新版网关的 pong 在 v1 连接上也会声明 `v2-multichannel`，所以 `auto` 仍可用：
> 先 v1 连、再升级三连接。可用 `ant_ui.json` 的 `protocol.mode`
> （`v2|v1|auto`）或 `--protocol-v2` 选择；旧版 `protocol/mode` QSettings
> 开关仍兼容，但只在没有配置文件时生效。
> 设计与当前实现进度见 [docs/同端口三连接16字节方案.md](./docs/同端口三连接16字节方案.md)。
>
> **可现场修改的配置**：统一配置 `ant_ui.json` 的 `protocol` 模块
> （程序目录/当前目录/用户配置目录），也可用 `--protocol-config <文件>` 或
> `--config <文件>` 指定；包含 `mode`、`heartbeat_enabled`（心跳总开关，
> 默认 `true`；`false` = 不发 ping、不按 pong 超时判失联，用于兼容不回 pong 的
> 旧车体。关闭后拿不到 pong 里的能力位，因此不会自动升级 v2、不会下发
> `topics` 订阅，车体文件服务按"不支持"处理）、
> `heartbeat.period_ms`/`lost_after_ms`/`degraded_after_ms`（默认 2000/6000/3000；
> 高延迟现场按文件里的“高延迟参考值”放宽到 12000）、
> `fallback_to_v1`、`file.chunk_bytes`/`window`、超时和每通道单帧上限。
> 示例见根目录 [ant_ui.json](./ant_ui.json)。优先级：
> `--protocol-config` > `--config` > 程序目录 > 当前目录 > 用户配置目录 >
> 内置默认值；旧 `protocol.json` 不再读取。
> 支持 `//` 行注释与 `/* */` 块注释（与 `display` 模块一致），
> 字段旁可直接写说明，解析前自动剥离。
>
> **服务端监听端点**也在 `protocol` 模块里（`server` 段），改 IP/端口不用重编译：
> `server.bind` 默认 `0.0.0.0`（全部网卡；写 `"*"`/`"all"`/`"auto"` 等价，写具体
> 网卡 IP 则只监听该网卡，写 `127.0.0.1` 只接受本机连接）、`server.port` 默认
> `9201`、`server.advertise_ip` 是协议调试台「服务端：监听 x:x（全部网卡）」里
> 显示的 IP（只影响提示文案，留空 = 自动探测本机网卡，会跳过 WSL/Hyper-V、
> VMware、VirtualBox 等虚拟网卡与 `169.254.x.x` 链路本地地址）。配置文件优先于
> 程序里记住的上次设置；「设置 → 网络 → 本机监听」里的修改保存后立即生效，
> 但 `ant_ui.json` 写了 `protocol.server` 时下次启动仍以文件为准；
> `--listen <端口>` 只覆盖端口、不覆盖监听地址。

### 启动顺序

```bash
# 1) 车体：起网关，默认监听 0.0.0.0:9100
#    车体只装了网关（没有 forklift_nav_deploy / 编辑器 / ant_ui 源码）时用这个：
roslaunch windows_bus_gateway windows_bus_gateway.launch
#    或一键脚本（会自动拉起 roscore，并带 status / logs / check）：
#      ./tools/windows_bus_gateway_ctl.sh start
#    只有在本机用仓库内的开发版联调时，才用：
#      roslaunch forklift_nav_deploy bus_gateway.launch

# 2) 笔记本：连车体（可写进桌面快捷方式）
rosrun ant_ui ant_ui --connect 192.168.1.100:9100

#    也可以启动后在菜单「车体文件 → 连接IP…」里填地址（会记住上次）
```

状态栏会显示：`192.168.1.100:9100 · 正常 · RTT 3/12 ms · 抖动 2 ms`。
断线（含**拔网线造成的半开连接**）默认 6 s 内变红并自动重连；高延迟现场可用
`ant_ui.json` 的 `protocol.heartbeat` 段放宽窗口（见 [现场高延迟稳定方案](docs/high-latency-runbook.md)）。

### 高延迟链路（现场 RTT 100–300 ms）

先按 [现场高延迟稳定方案](docs/high-latency-runbook.md) 处理 Wi‑Fi 省电、2.4GHz/AP 中继或改有线；
若链路无法再优化，按 `ant_ui.json` 里 `protocol` 模块的“高延迟参考值”改
`heartbeat`/`file`（心跳窗口 12 s、文件超时 15 s/180 s、分块 256 KiB），并用
`powershell -ExecutionPolicy Bypass -File .\tools\link_check.ps1` 采集 `link_report.txt`。
**默认配置仍是 2 s/6 s**，没有启用该文件的现场行为不变。

上位机侧的线程/队列/模块契约见 [全局非阻塞架构](docs/非阻塞架构.md)：
收帧解析、base64 解码与日志批量处理都已移出 GUI 主线程，模块只接收合并后的
`UiFrame`；默认队列有界，满时丢弃最旧并计数。


### 一键验收

```bash
cd ~/catkin_ws && source devel/setup.bash
./src/ant_ui/tools/acceptance_check.sh
```

覆盖：协议跨语言黄金样例 → 单元测试 → 网关可执行 → 端到端心跳 →
未声明发布被拒绝 → 订阅白名单。全部 PASS 返回 0。

### 本阶段新增/变更

| 项 | 说明 |
|---|---|
| 协议规范 | `docs/协议v1规范.md`（权威）；旧的 `docs/通信协议方案讨论.md` 已标注被取代 |
| 跨语言基准 | `test/data/protocol_golden.json` + `tools/gen_protocol_golden.py` + 两端测试 |
| 心跳 | `op: ping/pong`；默认 2 s 周期、6 s 判失联；pong 带 `rx_frames/dropped/topics`；`heartbeat_enabled: false` 可整体关闭；可选 `heartbeat` 段放宽周期/窗口（高延迟现场） |
| 订阅控制 | `op: subscribe` + `topics` 白名单；不发该帧仍全推（向后兼容） |
| 下行发布 | `op: publish`；仅限 `bus.yaml` 的 `publish:` 段声明的 `std_msgs/String` 话题 |
| 链路健康 | `include/ant_ui/protocol/link_health.h`（RTT 平滑/最大、抖动、发送/应答计数、三段状态；窗口可配置） |
| 高延迟现场 | `ant_ui.json` 的 `protocol` 模块 + `tools/link_check.ps1`，见 [现场高延迟稳定方案](docs/high-latency-runbook.md) |
| 客户端模式 | 菜单「车体文件」、`--connect host:port`、状态栏链路指示 |
| 工具链修复 | `tcp_socket.h/.cpp`（HP-Socket C API 封装，此前缺失）、`cmake/StripNonBmp.cmake` |

### HP-Socket 库的两个坑（已修）

1. ant_ui 用 **C API**（`libhpsocket4c`），工具用 **C++ API**（`libhpsocket`）。
   两者若共用名为 `HPSOCKET_LIBRARY` 的 CMake 缓存变量，会让工具链到 C API 库，
   报 `undefined reference to HP_Create_TcpServer`。现 ant_ui 改用
   `ANT_UI_HPSOCKET_LIBRARY`，互不干扰。
2. 配置文件有**用户覆盖**：`~/.config/forklift_nav_deploy/bus.yaml` 优先于包内
   `config/bus.yaml`。改配置没生效时先看这里。

## 阶段 B：Ubuntu 笔记本上的完整编辑（仅 JSON v2）

在 A 阶段（联网取数）之上，把部署工具的**JSON v2** 编辑能力搬进主界面的「部署工具」页。
工具里的 TXT 链路已废弃，不再吸收。

> **B1（已落地）**：直接复用工具的编辑器控件
> （`JsonEditorWidget` + `EditorLayoutManager` + 全部对话框 + 全部 handler），
> 画布由 `tool_shim` 的 `RvizEmbedWidget` 替身托管 `GlMapView`。
> 因此编辑行为与工具**逐项一致**，详见上文
> [部署工具页](#部署工具页工具的编辑器原码1-1-复刻)。
>
> **工具最低版本**：工具源码必须包含
> ①`JsonEditorWidget::loadDirectory()`（`src/ui/json_editor_widget.cpp`）；
> ②`json_rviz_marker_builder.cpp` 的颜色/尺寸常量。
> 缺 ① 编译不过或 `--open-map` 静默失效，缺 ② 画面比例与工具不一致。
> 完整清单见 [docs/阶段B自检.md](docs/阶段B自检.md) §4。
>
> **B 阶段自检**：逐条核对与遗留项见 [docs/阶段B自检.md](docs/阶段B自检.md)
> （2026-11-19：11/11 测试通过；修掉"冲突检测未接线"与"自动模式丢导入点云"两处）。

### 能做什么

| 能力 | 说明 |
|---|---|
| 打开/保存 JSON 地图 | 导入 `.zip`（包内平铺六个 JSON）或旧六文件目录即识别；保存前校验，落盘一个 `.zip` 压缩包 |
| 站点增删改 | 手动点击 / 车辆位姿 / 批量 三种添加；拖动、方向键微调、属性表单、右键菜单、完整 JSON |
| 路径 | 直线与曲线路径（控制点、二次编辑）、类型/限速/方向、批量删除 |
| 区域 | 由选中站点创建、加入/移出、移除整个区域 |
| 框选 / 多选 / 测距 | Ctrl+拖动框选、Ctrl 单击逐个多选、框选整体旋转、Ctrl+Q 标尺 |
| 撤销 / 重做 | 工具的 `QUndoStack`（`JsonMapWorkspace`） |
| 搜索定位 | 名称或 ID 过滤；双击列表居中 |
| 楼层 / 视角 | 楼层切换；正交（编辑）/ 透视（观察） |
| 车体地图 | 「车体文件 → 导入 → 地图…」（`.zip` 或目录）；保存（含 Ctrl+S / Ctrl+Shift+S）在车体上只写一个 `.zip` 文件，带哈希冲突检测；车体侧文件被别人改过则拒绝写入（状态栏提示重新打开），覆盖前车体侧自动备份 |
| 点云 / 点云图 | 「导入地图」旁的「导入点云」选 `.pcd/.ply`，或一张 `.png` + 同名 JSON；导入前先选车体/本机；PNG 纯图片图层可擦除/另存；车体入口同样支持 |
| 连接后自动加载 | 文件服务可用且部署页仍空白时，首次连接自动读取车体 `MAPS/load`（兼容 `load`，六文件目录与 `.zip` 都认）与 `pointcloud_map` 第一个 `.pcd`（兼容 `MAPS/pointcloud_map`）；地图按车体来源打开，点云来源保持「自动」；不覆盖已有地图/点云，失败只提示不弹框 |
| 切换文件来源 | 默认车体文件；顶栏「切换车体文件 / 切换本机文件」按钮默认隐藏（`deployment.show_file_scope_switch=true` 才显示），只改默认读写目标、保留当前地图内容；导入/保存仍每次先选车体/本机，落盘一个 `.zip`；车体写失败暂存 `<cache>/pending-zips/` 待重新保存 |
| 车体文件浏览 | 「车体文件 → 查看文件…」只读浏览车体目录、`.zip` 与元数据；文本文件可只读预览，不提供写/删/改名入口；「导入地图」/「保存」也用它选择车体 `.zip` 或目标目录（选择本身不写文件） |
| 车体模型/点云导入 | 「车体文件 → 导入 → 模型…/点云图…」从车体目录选择 STL 或 PCD/PLY，下载到本地缓存后显示；模型默认打开 `PARAM/`、导入后记住并在下次启动自动从缓存恢复。**默认 `png` 模式不绘制 STL**（导入/记忆保留，改 `vehicle_display_mode=stl` 后重启生效） |
| 车体联动 | `/current_pose` → 地图上车体图标跟随（默认 PNG 图片，`stl` 模式为模型），并驱动"基于车辆位姿添加站点" |

### 运行

```bash
# 本地地图（不需要网络）
rosrun ant_ui ant_ui --open-map ~/work/MAPS/json/load

# 连车体取数 + 打开车体地图
roslaunch windows_bus_gateway windows_bus_gateway.launch   # 车体侧（只装网关时；本机开发版用 forklift_nav_deploy）
rosrun ant_ui ant_ui --connect 192.168.1.100:9100         # 笔记本侧
# 连接成功且文件服务可用时：部署工具页若仍空白，会自动加载车体
# MAPS/load（兼容 load）与 pointcloud_map 下第一个 PCD；也可手动
# 「车体文件 → 导入 → 地图…」选择 load 目录或 `.zip`。
```

### 车体文件菜单

全局菜单栏的「车体文件」只在客户端模式使用：

| 入口 | 行为 |
|---|---|
| `连接IP…` | 输入 IP/端口连接车体；已连接时先确认是否断开重连 |
| `查看文件…` | 只读浏览 `fs_root`：进入子目录、查看名称/类型/大小/修改时间；文本文件可只读预览，`.zip` 地图压缩包可直接选中。不提供写/删/改名入口 |
| `导入 → 地图…` | 浏览车体目录并选择 `.zip` 地图压缩包或旧六文件目录；只读取 `meta/nodes/edges/bindings/zones/landmarks.json`（zip 内按 basename 匹配），解压到按 zip 哈希命名的缓存目录 |
| `导入 → 模型…` | 默认打开车体 `PARAM/`（车体统一布局 `~/work/PARAM`，要求 `fs_root` 覆盖 `~/work`）；单独记住模型目录；选择 `.stl` 下载到本地缓存后作为车体显示模型。**导入成功即记住**：下次启动自动从缓存恢复，缓存被清理时只提示重新导入（不弹模态框）。**默认 `png` 模式只记录不绘制**，改 `display.vehicle_display_mode=stl` 后重启才显示模型 |
| `导入 → 点云图…` | 选择 `.pcd`/`.ply`，下载到本地缓存后替换“导入”点云并立即取景 |
| `退出连接` | 停止自动重连并清除链路状态 |

`查看文件/导入` 在未连接时统一提示先执行 `连接IP…`；导入本身不写车体。
地图保存见上文「保存」：每次都先选「车体 / 本机」与文件名，车体侧只写一个 `.zip`
压缩包（不再写六个 JSON 目录）；本机地图部署到车体，保存时选「车体」即可。

**车体模型的记忆与恢复**：模型导入成功后写入 QSettings（Windows 原生格式即
`HKCU\Software\ANT\ANT UI`）的 `vehicleModel/remotePath`（车体相对路径）、
`vehicleModel/localPath`（本地缓存 `%LOCALAPPDATA%\ANT\ANT UI\cache\vehicle-files\`）、
`vehicleModel/displayName`，并单独记录模型目录 `link/vehicleModelDir`（与地图/点云的
`link/vehicleFileDir` 分开）。启动时按缓存恢复；**默认 `display.vehicle_display_mode=png`
时跳过恢复**（图片模式不用 STL，也不产生缓存缺失/恢复失败告警；记录保留，改回 `stl`
重启后照常恢复）。恢复后若还没有 `/current_pose`，
再按车体 `~/work/workspace/param/ndt_init_pose.yaml` 的位姿摆放车体（未连接时读
本机同名路径，连上车体文件服务后再读一次车体文件；实时/手工位姿优先、不覆盖；
**只摆画布，不写 `/current_pose` 话题数据**），
因此冷启动也能直接看到车停在 NDT 初始位置（显示图片或 STL 取决于显示模式）；
缓存被清理/损坏只记操作日志并提示重新导入，不会自动重下，也不会回退到本机
`~/work/PARAM` 去找文件（本机与车体是两台机器，本机路径不可信）。

### 一键验收

```bash
cd ~/catkin_ws && source devel/setup.bash
./src/ant_ui/tools/acceptance_check.sh    # 功能与协议
./src/ant_ui/tools/perf_check.sh          # 性能（门 1 无需显示器）
```

### 车体文件服务的安全边界

`bus.yaml` 的 `fs_root` 是**沙箱根**，客户端只能读写它之下的路径：

```yaml
bus:
  fs_root: ~/work/MAPS      # 留空 = 不启用文件服务
```

**车体配置白名单**：`bus.yaml` 顶层 `signal_config` 声明的两个文件（声光输出/
业务状态约束）与 `perception_config` 声明的感知配置模板（runtime.yaml）可在
`fs_root` 之外按绝对路径 `read/stat/write`；`list`/`mkdir`/`remove`/`rename`
仍只允许 `fs_root` 内，不能借白名单列举或删除其目录。

```yaml
signal_config:
  outputs: ~/work/workspace/config/sensor/signal_outputs_light_strip.yaml
  constraints: ~/work/workspace/config/sensor/legacy_state_constraints.yaml
perception_config: ~/work/workspace/config/perception/runtime.yaml
```

网关没上报 `signal_config` / `perception_config` 时，客户端分别按车体统一布局
`~/work/workspace/config/sensor/...` 与（或 `ant_ui.json` 的 `deployment` 路径）
`workspace/config/perception/runtime.yaml` 走文件服务读取——因此 `fs_root` 需要
覆盖 `~/work`；补齐 `signal_config` / `perception_config` 是推荐做法（文件可在
`fs_root` 之外按白名单读写，默认 `fs_root=~/work/MAPS` 时也能读感知模板）。

- 含 `..` / canonical 后越界 / 符号链接逃逸 → `sandbox-violation`，不执行；
  （绝对路径允许，但必须 canonical 后仍在根内，`signal_config`/`perception_config` 白名单除外）
- 写入 = 分块（384 KiB）+ SHA-256 校验 + 临时文件 rename，失败不破坏原文件；
- 覆盖前自动备份到 `<fs_root>/backups/<文件名>-<时间戳>`（同一秒内连续覆盖会加序号避免重名）；
- 带 `expect_sha256` 时若车体文件已变 → 拒绝写入并回 `conflict`。

**初始化位置文件**：`配置 → 初始化位置`写车体
`~/work/workspace/param/ndt_init_pose.yaml`。该文件位于默认地图沙箱之外，因此现场需要把
`fs_root` 调整为 `~/work`：

```yaml
bus:
  fs_root: ~/work
```

ant_ui 用相对路径 `workspace/param/ndt_init_pose.yaml` 读写，所以路径会落到
`~/work/workspace/param/ndt_init_pose.yaml`；`fs_root` 改为 `~/work` 后，地图目录的
相对写法也要相应从 `load` 变为 `MAPS/load`（或直接在文件浏览器里进入 `MAPS`）。
文件结构、冲突处理和回退规则见 [docs/init-pose-file.md](docs/init-pose-file.md)。

端到端实现（协议帧、客户端异步引擎、网关沙箱/分块/备份/冲突、UI 三条写路径、失败模式与测试映射）见
[docs/车体文件读写技术实现.md](docs/车体文件读写技术实现.md)。

### 本阶段新增的主要文件

| 文件 | 作用 |
|---|---|
| `src/ui/window_title_bar.{h,cpp}` | 主窗口自绘标题栏：应用图标、窗口标题、最小化/最大化/还原/关闭按钮，标题栏拖动与双击；配色复用顶部系统栏 `display.theme_top_bar_*`，关闭按钮悬停系统红；主窗口使用 `FramelessWindowHint`，Windows 下外圈 6px 还原原生缩放 |
| `src/ui/vehicle_realtime_info_dialog.{h,cpp}` | 「车体实时信息」声光控制实时状态弹窗：读取页面提供的快照，200 ms 刷新连接/状态字段；配置读取中占位、错误原因换行显示、关闭按钮靠右下 |
| `src/ui/vehicle_icon_adjust_popup.{h,cpp}` | 「图标调整」Qt::Popup 面板：5° 旋转、车体前后左右 0.05 m 移动、重置与实时读数；只发请求，由 JsonEditorPage 累计并应用到 GlMapView |
| `src/ui/status_message_popup.{h,cpp}` | 保存成功位置弹窗（原生标题栏、系统信息图标、「确定」按钮、FIFO 排队、不自动消失）；只承接「保存成功且带保存位置」的状态消息，其余状态消息不弹窗、也不入队 |
| `src/ui/operation_log_dialog.{h,cpp}` | 操作日志窗口：AntDialog 浅色卡片 + AntInput 搜索 + AntComboBox 类型过滤 + 自动滚动 + 复制/关闭（清空按钮隐藏保留）；复用 EditorLogWidget，关闭只隐藏、历史保留 |
| `src/ui/ant_message*.{h,cpp}` | 车体活动错误码等旧式瞬态消息条（主窗口底部、状态栏上方居中）：本地移植的 AntMessage + 按主窗口锚定的队列；图标/测试/构建清单均在本仓，不依赖参考工程目录（见 [docs/ant-message-component.md](docs/ant-message-component.md)） |
| `src/ui/ant_button.*`、`ant_base_input.*`、`ant_base_double_spin_box.*`、`ant_combo_box.*`、`ant_style.h` | 设置窗口的 Ant 风格按钮/输入框/数字框/下拉框：本地移植，去 DesignSystem/QtSvg/遮罩依赖，颜色/尺寸常量见 [docs/ant-controls-component.md](docs/ant-controls-component.md) |
| `src/tool/teleop_control_panel.{h,cpp}` | 「控制」页：默认锁定的移动速度设置（固定值发送、`km/h`↔`m/s`、配置上限）、起升/倾斜泵速与隐藏的「门架角度」数值输入（仅在回零/固定角度状态切换时读取）；「编辑」位于「保存设置」左侧，进入编辑先暂停发送（补一帧 mode=0），保存时内部重启一次控制并恢复发送；行进方向/当前转向/lift/tilt/动作显示与编辑/保存状态行；数值框 `ClickFocus`（仅编辑态可用），其余按钮 `NoFocus` 不抢画布键盘 |
| `shims/tool_shim/forklift_nav_deploy/ui/rviz_embed_widget.h`<br>`shims/tool_shim/rviz_embed_widget_compat.cpp` | 工具画布替身：同名同命名空间，内部托管 `GlMapView` |
| `shims/tool_shim/forklift_nav_deploy/point_cloud/point_cloud_manager.h`<br>`shims/tool_shim/point_cloud_manager_compat.cpp` | 去 PCL 的点云管理器替身 |
| `shims/tool_shim/forklift_nav_deploy/ui/editor_point_cloud_controller.h`<br>`shims/tool_shim/editor_point_cloud_controller_compat.cpp` | 点云导入（自研解析）/ 出图（pcd2grid 栅格 + 同名 JSON）替身 |
| `shims/compat/ros/pose_sink.h`、`shims/compat/ros/subscriber.h`、`shims/compat/geometry_msgs/PoseStamped.h` | 车体位姿通道（协议帧 → 工具订阅者） |
| `src/storage/remote_vehicle_fs.{h,cpp}` | 车体文件系统客户端（分块 + 冲突检测） |
| `include/ant_ui/storage/zip_archive.h`<br>`src/storage/zip_archive.cpp` | 地图 `.zip` 归档：内存打包、按 basename 白名单解包（兼容子目录、防 zip-slip）、目录打包；基于 `QZipReader`/`QZipWriter`（QtGui 私有头），不向调用方暴露私有 API，失败只返回中文原因、不抛异常 |
| `include/ant_ui/ui/vehicle_connection_prompt.h`<br>`src/ui/vehicle_connection_prompt.cpp` | 未连接车体提示调度：启动约 0.8 s 首次提示、按 `deployment.connection_prompt_interval_minutes` 重复、断线立即提示、关闭弹窗后继续、离线连接后本次运行不再自动提示（不写配置） |
| `include/ant_ui/ui/vehicle_connection_prompt_dialog.h`<br>`src/ui/vehicle_connection_prompt_dialog.cpp` | 未连接提示窗：显示目标 IP + 端口，按钮「连接车体」/「我已知晓，开启离线连接」/「关闭弹窗」 |
| `resources/icons/vehicle-link-off.svg`<br>`resources/icons/vehicle-link-on.svg` | 画布左上角连接状态角标：未连接 = 红色插头图标 + 文字「未连接车体」；已连接 = 只显示绿色图标（无文字），见 [resources/icons/NOTICE.md](resources/icons/NOTICE.md) |
| `include/ant_ui/tool/vehicle_signal_config_io.h` | 车体配置（声光/业务约束）：解析 pong 的 `signal_config`，把 `IRemoteFs` 适配成工具的注入式文件访问（header-only） |
| `include/ant_ui/tool/vehicle_perception_config_io.h` | 感知配置模板：解析 pong 的 `perception_config`，按 `ant_ui.json`/内置相对路径规划读取（header-only） |
| 工具侧 `bus/file_service.{h,cpp}` | 网关文件服务（沙箱/分块/校验/备份） |
| `launch/bus_gateway.launch` | 车体侧网关启动 |
| [docs/遗留文件/](../../docs/遗留文件/README.md) | **归档区**：旧 TXT 编辑链路、HP-Socket 上游片段、旧图标、一次性探针、手工验收程序——均不参与构建 |

> 旧的手写页面 `src/tool/json_deploy_page.*` 已被上表的外壳取代并删除
> （git 历史可回溯）。

## 分层

```
ROS 话题                      隔离层                 适配层                传输层
rostopic pub ──► ros_topic_bridge.py ──► 消息 → 协议 JSON ──► HP-Socket TCP ──► ant_ui
                                                                    9201 端口
ant_ui ──► HP-Socket TCP ──► JSON body ──► 模块路由（按 topic 前缀）──► 各标签页
```

- **隔离层**：桥接脚本单独运行，ROS 故障不影响 UI；UI 只需一个 TCP 端口。
- **适配层**：把任意 ROS 消息反射为 JSON，并补齐 `topic / op / msg_type / content`。
- **传输层**：HP-Socket TCP + 定长帧头，处理半包/粘包。

## 标签页

当前主界面是 5 个模块页签（启用与否和名称可用 `ant_ui.json` 的 `display.pages`
配置；禁用的页不会创建，也不接该页协议数据；路由前缀与协议模块名不受命名影响）：

| 标签页 | 内容 / 路由前缀 |
|---|---|
| 部署工具 | 地图编辑器；`/chassis/`、`/nav/`、`/map/` |
| 标定工具 | 空白模块壳；`/calib/` |
| 工具1 | **协议调试台**；显示全部收到的帧，路由前缀 `/tool1/` |
| 工具2 | 空白模块壳；`/tool2/` |
| 感知控制台 | 感知套件/防护配置编辑与离线训练（Qt OpenGL 3.3）；独立 `op=subscribe` 控制帧（通道 2）和通道 3 点云，需车体网关声明 `perception-console`；显隐/命名由 `display.pages.perception` 控制；见 [docs/感知控制台适配协议.md](docs/感知控制台适配协议.md) |

### 工具1：协议调试台

工具1 是只读调试页，服务端监听与客户端连车体两种模式都可用。它只显示收到的帧：
不创建订阅、不发送数据、不读取 `content.mode=file` 的文件内容。

**分区**（左右两栏，过滤条件对两栏同时生效）：

| 区域 | 内容 |
|---|---|
| 左：ROS 发送部分 | `op=publish` 的帧；`接收汇总` 表（话题 / 类型 / op·mode / 帧数 / 累计字节 / 最近时间 / 频率 / 异常），`网关 ROS 话题` 表（pong 的 `topics`：topic / tid / rate_hz / dynamic）；下栏为解析载荷 / 原始 body / 整帧 HEX+ASCII |
| 右：本软件及网关整合部分 | 链路与网关（服务端、客户端、RTT、网关能力、发现、`rx_frames` / `dropped`、订阅、最近 pong / 收帧）；整合消息与协议错误表（ping / pong / status / subscribe / fs / add、非法 JSON、路由失败）；下栏为封套、路由详情与整帧 HEX+ASCII |

- 过滤：话题、op、mode、关键字（话题 / 类型 / 载荷 / 来源）、只看异常；页面默认处于
  `暂停` 状态（首次打开不铺缓冲历史，点 `继续` 后才开始刷新）；`暂停` 只冻结刷新，
  后台继续接收并显示未读帧数；`清空` 只清帧历史，保留实时链路状态。
- 左表选中话题即可看该话题最近一帧；`网关 ROS 话题` 表双击某行会按该话题过滤。
- 原始数据：左侧显示网关发出的原始 body 与整帧；右侧显示整合帧封套、路由与整帧。
  HEX 含 `AA 55` 帧头和 `reserved` 字段。
- `content.mode=file` 只显示 `filepath` 摘要，不展开文件内容；`fs` 响应预览限制 1 KiB。
- 缓冲上限：2000 帧或 16 MiB（每帧预览最多 64 KiB），按最旧淘汰；页面隐藏或暂停时不刷新界面。
- 监听 / 连接入口：页面右上角 `监听设置…` 打开全局设置窗口的「网络 → 本机监听」，
  `连接车体…` 复用「连接IP…」流程；`--listen`、`--connect` 启动参数仍照旧可用。

> 分类口径：`op=publish` 归左栏（ROS 数据）；其余 op、路由 / 协议错误归右栏
> （本软件与网关整合）。网关 ROS 话题清单来自 pong，不直接访问 ROS master。

![工具1 协议调试台](docs/tool1_client_frames.png)

测试：`ant_ui_debug_store_test`（数据层 10 项）、`ant_ui_tool1_page_test`（页面 6 项）。

**工具2** 仍是空白工作区。

## 协议（默认 v2 / 16 字节帧头）

帧头默认 16 字节（v2），大端；旧客户端/旧网关用 8 字节 v1，同端口按连接首帧判定：

| 偏移 | 长度 | 字段 | 说明 |
|---|---:|---|---|
| 0–1 | 2 | 帧头识别 | 固定 `AA 55`，失配时向后重新同步 |
| 2–5 | 4 | body 长度 | JSON body 字节数（uint32），只计 body |
| 6 | 1 | channel | v2：1 实时 / 2 文件 / 3 点云；`0` 表示 v1（此时 6–7 是 2 字节预留） |
| 7–15 | 9 | 预留 | v2 必须全 0 |
| 16– | N | body | UTF-8 JSON |

v1 兼容帧头为 8 字节：`AA 55` + body 长度 + uint16 预留 + body。
v2 单帧 body 上限按通道：64 KiB / 1 MiB / 4 MiB（见 `ant_ui.json` 的 `limits`）。

body：

```json
{
  "topic": "/chassis/battery",
  "op": "publish",
  "msg_type": "custom_msgs/BatteryState",
  "content": { "mode": "data", "voltage": 48.2, "percent": 86 }
}
```

| 字段 | 说明 |
|---|---|
| `topic` | 话题名，必须以 `/` 开头，用于模块路由 |
| `op` | `publish` 发布 / `subscribe` 订阅 / `add` 新增 |
| `msg_type` | ROS 消息类型，格式 `pkg/Type` |
| `content` | `publish`/`add` 为 object，模式看 `content.mode`；`subscribe` 为 object/array |

**外层没有 `mode`**。`publish`/`add` 的规则：

| `content` 字段 | 说明 |
|---|---|
| `mode` | `"data"` / `"file"` / `"cloud"`。v2 的 `publish`/`add` 必填且必须与帧头 channel 一致；v1 缺省按 `data` |
| `filepath` | `mode:"file"` 时必须非空，值为车体侧路径 |

> 网关下发的话题数据帧固定走 channel 1，不要求带 `mode`；`mode` 必填只约束
> 客户端 → 网关的 `publish`/`add`。

路由规则（前缀匹配，未匹配归入部署工具）：

| 前缀 | 模块 | 标签页 |
|---|---|---|
| `/chassis/`、`/nav/`、`/map/` | 部署工具 | 部署工具 |
| `/calib/` | 标定工具 | 标定工具 |
| `/tool1/` | 扩展 1 | 工具1 |
| `/tool2/` | 扩展 2 | 工具2 |

### 业务分发与 content.mode=file 的接收行为

收到帧后由业务层 `MessageDispatcher` 统一处理，顺序是：

```
TCP 收帧 → 解帧 → 校验 JSON → topic 路由 → 载荷解析 → 对应标签页
                                        ├ content.mode=file：取 content.filepath，走文件服务读取
                                        └ 其它：按 data 直接取 content
```

- `content.mode == "file"` 时，`content.filepath` 是**车体侧路径**；客户端通过
  `op:"fs"` 分块读取，不把路径当本机文件打开。
- 文本文件按 UTF-8 展示、二进制给出 HEX 片段；预览上限 1 MiB，超出标记截断。
- 读取失败只记录错误，不断开 TCP 连接。
- 解析结果按 `topic` 前缀确定模块；工具1 调试台会旁路显示全部收到的帧，其它业务页仍不落表。
- `/chassis/`、`/nav/`、`/map/` 以及未匹配前缀的话题归入“部署工具”，业务页只更新状态栏；
  工具1 调试台仍可按话题过滤查看。

### 端口冲突排查

Linux 会把 `127.0.0.1:端口` 的连接优先投给**绑定在具体地址**的套接字，而不是绑定
`0.0.0.0` 的套接字。若同端口已被别的程序绑在 `127.0.0.1` 上，外部客户端虽然显示“已连接”，
数据却全部进了那个程序，ant_ui 状态栏会一直是“连接 0 / 最近帧 -”。

启动监听时若检测到这种占用，状态栏与终端会给出告警：

```
[ant_ui] 端口 9201 已被其他程序占用在具体地址（127.0.0.1）。本机连接会绕过 ant_ui，请换一个端口。
```

排查命令：

```bash
ss -lntp | grep 9201
```

默认端口为 **9201**。若 `forklift_nav_deploy` 的编辑器同时运行，它也会占用
`127.0.0.1:9201`；此时先关闭它，或换端口启动：

```bash
rosrun ant_ui ant_ui --listen 9301
```

### 连不上车体：错误码怎么看

客户端连车体失败时，日志会把 HP-Socket 透传的 Windows 套接字错误码翻译成一句话：

```
与车体的连接已断开 192.168.1.184:9100（连接超时：IP 能 ping 通但端口无响应——车体网关多半没启动，或被防火墙丢包，HP-Socket 错误码 10060）
```

| 错误码 | 含义 | 先查什么 |
|---|---|---|
| `10060` | 连接超时：SYN 没有回应（包被丢弃） | 车体网关是否在跑；防火墙是否放行 9100/tcp；IP 是否写对 |
| `10061` | 连接被拒绝：对端该端口没有程序监听 | `ss -lntp \| grep 9100`；网关是否 bind 到 `0.0.0.0` |
| `10065` | 主机不可达 | 网线/Wi-Fi、是否同一网段、`ping` 是否通 |
| `10054` | 连接被对端重置 | 网关进程崩溃或被重启，看网关侧日志 |

**能 ping 通却报 10060** 说明主机在线、只是端口上没有回应：不是网线问题，优先查网关与防火墙。

车体只装 `windows_bus_gateway`（没有 `forklift_nav_deploy`、没有编辑器）时，
在网关包目录里用它自己的一键脚本查，不用 `forklift_nav_deploy` 的 launch：

```bash
cd ~/catkin_ws/src/windows_bus_gateway

./tools/windows_bus_gateway_ctl.sh check     # 体检：可执行/运行库/bus.yaml/端口/话题
./tools/windows_bus_gateway_ctl.sh start     # 启动（没 roscore 会自动拉起；已在跑就复用）
./tools/windows_bus_gateway_ctl.sh status    # 监听端点 / 自身 IP / 已连客户端 / 配置来源
./tools/windows_bus_gateway_ctl.sh logs -f   # 起不来就看这里最后 20 行

# 装车长期运行（开机自启 + 崩溃 3 s 自恢复），装完就不用手动起了：
sudo ./tools/install_windows_bus_gateway_service.sh

# 端口与防火墙
ss -lntp | grep 9100        # 若只有 127.0.0.1:9100，改 bus.yaml 的 bind: 0.0.0.0
sudo ufw status             # DROP 表现为 10060，REJECT 才是 10061
sudo ufw allow 9100/tcp
```

`bus.yaml` 里两个最容易踩的点：`bus.port` 必须是 `9100`（默认值）；
`fs_root`（默认 `~/work`）**目录必须存在**，否则网关直接起不来——`ss` 里看不到 9100，
现象正好是 10060。现场改配置的首选位置是 `~/.config/windows_bus_gateway/bus.yaml`。

装成服务后（unit 名 `windows-bus-gateway`）改用 systemd 查：
`systemctl status windows-bus-gateway`（用户级服务加 `--user`）、
`journalctl -u windows-bus-gateway -n 50`。

笔记本侧可先用 `Test-NetConnection 192.168.1.184 -Port 9100`（Windows）或
`nc -vz 192.168.1.184 9100` 单独验证端口，避免把网络问题和程序问题混在一起。

## 界面结构（菜单栏 + QDockWidget 模块页签 + 状态栏）

主窗口外层用 `QDockWidget` 承载各模块，全部 tabify 成页签：

- **自绘标题栏** — 主窗口使用 `Qt::FramelessWindowHint`，系统原生标题栏和边框关闭，
  由 `ui::WindowTitleBar` 自绘：左侧显示应用图标和 `window_title` 文字，右侧是最小化 /
  最大化 / 还原 / 关闭按钮；空白区可用鼠标拖动窗口，双击切换最大化/还原。Windows
  下外圈 6px 通过 `WM_NCHITTEST` 还原为可缩放区域。标题栏背景、文字和按钮着色复用
  `display.theme_top_bar_*`（即「设置 → 主题 → 界面配色 → 顶部系统栏 / 标题栏背景」），
  关闭按钮悬停为系统红色；标题/图标仍同步到任务栏。
1. **菜单栏** — 默认可见菜单从左到右依次为 文件 / 车体文件 / 窗口 / 日志 / **设置** / 快捷键 / 版本帮助
   （`导出`、`运行` 默认隐藏）。每一项的显示/隐藏都可在 `ant_ui.json` 的
   `display.menus` 里配置（key：`file`/`export`/`run`/`vehicle_file`/`window`/`log`/
   `settings`/`shortcuts`/`help`）；隐藏只去掉菜单栏入口，不销毁菜单/action，
   9 项全隐藏时整个菜单栏一起隐藏。改完重启生效。
    「设置」是可直接点击的入口（不是下拉菜单），打开分页设置窗口，见下文
   「设置窗口（菜单栏「设置」）」。
   点击「版本帮助」直接查看当前版本与更新记录。
   「日志 → 导出日志」将后台输出（含外部编辑器 stdout/stderr，容量上限 4M 字符）
   与操作日志窗口当前保留的全部条目写进
   同名 TXT（UTF-8 BOM，含“后台输出”“操作日志”两节），再压缩成 ZIP。默认文件名由
   `logging.file_name_format` 决定（`log%Y%m%d-%H%M%S` → `log20261218-091806.zip`），
   保存对话框仍可自定义本次文件名；上次保存目录记在 QSettings
   `logExport/lastDirectory`。`logging.enabled=false` 时停止采集并隐藏「日志」入口。
   自绘标题栏/任务栏图标使用 `resources/logo.ico`（经 `ant_ui.qrc` 编入，见
   `ant_ui::ui::windowIcon()`）；同一个 ico 还被 `resources/ant_ui.rc` 编成 exe 的
   文件图标，所以资源管理器里的 `ant_ui.exe`、桌面快捷方式与运行后的标题栏/任务栏
   显示同一张图。软件内部不再额外显示 logo。
   主窗口标题默认「部署工具 v2.3.0」，可用 `ant_ui.json` 的
   `display.window_title` 覆盖（空值回退默认）。
2. **模块页签** — 最多 5 个 `QDockWidget` 叠成页签：部署工具 / 标定工具 / 工具1 / 工具2 / 感知控制台
   （排序固定；是否启用与名称由 `ant_ui.json` 的 `display.pages` 控制，禁用页不创建，
   不进入页签栏和「窗口」菜单，也不启动该页的收帧与页内功能）
3. **每个模块内部** — 独立的 `ModuleWindow`（自带 `QMainWindow` 与 Dock 布局）：
   - 左：**资源树**（地图资源 / 点位资源 / 机器人配置）
   - 中：工具内容（部署工具为编辑器嵌入页，其余为空白页）
   - 右：**实时数据**（字段表格 + 完整 content）
   - 下：**通信日志**、**编辑器输出**（默认隐藏）
4. **状态提示** — 左侧仍显示当前模块页的软件版本号（部署工具页 `版本号：v2.3.0`；
   标定工具 / 工具1 / 工具2 / 感知控制台未定版，显示 `版本号：待定`，切换页签即更新；
   版本号按页面身份匹配，`display.pages` 改名不影响）；
   右侧仍显示客户端链路：`未连接车体`，或
   `192.168.1.100:9100 · 正常 · RTT 3/12 ms · 抖动 2 ms`
   （RTT=平滑/最大；抖动=相邻 RTT 差平滑；丢包/网关丢只在控制台「链路统计」里；
   颜色：绿=正常，橙=延迟升高，红=断链；`未连接车体`/等待心跳/链路中断都显示红色加粗）。
   `[ui]` 主线程卡顿默认不打印，设
   `ANT_UI_TRACE_UI=1` 时才写通信日志/stderr；`[pipeline]` 管道统计等诊断信息只写
   通信日志/stderr，不在状态栏左下角显示；`UiTick 超过 8 ms 预算：…` 的节流告警同样
   归入诊断日志（`isDiagnosticCommLog`），只写通信日志/stderr，不触发「状态消息」弹窗。
   **状态消息弹窗默认全部隐藏，唯一例外是「保存成功且显示保存位置」**：
   `MainWindow::showStatusMessage` 用 `ui::isSaveLocationStatusPopupText` 筛选，只有
   `已保存：…`、`已保存到车体 …`、`已保存地图压缩包：…`、`已保存地图压缩包到车体：…`、
   `已另存为：…`、`已另存到车体：…`、`已写回车体 …`、`已另存编辑点云图：…`（含保存后
   追加了点云图另存结果的合并文案）会创建弹窗；其余状态消息（导入点云/地图结果、点云图
   显示/生成、正在保存/导出等进度、连接/点动/自动加载结果、失败/取消、设置已保存等）均不弹窗、
   不入队；调用方原有的日志、状态栏与业务命令保持不变。
   底部瞬态 `AntMessage` 消息条**统一隐藏**：包括连接车体时的位置初始化、自动加载
   地图/点云进度及结果、连接进度，以及进入/退出控制、编辑/保存设置、连接校验、
   车体活动错误码和页面操作通知等，`MainWindow::showTransientStatusMessage` 全部
   不显示、也不写入状态栏。`statusBarMessage`/`statusBarNotice` 信号仍保留供日志
   与测试监听；右下角常驻链路状态、未连接提示窗自身的忙碌状态、操作日志与失败
   告警框保持不变。
   保存成功弹窗为非模态系统窗体样式、不抢焦点、不自动消失，必须点「确定」关闭；连续消息按
   FIFO 排队，画布/布局变化时跟随重新定位。显式「未连接车体」提示窗、保存失败等确认/告警
   对话框不受影响。实现为 `include/ant_ui/ui/status_message_popup.h` 与
   `src/ui/status_message_popup.cpp`。
   `AntMessage`/`AntMessageManager` 组件与冒烟测试仍保留，但主窗口不再把状态消息
   送入底部消息条（车体活动错误码仍更新车体实时状态数据，不弹消息条）。
   文件清单、与参考组件的逐项对照和外部依赖审计见
   [docs/ant-message-component.md](docs/ant-message-component.md)。

> 全局菜单不包含「视图」页：地图编辑统一在「部署工具」页内；`--open-map <目录>`
> 仍可直接打开地图（编入工具源码且部署工具页可见时进入该页；页面被
> `display.pages` 禁用或回退构建时打开只读地图窗口）。

> 窗体与图标资源：`ant_ui.qrc` 把 `resources/` 下的 `logo.ico`、`logo.png`、`log.svg`、
> `log3.svg`、`log4.svg`、`resources/icons/fa-*.svg` 与状态消息条图标
> `resources/icons/ant-message-*.svg` 编入资源（qmake 走 `RESOURCES`，
> CMake 走 `CMAKE_AUTORCC`）。`logo.ico` 是 `tools/gen_app_icon.py` 生成的方形多尺寸
> 图标（16/20/24/32/40/48/64/96 的 DIB 帧 + 256 的 PNG 帧），一份图两处用：窗口
> 标题栏/任务栏（`ant_ui::ui::windowIcon()`）与 exe 文件图标（`resources/ant_ui.rc`
> 经 qmake `RC_FILE` / CMake 的 RC 语言编入）；`logo.png` 只在 `imageformats/qico.dll`
> 缺失时兜底。换 logo 跑 `python3 tools/gen_app_icon.py 新logo.png`（脚本会顺带
> 生成 `logo.png` 并 touch `ant_ui.rc`，让 windres 重新编译 exe 图标）。15 个
> `fa-*.svg` 作为顶部分组栏与左侧动作栏的白色图标；4 个 `ant-message-*.svg` 作为
> 状态消息条的类型图标。`resources/logo.jpg` 是设计稿/展示原图，不编入 qrc，也不参与
> 窗口或 exe 图标加载。发布包需带
> `imageformats/qico.dll` 与 `imageformats/qsvg.dll` 才能显示窗体图标与 SVG。
> `fa-*.svg` 图标来自 Font Awesome Free 6.5.2（solid，已改为白色填充），许可与署名见
> `resources/icons/NOTICE.md`（CC BY 4.0）；`ant-message-*.svg` 复制自参考工程
> QtAntWidgets 的 AntMessage 资源，来源说明同在该 NOTICE。

> 服务端监听地址与客户端连接数**不在状态栏**：它们是调试信息，见
> 「工具1」页右上角的「监听设置…」按钮，或全局菜单「设置 → 网络 → 本机监听」。
> 「工具1」页被 `display.pages` 禁用、且不使用全局设置时，监听参数请改 `ant_ui.json`
> 的 `protocol.server` 段（连接车体入口仍在「车体文件 → 连接IP…」）。
> 早期静态示例留下的 `接收模式` / `地图 A区仓库` / `只读模式` 三个无逻辑占位词已删除。

### 设置窗口（菜单栏「设置」）

菜单栏「日志」右侧、「快捷键」左侧的「设置」是**直接点击**的入口：点开一个
无边框卡片式模态设置窗口，背景变暗、卡片居中；顶部是标题「设置」与关闭按钮，
左侧为可选页（基础设置 / 网络 / 主题 / 关于），右侧显示当前页；点「保存」应用，
点「取消」/Esc/关闭不产生任何改动。卡片可拖动标题栏、右下角可缩放。

窗口内的按钮 / 单行输入框 / 数字框 / 下拉框使用本仓 Ant 风格基础控件：`AntButton`
（Primary 蓝底白字 / Secondary 白底描边，含点击波纹与图标）、`AntBaseInput`（圆角描边、
悬停/聚焦主色、聚焦内发光）、`AntBaseDoubleSpinBox`（2px 圆角边框、悬停滑入上下箭头；
端口/字号用 `setDecimals(0)` 复用）、`AntComboBox`（圆角字段 + 自绘箭头 + 圆角阴影弹层，
支持鼠标选择、键盘上下键/Enter/Esc、长列表滚动与屏幕边缘上翻）。见下文
「Ant 风格基础控件（设置窗口）」。

- **基础设置**：启动时打开的模块页（只列 `display.pages` 启用的页）、配置文件与
  数据目录（只读）。启动页写入 `QSettings ui/start_page`，下次启动生效；指向已被
  禁用的页时告警并回退第一个启用页。
- **网络**：参考现场高级配置界面的“横向标签 + 左侧列表 + 右侧参数面板 + 底部状态条”
  结构，按本程序真实能力取舍：
  - 「连接配置」页左侧为连接状态表（车体网关 / 本机监听）并每秒刷新；右侧为参数面板。
    **车体网关**的 IP/端口可改，「连接 / 断开」立即生效并记住地址；勾选
    「启动后自动连接」后，下次启动用 `QSettings link/vehicleHost|Port` 自动连接。
    **本机监听**保存后立即按新地址重新监听（`ant_ui.json` 写了 `protocol.server`
    时，下次启动仍以文件为准）。
  - 「本机网卡」页只读列出本机网卡（名称 / 类型 / IPv4 / 状态，蓝色名称为车体可
    访问的本机地址）与选中网卡的详情。**本程序不修改本机网卡，也不修改车体
    （SRC）网卡**；车体网卡 IP 需在车体侧修改。
  - 参考界面中的 DHCP/静态 IP、掩码/网关/DNS 写入、禁用网卡、WiFi 扫描与密码
    输入**不实现**；CPU/内存/温度/网关版本、系统级网关/DNS 也不显示（当前协议不
    上报，系统信息请在操作系统网络设置查看）。
- **主题**（下面各项点「保存」后**立即应用**到当前界面，无需重启；直接改
  `ant_ui.json` 仍需重启）。每次保存都会对所有已打开的画布刷新一次调色板并重绘，
  不只是在颜色变化时；只改启动页/网络/监听也会重绘。若当前没有任何画布，状态栏
  不会写“已生效”，而是提示“当前无画布，打开画布后生效”（新建的画布会读运行期配置）：
  - 「界面字体」：字体族下拉（跟随系统 / 本机已安装字体，配置里写了但本机没装的
    字体也保留）与字号数字框（`0 = 保持默认`，非 0 统一界面字号），并显示实际
    保存目标。点「保存」写入 `ant_ui.json` 的 `display.font_family` /
    `display.font_size`：只改这两个值的文本，保留注释、其他 display 键与其他模块；
    没有配置文件时按查找顺序新建。保存后立即经 `FontSettings::reload()` 重排当前界面。
  - 「界面配色」：11 个颜色按钮覆盖顶部系统栏（含自绘标题栏、菜单栏与模块页签栏空白区）、工具栏（容器与内部
    action 栏统一）、站点/路线页、左侧工具组子栏目和底部状态栏的背景/文字及强调色（与
    `display.theme_*` 一一对应），支持 `#RRGGBB` / `#AARRGGBB`。保存时以定点文本方式写回
    `ant_ui.json`（保留注释、其他 display 键和其他模块），并立即重算主窗口外壳、部署工具
    页工具栏/侧栏/属性页签及站点/路线面板样式；主窗口自绘标题栏跟随顶部系统栏，仍带
    原生标题栏的其他窗口不在设置范围。只改其他设置时不会改动主题键。
  - 「地图画布」：配色（跟随 ant_ui.json / 深色 / 浅色 / 自定义 + 实时预览）。
    写入 `QSettings param/canvas_background` 覆盖 `display.canvas_background`，
    保存后立即重载所有地图视图的调色板；选「跟随 ant_ui.json」会删除该覆盖值并
    立即按配置文件值重绘。
  - 「点云」：着色方式（单色（默认 #55aaff）/ 高度渐变（自定义两色）/ 跟随画布配色）
    与对应颜色按钮；下方预览里的点云色块随之更新。默认点云点为 #55aaff（浅蓝）。
    点云颜色也可直接写在 `ant_ui.json` 的 `display.pointcloud_color*`（单色/低高两色）；
     本机覆盖值 `param/pointcloud_color*` 优先。设置窗口显示的是**当前生效值**，且只有
     真的改动点云颜色时才写覆盖键（没改时保存其它设置不会写点云键，继续跟随配置文件）。
     要重新跟随配置文件，删除这四个本机覆盖键即可（下次启动生效）。
     保存时必须同步写 QSettings 的 `param/pointcloud_color*` 与运行期 `ConfigStore`
     的裸键 `pointcloud_color*`（统一由 `ConfigStore::writeParamOverride` 完成）：
     前者供下次启动重载，后者供当前视图立即读取；只写前者会出现“保存后画布不变、
     重启后才生效”。
     保存后立即重载；导入点云出图（栅格）沿用同一颜色：单色用该色，渐变用高处色。
    白底画布上默认 #55aaff 已足够清晰；也可改用跟随画布配色或自定义颜色。
- **关于**：程序名称、界面框架（Qt 版本）、运行系统。

设置落盘位置（默认 `QSettings`；Windows 为 `HKCU\Software\ANT\ANT UI`；字体两项
写入 `ant_ui.json`）：

| 键 | 写入位置 | 生效时机 |
|---|---|---|
| `ui/start_page` | 基础设置 | 下次启动打开该页 |
| `ui/auto_connect` | 网络 → 车体网关 | 下次启动自动连 `link/*` 地址 |
| `link/vehicleHost` / `link/vehiclePort` | 网络（保存或点「连接」） | 「连接IP…」预填 / 自动连接目标 |
| `network/bind` / `network/port` | 网络 → 本机监听 | 保存后立即重启监听 |
| `param/canvas_background` | 主题 → 地图画布 | 保存后立即应用，重启后仍生效；选「跟随 ant_ui.json」时删除 |
| `param/pointcloud_color_mode` | 主题 → 点云（`single` / `gradient` / `auto`） | 仅在实际改动点云颜色时写入；保存后立即应用；覆盖 `display.pointcloud_color_mode` |
| `param/pointcloud_color` | 主题 → 点云（单色） | 仅在实际改动点云颜色时写入；覆盖 `display.pointcloud_color` |
| `param/pointcloud_color_low` / `_high` | 主题 → 点云（高度渐变） | 仅在实际改动且为渐变模式时写入；覆盖同名 display 键 |
| `display.font_family` / `display.font_size` | 主题 → 界面字体（写入 `ant_ui.json`） | 保存后立即应用；只改两项文本，保留注释与其他配置 |
| `display.theme_*`（11 项） | 主题 → 界面配色（写入 `ant_ui.json`） | 保存后立即应用；只改主题值文本，保留注释与其他配置；工具栏背景合并为 `theme_tool_menu_bar_bg` |

独立冒烟：`test/qmake/settings_dialog_smoke`（不依赖 GTest/CMake，可单独跑并输出
网络页/本机网卡/主题（含界面配色/字体/字号/点云颜色）/基础设置/overlay/数字框悬停态/下拉展开态
截图；断言 AntComboBox 弹层展开、长列表滚动、键盘选择与 Esc，并验证字体与界面配色配置
写回不丢注释、缺键插入、未知键拒绝）。运行期换色另见 `test/qmake/theme_live_smoke`（不需要 GTest/CMake/显示器；
覆盖 `reloadCanvasPalette()` 与保存后的统一入口 `refreshAllCanvasPalettes()`，
包括多视图换色、无颜色变化仍刷新、无画布返回 0；同时覆盖默认主题
（白底 / #55aaff 点云 / png 车体）、**ant_ui.json 的 display.pointcloud_color*
  （单色 / 渐变 / 缺色回退）经 ConfigStore 应用到画布**，以及车体 png/stl 切换、
  图片缺失回退），并含设置保存写入回归：点云单色 / 高度渐变 / 跟随画布三种模式
  经 `ConfigStore::writeParamOverride` 保存后，QSettings 与运行期裸键 ConfigStore
  同步、已有 GlMapView 立即换色、重启后仍能读回；以及
`test/qmake/theme_gl_palette_smoke`（需要桌面/GL；用 `grabFramebuffer()` 读真实像素，
防止“调色板状态变了、清屏色没跟着变”的假生效，并验证 `grabFramebuffer()` 里能看到
PNG 车体图标的红色车身、**base_link 中心是半透明红点（红≈255、绿≈蓝≈115，不是不透明纯红）
且直径取自 `display.vehicle_center_dot_size`（测试写入 12 px 并按帧缓冲量出的直径断言）**；
可传一个截图路径；无桌面/GL 时打印 SKIP 并退出 0）。

### 部署工具的路径筛选和区域创建

1. 多选站点，右键选择「修改 → 修改选中站点间路径」。默认显示两端都选中的全部路径。
   以首条有效路径为参照，同向在右侧，反向在左侧。近似垂直（90° ± 1°）的单向路径仅在
   「全部方向」中显示。双向路径在左右两侧各出现一次。切换后会全选当前结果，按 Ctrl
   点击增减选择，只有选中的路径会应用属性。
2. 在「关联区域 → 新建关联区域并添加」中，通用区域可选避让区，工作区可选工作区域或
   暂存区。保存并重开地图后，仍可在「区域站点」窗口按子类型筛选。

### 全局菜单栏的「版本帮助」

点击全局菜单栏的「版本帮助」即可查看当前版本与更新记录，无需打开地图。
按 Esc、点击标题栏的关闭图标或底部「关闭」即可继续编辑，原有选区和未保存的修改都会保留。
将 `display.menus.help` 设为 `false` 可隐藏该入口。

![版本帮助窗口](docs/version_help_2026-12-24.png)

- 在 `include/ant_ui/ui/app_version.h` 维护 ANT 版本号、发布日期和记录，重新编译生效。
  默认标题、部署页状态栏和版本帮助窗口使用同一版本号。软件名称、简介和版权在
  `include/ant_ui/ui/app_about.h` 维护。独立 ROS 编辑器使用自己的 `forklift_nav_deploy/version.h`。
- **更新记录规则**：`changeHistory` 支持 `## 版本 日期` 小标题、`-`/`*`/`+`/`•`
  无序条目、数字编号条目、普通段落与行首 `//` 注释前缀；空行只分段。写入
  `QTextBrowser` 前全部经过 HTML 转义（用户填写 `<script>`、`<img>` 等只会按字面
  显示），并关闭外部链接打开；空记录显示「暂无更新记录。」。规则说明与示例见
  `app_about.h` 文件头，渲染函数为 `renderAboutHistoryHtml()`。
- **布局**：顶部浅蓝品牌卡显示软件名、副标题、运行环境（Qt 版本 + 系统）、右侧蓝色
  版本徽标与发布日期；中段简介；下方「更新记录」浅灰滚动区；底部左侧可选编写者/
  版权，右侧 AntButton「关闭」。构造时传入 `AboutInfo` 的入口同样保留，便于测试或
  其他对话框复用同一窗口。
- **生命周期（无泄漏）**：`MainWindow::openVersionHelp()` 在栈上创建
  `ui::AboutDialog dialog(this); dialog.exec();`，返回即析构，所有 QLabel、
  QTextBrowser 文档、AntButton 波纹动画等子对象随父对象一次性释放；不保存裸指针、
  不使用 `new` + `show()`，因此没有关闭后残留窗口、重复点击堆积或忘记 `delete` 的
  路径。直接复用本窗口代码时若用堆分配，`AboutDialog` 的 Q_OBJECT 父对象析构与
  Qt 对象树仍可正确回收（冒烟测试验证 `WA_DeleteOnClose` 关闭后 `QPointer` 自动置空、
  宿主无残留）。
- 独立冒烟：`test/qmake/about_dialog_smoke.pro`（与快捷键一览相同的独立 qmake 工程，
  不依赖 GTest/CMake；Windows 下可设 `QT_QPA_PLATFORM=offscreen` 与
  `QT_QPA_FONTDIR=C:\Windows\Fonts` 运行）。覆盖默认信息、渲染与 HTML 转义、空字段、
  空记录、自定义信息、纯文本显示、关闭按钮/Esc、有父窗口的遮罩模式与关闭删除；
  可传截图路径输出窗口 PNG。
- `test/qmake/editor_features_smoke.pro` 使用临时地图验证全局菜单栏的「版本帮助」点击操作、部署工具顶栏、
  方向筛选、双向路径拆分、区域创建和保存重开。可用独立目录运行 qmake 和 mingw32-make。

### Ant 风格基础控件（设置窗口）

设置窗口是第一个整体采用 Ant 风格控件的页面：`ui::AntButton`、`ui::AntBaseInput`、
`ui::AntBaseDoubleSpinBox`、`ui::AntComboBox` 均为本仓本地移植，构建/运行不读取仓库外
参考工程，也不引入 DesignSystem / MaskWidget / TransparentMask / PopupViewController /
QtSvg 依赖；浅色调色板与几何常量集中在 `include/ant_ui/ui/ant_style.h`（不是第二套主题
系统；深色页面后续再扩展）。

- 按钮：Primary（Ant 蓝底白字、主操作）/ Secondary（白底描边、次操作），点击波纹、
  图标+文字、禁用/聚焦态；字号跟随应用字体配置，不写死。
- 输入框：QProxyStyle 自绘圆角面板，悬停/聚焦主色边框与聚焦内发光；不使用 objectName
  识别控件，业务对象名（`settingsVehicleHost` 等）保留给测试/查找。
- 数字框：控件自身 QSS（属性选择器，不受祖先样式表 objectName 规则影响）画 2px 圆角
  边框，右侧上下箭头用 QPainter 绘制并按悬停滑入；端口/字号 `setDecimals(0)` 即为整数框。
- 下拉框：`QComboBox` 子类，保留 `addItem` / `findData` / `currentData` /
  `currentIndexChanged` / `activated` API；字段白底 6px 圆角、悬停/展开主色描边、
  QPainter 灰色下箭头；弹层是独立 `Qt::Popup` 圆角白卡，36px 行高、悬停/选中态、
  滚动条、屏幕边缘上翻和 6px 阴影，打开时 120ms 淡入。只支持扁平单选；设置页 4 个
  下拉框对象名不变。不做二级子项和多选。
- 范围：仅设置窗口；其他对话框底部按钮仍走 `addActionButton()`，部署工具页与全局样式
  未改。文件清单、参考组件逐项对照与差异见
  [docs/ant-controls-component.md](docs/ant-controls-component.md)。

### 通用弹窗（参考 QtAntWidgets DialogViewController）

`src/ui/ant_dialog.*` 是设置、初始化位置、车体文件浏览器、地图视图共用的弹窗外壳。
交互参考 QtAntWidgets 的 `DialogViewController`（遮罩联动、居中、淡入缩放、
可配置点遮罩关闭），但按本项目 Qt5 Widgets 技术栈自研，不引入
QtSvg/DesignSystem/MaskWidget 依赖，也不复制参考工程源码。

- **overlay 模式（有父窗口）**：QDialog 铺满父窗口客户区，窗口自身绘制约 45%
  暗色遮罩，卡片居中；遮罩和卡片在同一个窗口模态窗口里，因此点遮罩能正常收到
  事件（独立 MaskWidget 会被 Qt 窗口模态挡住）。
- **card 模式（无父窗口/地图视图）**：窗口大小等于卡片大小；地图视图用 card 模式
  避免 QOpenGLWidget 在全窗口透明覆盖层下的合成风险。
- 卡片包含标题/副标题/关闭按钮/正文/底部操作区；打开时 180ms 淡入 + 卡片
  94%→100% 缩放，关闭不延迟（`accept()/reject()` 立即返回）。
- 底部按钮默认由 `addActionButton()` 创建（QSS 统一样式）；需要自绘按钮类时用
  `addFooterButton()` 把已创建的按钮加入底部（设置窗口的 AntButton 走这条路径）。
- 标题栏可拖动，右下角握把可缩放（设置/车体文件浏览器/地图视图）；初始化位置固定尺寸。
- 设置/初始化位置/车体文件浏览器点遮罩**不关闭**（保护未保存内容与读写状态）；
  只读预览点遮罩关闭。Esc、关闭按钮、取消都走 `reject()`；读写忙碌时关闭按钮禁用，
  Esc/遮罩也被子类 `reject()`/`closeEvent()` 保护。
- QMessageBox 和 `forklift_nav_deploy` 旧对话框本批未迁移，仍是原生外观。

独立冒烟：`test/qmake/ant_dialog_smoke`（overlay/卡片/遮罩点击/拖动/缩放/
Esc/关闭按钮/exec 模态；可选输出宿主+overlay 合成截图）。无显示器环境运行时
设置 `ANT_DIALOG_SMOKE_OFFSCREEN=1`（offscreen 插件不加载系统字体，截图文字会缺失）。

### 可拖动页签（QDockWidget 原生能力）

| 操作 | 结果 |
|---|---|
| 拖动页签 | 与其它页签交换位置 |
| 把页签拖出窗口 | 变成独立浮动窗口 |
| 把浮动窗口拖回页签栏 | 重新合并为页签 |
| 窗口 → 各模块名 | 跳到对应页签（打勾表示当前页） |

开启的 Dock 选项：`AnimatedDocks | AllowNestedDocks | AllowTabbedDocks | GroupedDragging`；
每个模块 Dock 均为 `DockWidgetMovable | DockWidgetFloatable | DockWidgetClosable`。

**停靠时不显示 Dock 标题栏**：页签栏已提供标题与切换入口，再画一条
「标定工具 + 浮动/关闭按钮」既重复又占高度。因此模块 Dock 停靠时安装高度为 0 的
自定义标题栏（`setTitleBarWidget(new QWidget)`），拖动仍由页签栏负责；
一旦浮出成独立窗口，`topLevelChanged` 会恢复系统标题栏，保证浮动窗口可拖动、可关闭。

主窗口的中央控件是隐藏的空 `QWidget`，因此模块页签占满整个窗口区域。

「窗口」菜单随当前页签动态刷新：可跳转页签、恢复该页默认布局、显示/隐藏该页各个 Dock。

### 点击置顶

应用级事件过滤器（装在 `qApp` 上）在 `MouseButtonPress` 时把被点击的顶层窗口
`raise()` + `activateWindow()`，因此浮出的模块 Dock 被点击后会升到最前。

- **不**用 `isActiveWindow()` 做前置判断：窗口可能仍是活动窗口、只是被其它程序遮挡，
  此时点击必须把它抬到最上层（对已是顶层的窗口重复 `raise()` 无副作用）；
- `QApplication::activePopupWidget()` 非空（菜单/下拉框展开中）时跳过，
  以免对 popup 调用 `activateWindow()` 导致菜单提前关闭；
- `Popup` / `ToolTip` 类型的顶层窗口同样不处理；
- 析构时先从 `qApp` 摘除过滤器——`qApp` 生命周期长于主窗口，
  不摘除会在退出时向已销毁对象派发事件。

### 浮出窗口关闭 → 自动拖回

关闭浮出的模块 Dock 时**不隐藏**它，而是自动收回主窗口页签并前置主窗口：

- `eventFilter` 拦截 `QEvent::Close`，`ignore()` 后调用 `restoreDock()`：
  `setFloating(false)` → `show()` → `raise()` → 主窗口 `raise()/activateWindow()`；
- 拦截后用 `shuttingDown_` 标记在退出流程中放行，避免对销毁中的窗口操作；
- `ensureVisiblePage()` 兜底：中央控件是隐藏的，若所有模块页都不可见，
  主窗口会塌缩得几乎没有内容（看起来像"窗口不见了"），此时强制显示第一页。

> 注意：被嵌入的编辑器是**外部进程的 X 窗口**，其鼠标事件不经过 Qt 事件循环，
> 因此点击嵌入区域不会触发置顶逻辑；点击页签栏、菜单、状态栏、Dock 等内容区
> 均会正常置顶。

| 标签页 | 内容 |
|---|---|
| 部署工具 | **默认嵌入态**：启动即自动拉起并嵌入编辑器；中央画布只显示工具窗体（侧边/底部 Dock 默认隐藏，可在「窗口」菜单打开）。该页控制栏只保留「监听设置」与状态文字，启动/停止/切换独立窗口三个按钮已移除 |
| 标定工具 | 空白模块壳（资源树 + 属性面板 + 日志面板） |
| 工具1 | **协议调试台**：ROS 发送部分 / 本软件及网关整合部分两栏，见上文「工具1：协议调试台」 |
| 工具2 | 空白模块壳（资源树 + 属性面板 + 日志面板） |

话题前缀路由（[topic_router.cpp](src/protocol/topic_router.cpp)）：

| 前缀 | 目标页 |
|---|---|
| `/chassis/`、`/nav/`、`/map/` | 部署工具 |
| `/calib/` | 标定工具 |
| `/tool1/` | 工具1 |
| `/tool2/` | 工具2 |

未命中任何前缀的话题回落到「部署工具」，并在通信日志中标注未路由。

启动后自动监听 `0.0.0.0:9201`（地址/端口见 `ant_ui.json` 的 `protocol.server` 段，
`--listen <端口>` 只覆盖端口），系统侧可直接下发协议帧。

### 编辑器嵌入

启动 ant_ui 时会**自动**用 `roslaunch forklift_nav_deploy forklift_nav_editor.launch`
拉起编辑器（失败只在状态栏提示，不弹模态框），并按 `_NET_WM_PID` 在进程树中查找其窗口，
嵌入「部署工具」页。也可在回退构建的「部署工具」页控制栏手动启动
（全局「运行」菜单已隐藏）。

该页的侧边/底部 Dock（资源树、实时数据、通信日志、编辑器输出）**默认全部隐藏**，
中央画布只显示嵌入的工具窗体；需要时在「窗口」菜单中逐个打开。

- **启动中**：状态显示 `启动中 · PID xxx`
- **已嵌入**：右侧显示 `已嵌入`，窗口尺寸随页面自动同步
- **切换独立窗口**：把编辑器还原为独立顶层窗口
- **已退出**：显示退出码，可重新启动

> ⚠️ 嵌入依赖 X11。若在 Wayland 会话下运行，嵌入会失败并保持独立窗口显示。
> 构建时未找到 X11 则自动禁用嵌入（`ANT_UI_HAVE_X11` 未定义）。

**嵌入实现**

使用 `QWindow::fromWinId()` + `createWindowContainer()` 接管外部窗口（Qt 内嵌外部窗口的
标准路径）。两个关键处理：

1. **先解析出 client 窗口**：`findWindowsForPids()` 拿到的可能是 WM 画的 frame
   （reparent 型窗口管理器如 Mutter 会把客户端窗口嵌进 frame）。`resolveClientWindow()`
   顺着 `_NET_WM_PID` 下钻到真正的应用窗口，再交给 Qt。
2. **窗口消失后不再触碰它**：外部进程退出后，任何 X 请求都会产生
   `QXcbConnection: XCB error: 3 (BadWindow)`。因此：
   - 所有操作前先 `windowExists()` 存活检查；
   - 500 ms 定时器探测，窗口一消失立即销毁容器、清状态，并发出 `foreignWindowClosed()`；
   - `stopEditor()` **先脱离嵌入再杀进程**，避免 detach 面对已销毁窗口；
   - 进程级 X 错误处理器静默 `BadWindow`，其余错误链式转发给 Qt 的处理器
     （在 `QApplication` 构造之后安装，见 `main.cpp`）。

不采用手动 `XReparentWindow`：在 reparent 型窗口管理器下不稳定，实测会出现
「状态显示已嵌入但窗口仍在外面」的情况。

### 相关源码

| 文件 | 作用 |
|---|---|
| `src/main_window.cpp` | 菜单栏、标签页、状态栏、编辑器进程与嵌入调度 |
| `src/ui/module_window.*` | 单个标签页的 QMainWindow + Dock 管理 |
| `src/ui/deployment_page.*` | 部署工具页：控制栏 + 资源树 + 实时数据 + 日志 |
| `src/platform/process_launcher.*` | 启动/停止编辑器进程，支持进程树查询 |
| `src/platform/x11_window_finder.*` | 按 PID 查找 X11 窗口 |
| `src/platform/window_embedder.*` | 接管外部窗口并同步尺寸 |

## 构建

同一份源码支持两种构建方式，按平台选择：

| 方式 | 适用 | ROS 话题名查询 | 依赖 |
|---|---|---|---|
| **catkin**（默认） | Ubuntu 开发期 | 自动启用 | catkin + roscpp + Qt5（含私有头）+ HP-Socket |
| **标准 CMake** | Windows / 纯 Qt 环境 | 关闭 | Qt5（含私有头）+ HP-Socket |

**Qt 私有头（必须）**：地图保存/导入用的 `src/storage/zip_archive.*`
（`QZipReader` / `QZipWriter`）在 **QtGui 私有头**里，因此构建需要：

- CMake：自动取 `Qt5Gui_PRIVATE_INCLUDE_DIRS`（`CMakeLists.txt` 已加）；
- qmake：`ant_ui.pro` 已加 `QT += gui-private`；
- Ubuntu：需要装 `qtbase5-private-dev`（`tools/setup_ubuntu_laptop.sh` 与
  `install_ubuntu_laptop.sh` 的 apt 列表已包含），否则会报找不到 `private/qzipreader_p.h`。

### Ubuntu（catkin）

```bash
cd ~/catkin_ws
catkin_make --pkg ant_ui
source devel/setup.bash
```

> 笔记本只做上位机时不装 ROS，按
> [安装编译使用-Ubuntu笔记本.md](docs/安装编译使用-Ubuntu笔记本.md) 用纯 CMake 构建。

若 HP-Socket 在别处：

```bash
catkin_make --pkg ant_ui --cmake-args -DHPSOCKET_ROOT=/path/to/hp-socket
```

### Windows / 纯 Qt 构建

目标平台是 **Windows 10 / 11 x64**（只支持 64 位）。有两种做法：

**① 源码本机构建（QtCreator + Qt 5.12.8 mingw73_64）**

```bat
rem QtCreator：打开 CMakeLists.txt 或 ant_ui.pro，Kit 选 Desktop Qt 5.12.8 MinGW 64-bit
rem 或命令行：
build_win_cmake.bat        rem CMake + MinGW Makefiles
build_win_qmake.bat        rem qmake + mingw32-make
build_win_cmake.bat deploy rem 额外 windeployqt 到 build-win\dist
```

依赖（HP-Socket、yaml-cpp、libyaml 预编译库 + pcd2grid 源码）随源码包放在
`third_party/`，默认自动使用；要换成本机版本时用 `HPSOCKET_ROOT`、
`ANT_UI_YAML_CPP_ROOT`、`ANT_UI_LIBYAML_ROOT` 覆盖。pcd2grid 为 GPL-2.0-only，
分发注意见 [third_party/pcd2grid/VENDORED.md](third_party/pcd2grid/VENDORED.md)。
完整步骤与排错见 [docs/QtCreator-Windows构建.md](docs/QtCreator-Windows构建.md)。

**② 在 Ubuntu 上交叉编译（不需要 Windows 机器）**

```bash
./tools/setup_mingw_toolchain.sh --check
./tools/build_mingw_cross.sh     # -> build-mingw/dist
./tools/package_windows.sh       # -> build-mingw/ant_ui-win-x64-<版本>.zip
```

要点：

- 两种路径**同一份源码**：Windows 专属差异只有三处——剔除 POSIX 实现、
  换 `tool_shim_win` 桩、GUI 子系统（`WIN32_EXECUTABLE`）；
- `ANT_UI_WITH_ROS` 在找不到 catkin 时默认关闭，壳因此**不依赖 ROS**；
- 源文件含中文注释，MinGW 用 `-finput-charset=UTF-8 -fexec-charset=UTF-8`，
  MSVC 用 `/utf-8`；
- **不要定义 `UNICODE`**：链接的是 HP-Socket ANSI 版（`HPSocket4C.dll`），
  C API 没有 A/W 后缀，定义后宽字符串会传给窄实现（`HP_Server_Start` 失败）。
  `ant_ui.pro` 已 `DEFINES -= UNICODE _UNICODE`，CMake 默认不定义；
  `tcp_socket.cpp` 里也有编译期检查；
- MinGW 加 `-Wa,-mbig-obj`（`json_editor_widget.cpp` 等超大 TU 会超 COFF 段数上限）；
- Win32 窗口嵌入后端尚未实现，运行时会自动降级（见下）。

### 构建选项

| 选项 | 默认 | 说明 |
|---|---|---|
| `ANT_UI_WITH_ROS` | catkin 存在时 ON | 启用 ROS 话题名查询 |
| `ANT_UI_BUILD_TESTS` | ON | 构建协议单元测试 |
| `ANT_UI_EMBED_BACKEND` | `auto` | `auto` / `x11` / `none` |
| `HPSOCKET_ROOT` | `$ENV{HPSOCKET_ROOT}` 或 `third_party/hp-socket` | HP-Socket 根目录 |
| `ANT_UI_YAML_CPP_ROOT` | `third_party/yaml-cpp`（仅 MinGW） | yaml-cpp 前缀 |
| `ANT_UI_LIBYAML_ROOT` | `third_party/libyaml`（仅 MinGW） | libyaml 前缀 |

### 只构建本包（避免被工作区其他包阻塞）

```bash
cd ~/catkin_ws
cmake -S src/ant_ui -B /tmp/ant_ui-build -DHPSOCKET_ROOT=/home/dry/hp-socket
cmake --build /tmp/ant_ui-build -j2
```

该方式默认关闭 ROS；需要时加 `-DANT_UI_WITH_ROS=ON`。

## 调试流程

启动界面：

```bash
rosrun ant_ui ant_ui
```

也可以在启动时直接监听，省去点击：

```bash
rosrun ant_ui ant_ui --listen 9201
```

1. 用 **协议 → 开始监听…** 选择端口（默认 `9201`），或用 `--listen` 启动时自动监听。
2. 发送一帧（任选其一）：

   ```bash
   # 纯协议客户端
   rosrun ant_ui send_topic.py \
     --host 127.0.0.1 --port 9201 \
     --topic /chassis/battery --op publish --mode data \
     --msg-type custom_msgs/BatteryState \
     --json '{"voltage":48.2,"percent":86}'
   ```

   ```bash
   # ROS 话题桥接：订阅后自动转发
   rosrun ant_ui ros_topic_bridge.py \
     --host 127.0.0.1 --port 9201 \
     --topic /chassis/battery:custom_msgs/BatteryState
   ```

   再用 `rostopic pub` 手动发布，桥接脚本会把消息转成协议帧：

   ```bash
   rostopic pub -r 1 /chassis/battery custom_msgs/BatteryState \
     "{voltage: 48.2, percent: 86}"
   ```

3. 打开「工具1」页：
   - `op=publish` 的 ROS 数据在左栏，按话题汇总并可查看解析载荷 / 原始 body / 整帧 HEX；
   - pong / status / fs / subscribe / add 与协议错误在右栏，详情含路由结果和原始帧。

监听控制由主窗口持有：入口是**工具1页右上角的「监听设置…」按钮**（打开设置窗口的
「网络 → 本机监听」页并选中该行）。状态栏显示客户端链路；工具1页右上角也可直接
**连接车体…**；不再提供独立的调试窗口。

### 无界面自检

```bash
rosrun ant_ui ant_ui --selftest 19201
```

本机启动服务端与客户端，回环发送一帧并校验 `reserved`、`frameBytes` 与 topic，成功输出 `-> OK` 并返回 0。

排查收帧时可打开跟踪输出：

```bash
ANT_UI_TRACE=1 rosrun ant_ui ant_ui --listen 9201
```

收到的每一帧会以 `[ant_ui] RX …` 打印到 stderr。

## 协议示例

全部用例（publish / subscribe / add × data / file、六个模块路由、各类非法请求）见
[协议示例集.md](docs/协议示例集.md)。快速查看或发送：

```bash
python3 tools/protocol_examples.py --list
python3 tools/protocol_examples.py --dump publish_battery --hex
python3 tools/protocol_examples.py --send-all --port 9201
python3 tools/protocol_examples.py --send-invalid --port 9201
```

## 测试

```bash
catkin_make run_tests_ant_ui
# 或直接运行
./devel/lib/ant_ui/ant_ui_protocol_test
```

覆盖：帧头字节序、空 body、半包、粘包、垃圾前缀重同步、超长 body、`reserved` 保留、模块前缀路由、非法字段、`content.mode` data/file 约束，以及业务层文件路径的实际读取与读取失败路径；工具1 调试台另含 `ant_ui_debug_store_test`（解析/分类/过滤/聚合/上限）与 `ant_ui_tool1_page_test`（offscreen 页面冒烟）。地图 zip 另含 `ant_ui_zip_test`（打包/解包/白名单/大小上限），未连接提示另含 `ant_ui_connection_prompt_test`（角标/首次提示/间隔重复/离线抑制）。

## 文件说明

| 路径 | 作用 |
|---|---|
| `src/protocol/frame_codec.*` | v1（8 字节）/ v2（16 字节）帧头编解码与流式解帧 |
| `src/protocol/topic_router.*` | JSON body 校验、模块前缀路由 |
| `src/protocol/file_payload.*` | 文件路径读取与展示（新协议文件帧只走 `content.filepath`） |
| `src/protocol/message_dispatcher.*` | 业务层：路由 + 载荷解析（含文件读取），结果供各模块消费 |
| `src/protocol/vehicle_server.*` | HP-Socket TCP 服务端（监听） |
| `src/protocol/vehicle_client.*` | HP-Socket TCP 客户端（连接） |
| `src/debug/debug_frame_store.*` | 工具1 调试台数据层：解析、分类、过滤、话题聚合、容量上限 |
| `src/ui/tool1_debug_page.*` | 工具1 调试台页面：ROS 发送部分 / 本软件及网关整合部分 |
| `src/ui/ant_dialog.*` | 通用弹窗外壳：overlay 遮罩 / 居中卡片 / 标题关闭 / 拖动缩放 / 显隐动画；`addFooterButton()` 支持宿主自建按钮类 |
| `src/ui/about_dialog.*`<br>`include/ant_ui/ui/about_dialog.h` | 菜单栏「版本帮助」窗口：浅色 AntDialog 卡片、版本徽标、运行环境、可滚动更新记录、关闭按钮；`renderAboutHistoryHtml()` 纯文本转义渲染 |
| `include/ant_ui/ui/app_about.h`、`include/ant_ui/ui/app_version.h` | 软件信息、当前版本、发布日期与更新记录 |
| `src/ui/ant_combo_box.*` | 设置窗口下拉框：`QComboBox` 子类 + 自绘字段 + `Qt::Popup` 圆角阴影弹层；保留 `addItem/findData/currentData` 与索引/激活信号，支持键盘选择、长列表滚动和屏幕边缘上翻 |
| `src/ui/settings_dialog.*` | 全局设置窗口：基础设置 / 网络 / 主题 / 关于；网络页连接表、本机网卡只读列表与链路状态条；主题页界面字体/字号与画布配色；按钮/输入框/数字框/下拉框为本地 Ant 控件（AntButton / AntBaseInput / AntBaseDoubleSpinBox / AntComboBox） |
| `src/ui/material_progress_bar.*` | 自包含 Material 风格圆角进度条：确定进度平滑过渡、不确定进度循环滑块；颜色读取当前界面主题，不依赖 DesignSystem |
| `src/ui/point_cloud_transfer_progress_dialog.*` | 点云导入/导出共用进度窗口：阶段、当前文件、进度条、文件计数和可选取消请求 |
| `include/ant_ui/storage/zip_archive.h`<br>`src/storage/zip_archive.cpp` | 地图 `.zip` 归档：平铺六个 JSON 打包、按 basename 白名单解包（兼容 zip 内子目录、防 zip-slip）、目录打包；QtGui 私有头（`QZipReader`/`QZipWriter`） |
| `include/ant_ui/ui/vehicle_connection_prompt.h`<br>`src/ui/vehicle_connection_prompt.cpp` | 未连接车体提示调度：启动约 0.8 s 首次、按 `deployment.connection_prompt_interval_minutes` 重复、断线立即、关闭弹窗后继续、离线连接后本次运行不再提示 |
| `include/ant_ui/ui/vehicle_connection_prompt_dialog.h`<br>`src/ui/vehicle_connection_prompt_dialog.cpp` | 未连接提示窗：IP + 端口 + 「连接车体」/「我已知晓，开启离线连接」/「关闭弹窗」 |
| `include/ant_ui/protocol/config_edit.h` | 统一配置的定点写回：读取/保存 `display.font_family` / `font_size`，保留注释与其他段 |
| `tools/ros_topic_bridge.py` | ROS 话题 → 协议 TCP 桥接 |
| `tools/send_topic.py` | 纯协议发送脚本（无 ROS 依赖） |
| `tools/protocol_examples.py` | 全场景示例生成/发送（17 个合法 + 11 个非法用例） |
| `docs/协议示例集.md` | 各用例的请求体、帧长、帧头、HEX 与实测结果 |
| `docs/通信协议方案讨论.md` | 协议选型与备选方案讨论 |

## 搜索定位、避障预览与点云传输状态

- 部署工具页「搜索」弹窗使用 `ID`、`站点名称`、`点类型` 三列表格，单击任意一行定位当前楼层站点；定位后切为俯视正交、清除平面旋转，比例固定为 40 逻辑像素/米，即标尺相邻主刻度相隔 2 m（仍可随后自由缩放）。
- 避障范围预览只输出左右边界和前后端线，不再生成「左/右/前/后 + 数值」文字标记；普通站点与路线标签不受影响。
- 点云导入、导出使用自绘的 `MaterialProgressBar` 风格进度窗口：有可计数阶段时显示确定进度，读取/下载无总量时显示不确定进度。成功后在进度窗关闭时用非模态状态消息弹窗列出实际加载或保存的文件；失败、取消、自动加载不弹成功回执。
- 部署工具栏尺寸（顶栏高度、顶部/左侧 action 图标与按钮文字、悬停提示字号、右侧页签的高度/最小宽度/文字以及右侧工具栏宽度）统一在 `ant_ui.json` 的 `display` 段配置，设置窗口不再提供这些项；修改配置文件后重启生效。

## 当前限制

- 只做协议收发与调试；`op` 尚未驱动真实业务动作。
- 无鉴权、无 TLS、无 CRC；协议完整性依赖 TCP。
- `content.mode=file` 的 `filepath` 在客户端模式下会通过文件服务读取车体路径；工具2 等业务实现待接入。
- 工具2 仍为空白，业务实现待接入。
- 工具1 调试台只显示收到的帧；本软件发出的 ping / subscribe / fs 请求不单独列出。
- `content.mode=file` 的内容展示在「部署工具」页的实时数据面板（字段表 + 完整载荷）；工具1 调试台只显示协议摘要，不展开文件内容。
- 全局菜单默认可见项从左到右为“文件、车体文件、窗口、日志、设置、快捷键、版本帮助”
  （“导出”“运行”默认隐藏）；每一项的显示/隐藏由 `ant_ui.json` 的 `display.menus`
  控制（全隐藏时菜单栏整体隐藏），不提供快捷命令栏；设置可打开全局设置窗口。
  「快捷键」与「设置」同为直接点击入口：点击打开只读的快捷键一览窗口（不是下拉菜单）；
  点击「版本帮助」直接打开版本信息与更新记录窗口。
- 「设置 → 网络」目前只配置车体网关连接与本机监听、只读展示本机网卡；车体（SRC）
  网卡 IP、DHCP/静态切换、WiFi 扫描需要车体侧新接口，程序不代改。
- 「设置 → 主题」提供界面字体/字号与地图画布配色；界面整体深色皮肤仍未接入。
- 路由到“部署工具”的 topic（`/chassis/*`、`/nav/*`、`/map/*`）暂未配置页面，只更新状态栏。

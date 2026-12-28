# ANT —— 叉车上位机壳 + 部署工具

Windows 10/11 x64 上的叉车上位机界面程序（`ant_ui`），以及被它吸收为「部署工具」页的
地图/JSON 编辑器（`forklift_nav_deploy`）。`ant_ui` 不直连 ROS master，只通过
HP-Socket TCP 接收协议帧并按 topic 分发到各模块页。

## 目录地图（各级目录含义）

本仓按 **仓库根 → `src/` 包 → 包内一级目录 → 模块/子目录** 四级组织。下表从外到内说明每一级目录
的职责；只解释“目录”，包根的构建入口与配置模板随表说明，不逐个文件展开。

- `†` 标记的是构建/运行产物或 IDE 本地状态，已被 `.gitignore` 排除，**不属于源码布局**，可随时删除重建；
- 目录规则（新文件放哪、分层依赖方向、命名、纳管/归档判据）以
  [docs/目录规范.md](docs/目录规范.md) 为准，这里只做导航；
- 目录调整后，请同步本表、`docs/目录规范.md` 与对应包的 README。

### 第 0 层：仓库根

| 路径 | 含义 |
|---|---|
| `src/` | 三个 ROS 包（按 catkin 约定放在 `src/<pkg>/`）；`ant_ui` 也可脱离 ROS 用纯 CMake 构建 |
| `docs/` | 跨包文档与仓库级规范，索引见 [docs/README.md](docs/README.md)，含归档区 `遗留文件/` |
| `samples/` | 演示样例数据：地图 JSON、点云 PCD、车体 STL、界面截图；不是工具自带样例 |
| `scripts/` | 仓库级脚本：`scripts/QtPack.bat`（一键打包）、`scripts/check-sources.ps1`（静态校验） |
| `dist/`† | `QtPack.bat` 的 Windows 发布目录（exe + Qt DLL + 平台插件 + 配置 + 安装说明），每次重建 |
| `debug_shots/` | 界面调试截图（设置/对齐等对话框），仅作排查对照，不参与构建 |
| 根文件 | `README.md`、`.gitignore`（纳管范围）、`.gitattributes`（行尾）、`.editorconfig`（缩进/编码） |
| 生成目录† | `.build/`、`build/`、`build-*/`、`out/`、`Debug/`、`Release/`，以及 QtCreator 就地构建留下的 `src/ant_ui/release/`、`src/ant_ui/debug/` |

> 运行期还会在用户目录/程序目录产生 `appcache/`、`vehicle-save-targets/`、`pending-upload.json`，
> 同样不入库。根 `dist/` 是**本机 QtPack 发布产物**，与交叉编译脚本产出的
> `src/ant_ui/build-mingw/dist/` 不是同一个目录。

### 第 1 层：`src/` 的包

| 包 | 含义 |
|---|---|
| `src/ant_ui/` | 主程序（Qt5 Widgets + OpenGL 3.3）：Windows 交付目标，Ubuntu 可交叉编译；不直连 ROS master，只收协议帧并按 topic 分发。构建/配置/页面行为见 [src/ant_ui/README.md](src/ant_ui/README.md) |
| `src/forklift_nav_deploy/` | 部署工具本体（ROS1 Noetic 包）：地图编辑器 + 车体网关；`ant_ui` 只按清单吸收其可移植子集，不改包内结构。见 [其 README](src/forklift_nav_deploy/README.md) |
| `src/warehouse_msgs/` | 车体 ROS 消息包（含 `control/KeyboardControl.msg`）：`ant_ui`（经网关）与车体控制器共用。见 [其 package.xml](src/warehouse_msgs/package.xml) |

`src/<pkg>` 这一层是 catkin 工作区的约定，也让 `src/ant_ui/tools/package_windows_source.sh`
与 `src/ant_ui/tools/perf_check.sh` 里 `$WS/src/<pkg>` 的取法成立。

### 第 2 层：`src/ant_ui/` 包内一级目录

| 目录 | 含义 |
|---|---|
| `src/` | 实现源码；根下 `main.cpp`、`main_window.cpp` 是组合根（菜单/页签/状态栏/接线） |
| `include/ant_ui/` | 对外头文件；与 `src/` 同构镜像（接口/实现分离），模块见下一节 |
| `shims/` | 依赖替身层：让工具的 POSIX/ROS/PCL 源码能在 Windows + Qt 下编译 |
| `third_party/` | 随包 Windows x64 预编译依赖（HP-Socket / yaml-cpp / libyaml），离线可构建 |
| `test/` | 测试：按“能否脱离窗口运行”分层，见下一节 |
| `tools/` | 开发脚本：交叉编译、打包、安装、协议样例、黄金数据生成、图标生成、链路/性能检查 |
| `cmake/` | CMake 模块：`ToolSources.cmake`（生成 `ant_ui_tool.pri`）、`StripNonBmp.cmake`、`toolchain-mingw64.cmake` |
| `resources/` | 资源原件：`ant_ui.qrc`/`ant_ui.rc` 引用的 logo、日志图标、`icons/`（Font Awesome SVG + NOTICE） |
| `packaging/` | 随发布包的一键安装脚本（`windows/install_ant_ui.bat`、`.ps1`） |
| `docs/` | 包内文档：协议规范、架构、构建、验收、运行手册；索引见 [docs/README.md](docs/README.md) |
| `release/`†、`debug/`† | QtCreator/qmake 就地构建产物（`.gitignore` 已排除；不是 `src/debug/` 模块） |

包根另有构建入口与配置模板：`CMakeLists.txt` / `ant_ui.pro` 两条构建入口；
`ant_ui_tool.pri` 由 `cmake/ToolSources.cmake` 生成；`ant_ui.json` 是统一配置模板；
`topics.all.json` 是协议调试台「全收上行话题」的配置样例；`package.xml` 是 catkin 清单；
`build_win_qmake.bat` / `build_win_cmake.bat` / `build_win_yaml_cpp.bat` 与
`install_ubuntu_laptop.sh` 是构建/安装入口。

### 第 3 层：`src/ant_ui/` 的模块与分层

依赖只允许自上而下：`app（组合根）→ ui/view/tool/debug → storage → protocol → platform/shims`；
下层不得反向 include 上层。模块目录在 `include/ant_ui/<模块>/`（接口）与 `src/<模块>/`（实现）中各有一份。

| 模块 | 职责 | 边界 |
|---|---|---|
| `protocol/` | v1（8 字节）/v2（16 字节）帧编解码、连接、topic 路由、文件服务客户端、远端缓存、链路健康 | 不放 Qt 控件与页面 |
| `storage/` | 配置存取 `config_store`、本机文件系统 `remote_fs`、车体文件系统 `remote_vehicle_fs` | 不放渲染与控件 |
| `view/` | 相机、GL 画布、Marker、点云、STL、文字布局、标尺、线段几何、字体归一化 | 不放页面/对话框（`font_settings` 是已知例外） |
| `ui/` | 页面、窗口、对话框、设置窗口、部署工具页、工具1 调试台，以及 UI 邮箱/路由/卡顿监控 | 不放协议解析与文件格式解析 |
| `tool/` | 部署工具页宿主 `json_editor_page` 与专用面板（属性/站点/路线/标尺/初始化位置/控制页/车体配置 IO） | 不放通用组件（应下沉到 `view/`、`ui/`） |
| `teleop/` | 键盘点动：`solver`（WASD → 固定线速度/±90° 转向角）、`encoder`（`warehouse_msgs/KeyboardControl` 编码）、`controller`（启停/固定速度发送/失焦清键/遥测） | 不放界面 |
| `debug/` | 工具1 调试台数据层：帧解析、分类、过滤、容量上限 | 不放界面 |
| `platform/` | 进程启动、窗口嵌入、X11 窗口查找 | 不放业务逻辑 |
| 包根 `src/main.cpp`、`src/main_window.cpp` | 组合根：菜单、模块页签、状态栏、编辑器进程与嵌入调度 | — |

**`shims/`（依赖替身）**

| 目录 | 职责 |
|---|---|
| `compat/` | 工具源码的最小 ROS/`geometry_msgs`/`std_msgs`/`visualization_msgs`/`sys/file.h` 替身；真依赖 ROS 运行时就在编译期失败 |
| `tool_shim/` | 工具控件替身：`RvizEmbedWidget` 等，内部托管 `view/GlMapView`；`*_compat.cpp` 是实现 |
| `tool_shim_win/` | Windows 上替换 POSIX 实现（音频试听、部署检查桩） |

三者的 `INCLUDEPATH` 顺序有意义：`tool_shim_win` → `tool_shim` → `compat` 必须排在工具源码之前。

**`test/`（按能否开窗分层）**

| 目录 | 判据 |
|---|---|
| `unit/` | 纯逻辑，不打开窗口（Qt Core/Gui） |
| `integration/` | 需要 mock 网关或进程内服务器 |
| `gui/` | 需要 Qt Widgets/OpenGL，用 `QT_QPA_PLATFORM=offscreen` 跑 |
| `support/` | 测试替身与 fixture 头（mock 网关、信号配置 fixture、GTest 兼容头） |
| `data/` | 测试数据（协议黄金样例、自动 IP 用例） |
| `qmake/` | 无 CMake/GTest 时的单条测试 qmake 工程 |

新测试先判断“能不能脱离窗口跑”：能放 `unit/`，需要窗口放 `gui/`，需要网络放 `integration/`；
套件覆盖面与运行方式见 [src/ant_ui/README.md §4](src/ant_ui/README.md#4-单元测试)。

**`third_party/`（随包第三方依赖）**

| 目录 | 内容 |
|---|---|
| `hp-socket/` | HP-Socket 6.0.9 C API：`include/hpsocket/` + `lib/HPSocket4C.lib` + `bin/HPSocket4C.dll` |
| `yaml-cpp/` | yaml-cpp 0.6.3 头文件 + `lib/libyaml-cpp.a` |
| `libyaml/` | libyaml 0.2.x 头文件 + `lib/libyaml.a` |
| `pcd2grid/` | pcd2grid 0.1.0 源码（点云地面过滤 + XY 栅格；GPL-2.0-only，随 ant_ui 编入） |

前三个目录的二进制必须入库（源码包解压后即可离线构建）；MinGW/GCC 7.3 ABI 与重新生成方法见
[src/ant_ui/third_party/README.md](src/ant_ui/third_party/README.md)。
`pcd2grid/` 是源码库而不是预编译库，许可与分发注意见
[pcd2grid/VENDORED.md](src/ant_ui/third_party/pcd2grid/VENDORED.md)。

### 第 2–3 层：`src/forklift_nav_deploy/`

| 目录 | 含义 |
|---|---|
| `include/forklift_nav_deploy/` | 公共头，按模块分 `bus/` `core/` `export/` `json/` `loader/` `manager/` `point_cloud/` `ui/` `utils/`；`ui/` 下还有 `dialogs/` `handlers/` `layout/` `station_module/` `undo_redo/`；根下 `version.h` |
| `src/` | 与 `include/` 对应的实现；`ui/` 是编辑器主窗口/画布/面板/对话框/handler |
| `src/bus/` | 车体网关：帧与编解码、话题表/槽、ROS 桥、文件服务、gateway server/main、路径与投影 |
| `src/core/` | 基础数据结构：`enums`、`map_data`、`station`、嵌套模型 |
| `src/export/` | TXT → JSON 导出 |
| `src/json/` | JSON v2 文档/工作区/服务、持久化 `durable_io`、曲线拟合、批量加点、Marker 生成 |
| `src/loader/` | TXT 加载 |
| `src/manager/` | 地图管理与服务 |
| `src/point_cloud/` | 点云管理、点云出图、点云控件 |
| `src/ui/` | 编辑器组件：主窗口、JSON 编辑器、画布、属性/站点/路线面板、曲线与各类对话框、声光配置、车体模型/错误监控 |
| `config/` | `bus.yaml`（网关监听/沙箱/话题/声光白名单）、rviz 配置、`pointcloud_to_image.yaml` |
| `launch/` | `bus_gateway.launch`、`forklift_nav_editor.launch` |
| `maps/load/` | 工具自带 TXT 样例（11 个旧格式文件，TXT 链路回归用） |
| `models/` | 车体 STL 模型与说明（默认模型规则见包内 README / `models/README.md`） |
| `schema/schema_v2/` | JSON v2 契约：6 个 `*.schema.json` + `example/` + `converted/`（CMake 测试读取的样例）+ README |
| `docs/` | 工具文档；`<topic>_<date>/` 保存当次复现日志与截图，属审计证据、随仓库保留 |

`ant_ui` 只按源清单吸收工具的可移植子集，不改包内目录结构；包内目录树见
[src/forklift_nav_deploy/README.md](src/forklift_nav_deploy/README.md)。

### 第 2 层：`src/warehouse_msgs/`

车体 ROS 消息包；键盘点动使用 `msg/control/KeyboardControl.msg`（`header`、`twist`、
`mode`、`lift`、`tilt`、`lift_speed_percent`、`tilt_speed_percent`），
`msg/KeyboardControl.msg` 是指向它的转发文件。`linear.x` 为 km/h，`angular.z` 为转向角 rad；
`mode/lift/tilt` 为 uint8 枚举。详见消息内注释。

### 第 2–3 层：`docs/` 与 `samples/` 的子目录

| 路径 | 含义 |
|---|---|
| `docs/README.md` | 文档索引：跨包文档与包内文档 |
| `docs/目录规范.md` | 目录布局、分层与依赖方向、命名、纳管范围、整理记录（**规则以此为准**） |
| `docs/车体手动点动数据流与接口方案.md` | 笔记本 ↔ 网关 ↔ 车体的手动点动数据流与接口方案（客户端键盘点动已实现，车体控制器待接） |
| `docs/HP-Socket网络通信框架开发指南.pdf` | 第三方通信库参考手册 |
| `docs/遗留文件/` | 归档区：`HPSocket源码片段/`、`旧TXT编辑器/`、`旧图标/`（含 `icons/`）、`一次性探针/`（`auto_probe/`、`v2_gateway_probe/`）、`手工验收程序/` |
| `samples/maps/floor1/` | JSON v2 单层最小地图（`meta`/`nodes`/`edges`/`bindings`/`zones`/`landmarks`） |
| `samples/maps/load/` | 较大的一层地图（大图加载与取景验证） |
| `samples/pointclouds/` | 两份 PCD + `map_transforms.yaml`（点云→楼层显示偏移配置） |
| `samples/models/` | 车体 STL 样例 |
| `samples/screenshots/` | 文档配图来源 |

用法与“与包内样例的区别”见 [samples/README.md](samples/README.md)。

### 怎么用这张地图

- 找**构建入口/配置模板**：看第 2 层包根表（`CMakeLists.txt`、`ant_ui.pro`、`ant_ui.json`）。
- 找**某个功能的实现**：先看第 3 层模块表，再看 `include/ant_ui/<模块>/` 的接口；工具编辑逻辑在
  `src/forklift_nav_deploy/src/`，嵌在 ant_ui 里的那一层外壳在 `src/tool/`。
- 找**文档/样例/脚本**：`docs/README.md`（索引）、`samples/README.md`（样例）、`scripts/`（仓库级脚本）。
- `†` 目录是生成物，删除后重新构建即可，不要提交。

## 构建

**Windows（交付目标）**——Qt 5.12.8 `mingw73_64`：

```bat
cd src\ant_ui
build_win_qmake.bat            :: qmake + mingw32-make
build_win_cmake.bat            :: 需要 CMake 在 PATH 里
build_win_cmake.bat deploy     :: 附带 windeployqt -> build-win\dist
```

可用环境变量覆盖：`QTDIR`、`MINGWDIR`（默认 `C:\Qt\5.12.8\mingw73_64`、
`C:\Qt\Tools\mingw730_64`）。

**Ubuntu（catkin 工作区）**：

```bash
catkin_make -DCATKIN_WHITELIST_PACKAGES="ant_ui" -j8
```

**纯 CMake（无 ROS）**：

```bash
cmake -S src/ant_ui -B build -DANT_UI_WITH_ROS=OFF
cmake --build build -j8
```

细节（配置项、`ant_ui.json` 全部键位、部署工具页行为）见
[src/ant_ui/README.md](src/ant_ui/README.md)。

## 测试

```bash
# 纯 CMake 构建后（需要 GTest）
cd build && ctest -R ant_ui --output-on-failure

# 没有 CMake / 没有 GTest 系统包时，单独 build 一条测试：
set GTEST_ROOT=<gtest 前缀>
cd src/ant_ui/test/qmake && qmake frame_pipeline_test.pro && mingw32-make
```

测试分层与各套件覆盖面见 [src/ant_ui/README.md](src/ant_ui/README.md#4-单元测试)。

## 校验

改了源码清单或目录后，先跑静态校验（不需要 CMake、不需要编译）：

```powershell
powershell -ExecutionPolicy Bypass -File scripts\check-sources.ps1
```

它核对：构建清单里每个路径真实存在、`#include "ant_ui/…"` 都能解析、源码树没有
构建产物残留、构建/资源清单与 `#include` 不引用仓库外绝对路径、文档相对链接不断，
并报告跨层依赖。

## 目录约定

布局、分层规则、命名规范、哪些东西绝不能进仓库，以及本次整理做了/没做什么，
详细规则都在 [docs/目录规范.md](docs/目录规范.md)；各级目录的含义见上文「目录地图」。

## 已知待办（整理遗留）

- HP-Socket 上游片段（`HPSocket.cpp`、`HPSocket4C.cpp`）已归档到
  `docs/遗留文件/HPSocket源码片段/`，不参与构建（`ant_ui.pro` 中有说明）；项目只链接
  `src/ant_ui/third_party/hp-socket/` 的 `HPSocket4C.lib/.dll`。
- 命名空间沿用旧名（如 `ant_ui::launcher` 现位于 `src/platform/`）：目录已按职责
  重组，符号改名留作独立一次提交。
- CMake 分支未在本机验证（本机无 cmake），需在装有 CMake 的机器上跑一次
  `cmake -S src/ant_ui -B build -DANT_UI_WITH_ROS=OFF`。

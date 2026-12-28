# 阶段 C 验收（W6「让它能交付」）

> 注（2026-11-27 目录整理）：本文是当时的验收记录，正文保留原始路径。文中出现的 `tool_shim/`、`compat/`、`src/launcher/`、`src/view/remote_vehicle_fs` 等目录后来分别迁到 `shims/tool_shim/`、`shims/compat/`、`src/platform/`、`src/storage/`；完整映射见仓库 `docs/目录规范.md` §9。


阶段 C = 总计划附录 N 的 W6。本文按 N0–N5 逐项给出**落点、判据、证据**。

结论：**N0/N1/N2/N3/N4/N4b 已完成并有自动化测试；N5（Linux 交叉编译 → 运行时包）
与 N5b（Windows 本机 QtCreator 源码构建）的代码与打包链路均已完成，
真机打勾需在 Windows 10/11 x64 上执行（清单见
[Windows部署与验收.md](./Windows部署与验收.md) §4）。**

---

## 1. 总览

| 编号 | 任务 | 状态 | 主要落点 |
|---|---|---|---|
| N0 | 工具最低版本 + 依赖清单 | ✅ | `README.md`「阶段 B」、`cmake/ToolSources.cmake` 头注释 |
| N1 | 车体 STL/PNG 显示 | ✅ | `src/view/stl_mesh.cpp`、`src/view/vehicle_image.cpp`、`gl_map_view.cpp`、`test/unit/vehicle_model_test.cpp`、`test/unit/vehicle_image_test.cpp` |
| N2 | 车体外部点云接线 | ✅ | `main_window.cpp`（`/ant_ui/pointcloud`）、`point_cloud.cpp`、`rviz_embed_widget_compat.cpp` |
| N3 | 性能（1 万站点 ≥ 50 FPS） | ✅ | `src/view/text_layout.cpp`、`test/render_bench_test.cpp`、`tools/perf_check.sh` |
| N4 | HiDPI + 上下文丢失恢复 | ✅（可自动化部分） | `gl_map_view.cpp`（DPR 变更重算、`glReleased_` 复位） |
| N4b | 断网补存 | ✅ | `json_editor_page.cpp`（`pending-upload.json`）、`main_window.cpp`（重连补传） |
| N5 | Windows 运行时包（交叉编译） | ✅ 链路完成，⬜ 真机打勾 | `cmake/toolchain-mingw64.cmake`、`tools/build_mingw_cross.sh`、`tools/package_windows.sh`、`packaging/windows/*` |
| N5b | Windows 源码本机构建（QtCreator） | ✅ 链路完成，⬜ 真机打勾 | `ant_ui.pro`、`ant_ui_tool.pri`、`third_party/*`、`build_win_*.bat`、`tools/package_windows_source.sh` |

校验快照（2026-11-19）：

| 项 | 结果 |
|---|---|
| Linux `ctest` | **13/13 通过** |
| Linux `perf_check.sh` 门 1 | 通过（静止帧 0.039 ms、最坏帧 24.6 ms） |
| Windows 交叉编译 | 成功；`ant_ui.exe` 为 `PE32+ GUI`，递归导入表自检通过（8 DLL + 平台插件） |
| Windows 发布包 | `build-mingw/ant_ui-win-x64-<版本>.zip` + SHA-256（含 `libstdc++-6` / `libgcc_s_seh-1`） |
| Windows 本机 qmake 构建（Linux 上以 `win32-g++` 规格验证） | 成功；产物与 CMake 构建同一导入表 |
| `wine ant_ui.exe --selftest` | 两套产物均退出码 0 |
| Windows 源码包 | `build-win-src/ant_ui-win-src-<版本>.zip` + SHA-256 |

---

## 2. N1 车体 STL/PNG 显示

| 项 | 内容 |
|---|---|
| 解析 | 二进制/ASCII 自动识别（头部判据失败会回退另一种），面数上限 20 万，超限**明确报错**并给出方向 |
| 法向 | 存储法向为零时按顶点重算（生产 STL 常见） |
| 变换 | `world = pose · Rz(yaw) · T(offset) · Rrpy · S(0.001·scale·baseLink) · T(-centerXY, -minZ)`；offset 在**车体坐标系**（随 yaw 旋转） |
| 渲染 | 复用实例化着色器与 `Mesh` 管线；有模型时**不再画方块+箭头**，无模型/加载失败自动回落图标 |
| 显示模式 | `display.vehicle_display_mode`：`png`（默认）用内置 `resources/agv-6.png`（qrc `:/agv-6.png`）贴地显示——图片中心对位姿、X 轴对齐车头反方向（内置图旋转 180°）、长度 `vehicle_image_length_m`（默认 2.0 m），由 QPainter 叠加在 GL 内容之上；`stl` 用导入模型。图片缺失/损坏时告警并回退 STL/方块+箭头（`GlMapView::vehicleImageError()`） |
| 中心预览点 | 位姿有效时在车体中心（base_link 原点）叠加**半透明红色圆点**（`#ff0000`、α=140/255、抗锯齿实心圆、不随缩放变化）；直径来自 `display.vehicle_center_dot_size`（逻辑像素，默认 8，允许 0–40，0 = 不显示，非法回退 8 并告警）。PNG/STL/回退图标都画，位于车体图形之上、站点标签之下；纯显示，不参与拾取与保存。实现在 `makeVehicleCenterDotConfig()` + `vehicleCenterDotScreenPos()` + `GlMapView::drawVehicleCenterDot()` |
| 缓存 | 同一路径只解析一次（最多缓存 4 个模型）；解析在 `setVehicleModelFile` 内完成；PNG 图片在视图构造时解码一次 |
| 失败可见 | `GlMapView::vehicleModelError()` / `vehicleImageError()` 返回中文原因，便于界面提示 |

测试（`test/unit/vehicle_model_test.cpp` 6 项 + `test/unit/vehicle_image_test.cpp` 10 项）：

| 用例 | 断言 |
|---|---|
| `LoadsProductionStl` | 真实 `叉车01.STL`（104 346 面）解析成功；毫米→米后约 1.64 × 0.87 × 1.90 m |
| `LoadsAsciiAndRecomputesZeroNormal` | ASCII 解析 + 零法向重算 |
| `RejectsOverFaceLimit` / `MissingFileReportsChineseReason` | 超限与缺失都给出中文原因 |
| `TransformMapsModelCenterToPoseAndMeters` | 模型 XY 中心落在位姿上、底面贴 z=0、尺寸换算正确 |
| `TransformAppliesAdjustmentsAndYaw` | offset 随 yaw 旋转、`scale×baseLink×0.001` 生效 |
| `ParseDisplayMode` / `ConfigParsesValidValues` / `ConfigFallsBackOnInvalidValues` | 默认 png、`stl` 切换、长度越界/非数字回退 2.0 并告警 |
| `LoadsBundledPngResource` / `MissingOrBrokenImageReportsChineseReason` | qrc `:/agv-6.png`（480×270、带 alpha）可加载；缺失/损坏给中文原因 |
| `OrthoTransformCentersAndScalesAtPose` | 图片中心落在位姿屏幕点、叉子朝车头、2 m 长度按 8 px/m 换算为 16 px |
| `CenterDotMarksBaseLinkOrigin` | 中心 = 位姿屏幕点（默认相机 (10,-5)→(480,340)）；平面旋转/透视跟随 `Camera::worldToScreen`；NaN/inf 位姿返回 `std::nullopt` |
| `CenterDotConfigParsesSize` | `vehicle_center_dot_size`：空串→8、0→不显示、1/12/40 合法、-1/41/8.5/abc 回退 8 并告警 |
| `YawAndPlaneRotationFollowCamera` / `RejectsDegenerateInputs` | yaw/平面旋转跟随；空图、非法长度、NaN 位姿返回 false |

> 已知限制：解析在 UI 线程完成。10 万面实测 ~0.2 s（一次性，只在选模型时发生），
> 未引入后台线程——避免为一次性操作增加线程与生命周期复杂度；若将来出现
> 50 万面模型，再按附录 N1 的"异步加载"改造。

---

## 3. N2 车体外部点云

协议（v1.3 增补，模式放在 `content.mode`）：

```json
{ "topic": "/ant_ui/pointcloud", "op": "publish",
  "msg_type": "sensor_msgs/PointCloud2",
  "content": { "mode": "data", "points": [[0.1,0.2,0.0],[0.3,0.4,0.1]] } }
```

```json
{ "content": { "mode": "file", "filepath": "/home/robot/work/MAPS/a.pcd" } }
```

| 项 | 说明 |
|---|---|
| 上限 | 单帧 ≤ 1 MiB（与 `content.mode=file` 一致）；超过则要求车体侧先体素降采样 |
| 降采样 | ant_ui 侧仍设 20 万点上限；超限自动体素降采样，退化分布（薄板/单点）兜底截断 |
| 显示 | `外部` 只显示外部；`同时` 外部+导入叠加；`隐藏` 清空；`自动` 有导入时优先导入 |
| 清空 | 发送空 `points` / 空 `data` 即清空外部来源 |
| 不落盘 | 点云是实时观测，不写本地缓存（与地图资产区分） |

测试：`PointCloud.LoadsInlinePacketData`、`InlineDataIsDownsampledAboveLimit`、
`BuildsFromXyzArray`、`CanvasShim.ExternalPointCloudShowsInBothMode`。

---

## 4. N3 性能

见 README「性能（W6 / N3）」小节。要点：

| 指标（1 万站点 / 1.5 万路径 / 1 万标签） | 改前 | 改后 |
|---|---|---|
| 文字排版（可读缩放） | 31 ms/帧 | 冷 7.7 ms / **热 0.039 ms** |
| 文字排版（全景） | 31 ms/帧 | **热 ~0.04 ms**（全部标签保留；字号下限 10 px） |
| 每帧实例数组重建 | 每帧 | 仅图元/缩放变化时 |
| 静止帧 CPU 合计（不含 QPainter 栅格化） | ~31 ms | **0.039 ms** |
| 最坏单帧（重建+缩放+首帧文字） | — | 24.6 ms |

> 2026-11-22 需求变更：站点 ID 在任何缩放下都必须显示，原“<7 px 不绘制”的
> 性能优化已撤销。上表排版数字仍成立；全景下 1 万条标签的 QPainter 栅格化
> 成本另由 `ant_ui_render_bench` 的 `WideZoomLabelDrawCost` 记录，不再承诺
> “文字绘制也零成本”。

闸门：`tools/perf_check.sh`
- 门 1（无显示器）：CPU 单帧预算，静止帧 ≤ 5 ms、最坏帧 ≤ 60 ms；
- 门 2（需 `DISPLAY`）：`ANT_UI_TRACE_RENDER=1` 打印 `avg`/`paint`，以**纯绘制**耗时为准
  （帧率被合成器钳在 ~46 FPS，不代表渲染能力）。

---

## 5. N4 HiDPI 与上下文丢失

| 项 | 实现 |
|---|---|
| DPR 变化 | `paintGL` 检测 `devicePixelRatioF()` 变化 → 网格/图元/点云全部重传（线宽、字号、点大小都按 DPR 换算） |
| `glReleased_` | `initializeGL` 复位为 `false`：上下文丢失后再次初始化，销毁路径不会被跳过（否则析构时无上下文 → 崩溃） |
| 幂等释放 | `releaseGlResources()` 对 4 个基础网格 + 车体网格 + 全部 VAO/VBO 逐个 destroy 并清 `ready` |
| 待真机确认 | 150% 缩放观感、跨屏切换、`WIN+CTRL+SHIFT+B` 后的自动恢复 |

单屏可自动化覆盖：`QT_SCALE_FACTOR=1.5 ant_ui --open-map <dir>` 检查布局与框选对齐（离屏冒烟已验证不崩）。

---

## 6. N4b 断网补存

```
保存 → 只回传改动文件（expect_sha256 冲突检测）
     ├─ 成功        → 清空待回传队列，提示「已写回车体 N 个文件」
     ├─ 冲突        → 不覆盖车体；改动留在缓存；写队列；提示重新打开地图
     └─ 网络失败    → 改动留在缓存；写队列；提示「已暂存本地，重连后自动补传」
重连事件 → retryPendingUploads() → 重新走同一条回传路径
```

| 项 | 落点 |
|---|---|
| 队列文件 | `<缓存目录>/vehicle-maps/pending-upload.json`（`QSaveFile` 原子写） |
| 队列内容 | 只记**文件名**；读取时过滤 `../`、绝对路径、含子目录的条目（防越权写） |
| 幂等 | 队列是"未回传的并集"，重复进入不会放大 |
| 生命周期修复 | `RemoteVehicleFs` 由 `MainWindow` 持有（原先指向栈对象，函数返回即悬垂） |

测试：`PendingQueueRoundTripRejectsPathTraversal`、`FailedUploadLeavesRecoverableQueue`。

---

## 7. N5 Windows 交付物

| 交付 | 路径 |
|---|---|
| 交叉编译工具链文件（原先丢失，本轮补回） | `cmake/toolchain-mingw64.cmake` |
| 环境准备/自检 | `tools/setup_mingw_toolchain.sh [--check]` |
| 编译 + 收集运行库 + 导入表自检 | `tools/build_mingw_cross.sh` |
| 打 zip + 文件清单 + 安装脚本 | `tools/package_windows.sh` |
| Windows 一键安装 | `packaging/windows/install_ant_ui.bat`、`install_ant_ui.ps1` |
| 转移清单与验收表 | [Windows部署与验收.md](./Windows部署与验收.md) |

本轮为 Windows 顺带修掉的**真问题**：

| 问题 | 影响 | 修法 |
|---|---|---|
| `cmake/toolchain-mingw64.cmake` 缺失 | 从干净 clone 无法交叉编译 | 新增（路径全部可用环境变量覆盖） |
| `config_file_transaction.cpp` 用 `fcntl`/`flock` | MinGW 编译直接失败 | `compat/sys/file.h`：Windows 用 `_locking`，Linux 用 `include_next` 转系统头 |
| 产物是 console 子系统 | 双击弹黑框 | `WIN32_EXECUTABLE` + `--selftest`/`TRACE` 时 `AttachConsole` |
| 发布包漏 `libstdc++-6.dll` / `libgcc_s_seh-1.dll` | 干净机器启动即报缺 DLL（Qt 的 DLL 依赖它们，只扫 exe 导入表会漏） | `build_mingw_cross.sh` 改为**递归**按每个 DLL 的导入表收集，自检同样递归；顺带 strip（27 MB → 1.7 MB） |
| qmake 默认定义 `UNICODE` | `LPCTSTR` 变 `wchar_t*`，宽字符串传给 HP-Socket ANSI 版，`HP_Server_Start` 返回 `SE_INVALID_ADDRESS`（编译不报错） | `ant_ui.pro` 去掉 `UNICODE`；`tcp_socket.cpp` 加编译期 `#error` |

---

## 7b. N5b Windows 源码本机构建（QtCreator）

阶段 C 的 N5 是"Linux 交叉编译 → 运行时包"。现场还要能在 **Windows 本机**
用 QtCreator 改代码、调试，因此补了这条路径（同一份源码，不引入第二套逻辑）。

| 项 | 内容 |
|---|---|
| 目标平台 | **Windows 10/11 x64**（只支持 64 位；不做 Win7/8） |
| Qt / 编译器 | Qt 5.12.8 `mingw73_64` + MinGW 7.3 64-bit |
| 构建入口 | `ant_ui/CMakeLists.txt` 或 `ant_ui/ant_ui.pro`（QtCreator 两种 kit 都可用） |
| 命令行 | `ant_ui/build_win_cmake.bat`、`ant_ui/build_win_qmake.bat` |
| 随包依赖 | `ant_ui/third_party/`：HP-Socket 6.0.9（x64）、yaml-cpp 0.6.3、libyaml（MinGW x64 静态库）+ 许可证 |
| 源码包 | `tools/package_windows_source.sh` → `build-win-src/ant_ui-win-src-<版本>.zip` |
| 使用说明 | [QtCreator-Windows构建.md](./QtCreator-Windows构建.md) |

关键改动：

| 问题 | 影响 | 修法 |
|---|---|---|
| Windows 适配只对交叉编译生效（`CMAKE_CROSSCOMPILING AND NOT CMAKE_HOST_WIN32`） | 本机 MinGW 构建仍编译 `mp3_file_io` / `signal_audio_web_*` / `signal_deployment_check`，直接失败 | 条件改为 `WIN32`：本机与交叉走同一分支（剔除 POSIX + `tool_shim_win` 桩） |
| 没有 qmake 工程 | QtCreator 的 qmake kit 打不开 | 新增 `ant_ui.pro`；`ant_ui_tool.pri` 由 `tools/gen_qmake_pri.py` 从 `cmake/ToolSources.cmake` 生成，避免两份清单漂移 |
| 依赖要手工传 `-D` | 源码包在 Windows 上"打开就配置失败" | `WIN32 AND MINGW` 时默认取 `third_party/{hp-socket,yaml-cpp,libyaml}` |
| 缺 yaml 时报错难懂 | 编译到工具源码才报 `yaml.h: No such file` | 配置阶段 `FATAL_ERROR`，给安装包/变量/`-DANT_UI_WITH_TOOL=OFF` 三条出路 |
| Qt 5.12 MinGW 7.3 的 COFF 段数上限 | `json_editor_widget.cpp` 可能编译失败 | MinGW 统一加 `-Wa,-mbig-obj` |
| 误用 32 位 Qt | 产出的 exe 在 x64 现场异常 | CMake 校验 `CMAKE_SIZEOF_VOID_P`，qmake 校验 `QT_ARCH`，脚本再复核 PE 头 |

验证（Linux 上可复现）：

| 项 | 结果 |
|---|---|
| CMake + `third_party/`（不传任何依赖变量） | 配置 + 编译通过，`ant_ui.exe` 为 `PE32+ GUI x86-64` |
| qmake `win32-g++` 分支（同一份 `.pro`） | 编译通过，导入表与 CMake 产物一致（6 个 DLL） |
| `wine ant_ui.exe --selftest`（qmake 产物） | 退出码 0（协议回环 OK） |
| `wine ant_ui.exe --selftest`（CMake 产物 + 新收集的运行库） | 退出码 0 |
| 源码包 | `tools/package_windows_source.sh` 产出 zip + sha256，含 `third_party`、两个 `.bat`、文档 |
| 解压后重新构建 | 从 zip 解压到独立目录，CMake 与 qmake 均能配置 + 编译（`PE32+ GUI x86-64`） |
| wine 冒烟的可信度 | **只作冒烟**：开发树产物 `--selftest` 退出码 0；同一批 `.o`/`.a` 在另一路径重链接出的 exe，wine 5.0 会在启动时崩溃（导入表布局一变就复现/消失），而对象文件逐字节相同——判为 wine 5.0 的装载缺陷，不作为通过/不通过依据，真机为准 |

---

## 8. 仍未做（明确记录）

| 项 | 原因 | 备注 |
|---|---|---|
| N5 / N5b 真机打勾 | 需要 Windows 10/11 x64 机器 | 清单已给，逐项 16 条；源码构建另见 QtCreator-Windows构建.md |
| 车体模型异步加载 | 10 万面 ~0.2 s、一次性操作 | 仅在出现 50 万面模型时再改 |
| 多楼层点云缓存 | 车体当前按"单帧替换"推送 | 需要时扩 `PointCloudManager` 替身 |
| Windows 安装包（MSI） | 现为绿色包 + 安装脚本 | 现场无集中分发需求前不做 |

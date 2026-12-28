# 阶段 B 自检报告（2026-11-19）

> 注（2026-11-27 目录整理）：本文是当时的验收记录，正文保留原始路径。文中出现的 `tool_shim/`、`compat/`、`src/launcher/`、`src/view/remote_vehicle_fs` 等目录后来分别迁到 `shims/tool_shim/`、`shims/compat/`、`src/platform/`、`src/storage/`；完整映射见仓库 `docs/目录规范.md` §9。


对照 `README.md`「阶段 B：Ubuntu 笔记本上的完整编辑（仅 JSON v2）」逐条核对代码与测试，
记录证据、发现问题与处置。结论：**B 阶段能力与 README 描述一致（本轮修掉两处不一致），
遗留项已明确归入阶段 C**。
阶段 C 的第一批（N0 收尾 + N3 性能）也已完成，数据见 README「性能」小节。

## 1. 自检方法

| 步骤 | 命令 | 结果 |
|---|---|---|
| 增量构建 | `cmake --build build-ant-ui -j` | 成功，无新增告警 |
| 单元/集成测试 | `cd build-ant-ui && ctest --output-on-failure` | **12/12 通过**（2.3 s，含新增渲染基准） |
| 协议自检 | `./build-ant-ui/ant_ui --selftest` | `server received 120 bytes, reserved=7, frame=128 -> OK` |
| 离屏启动 + 打开真实地图 | `QT_QPA_PLATFORM=offscreen ANT_UI_DISABLE_GL=1 ANT_UI_EXIT_AFTER_MS=4000 ANT_UI_SCREENSHOT=... ./ant_ui --open-map <schema_v2/converted>` | 正常退出（exit=0），截图 62 KB，状态栏显示 `已打开 …/schema_v2/converted` |
| 部署工具页链路 | `./ant_ui_json_page_test` | 全绿（含本轮新增 4 个用例） |
| 性能闸门（门 1） | `./tools/perf_check.sh` | 通过：静止帧 0.037 ms、最坏帧 25 ms |
| 一键验收 | `./src/ant_ui/tools/acceptance_check.sh` | 需 ROS master；无 roscore 时按脚本规则记录 SKIP |

> 离屏环境没有 GL 上下文，画布区域为空是**预期**（`ANT_UI_DISABLE_GL=1` 走降级路径，
> 只验证界面与业务链路）。真实帧率由阶段 C 的 `tools/perf_check.sh` 在有 `DISPLAY` 时覆盖。

## 2. README 承诺 vs 实现

| README 能力 | 实现落点 | 证据（测试） | 结论 |
|---|---|---|---|
| 打开/保存 JSON 地图（目录含 nodes/edges… 即识别；保存前校验） | 工具 `JsonEditorWidget::loadDirectory/saveSession` + `JsonMapWorkspace` | `JsonEditorPage.OpensSampleMap`、`EditAndSaveRoundTrip`、`ReportsErrorForMissingDirectory` | ✅ |
| 站点增删改（点击/车辆位姿/批量；拖动、方向键、属性表单、右键菜单、完整 JSON） | 工具 `json_editor_widget.cpp` + handlers（原码） | `TabCreatesStraightPathsBetweenSelectedNodes`、`VehiclePoseReachesPoseSink`、`WiresEveryToolShortcut` | ✅ |
| 路径（直线/曲线、控制点、类型限速方向、批量删除） | 工具源码 + `curve_path_panel` | `TabCreatesStraightPathsBetweenSelectedNodes`、`RoutesMarkersToSeparateLayers`（曲线预览独立层） | ✅ |
| 区域（由选中站点创建/加入/移出/移除整个区域） | 工具 `zones.json` 编辑路径 | 工具原码；`Landmark`/`ZONE` 表单在 `json_editor_widget.cpp:1050-1066` | ✅（无独立单测，随工具自测） |
| 框选 / 多选 / 测距 / 框选整体旋转 / M 标尺 | `box_selection_handler`、`ruler_measure_handler`、`EditorActionSet` | `WiresEveryToolShortcut`、`MarkerBuilder.GroupRotatePreviewIsGreyAndSmall`、`MarkerBuilder.SelectionHighlightIsCompactAndMuted` | ✅ |
| 撤销 / 重做 | 工具 `QUndoStack` | 工具原码；`EditAndSaveRoundTrip` 覆盖保存前状态 | ✅ |
| 搜索定位（名称或 ID 过滤，双击居中） | `editor_search_dialog.cpp`（工具源码） | `LayoutMatchesDeployTool` 间接覆盖宿主；功能随工具 | ✅ |
| 楼层 / 视角切换 | `EditorLayoutManager` 的楼层与视角下拉框 | `LayoutMatchesDeployTool`、`MapViewSmoke.CameraDefaultsToOrtho` | ✅ |
| 车体地图（车体文件 → 导入 → 地图 → 按哈希只回传改动文件，冲突检测 + 车体侧备份） | `JsonEditorPage::openFromVehicle/uploadChangedFilesTo` + `RemoteVehicleFs` | `RemoteUploadSendsOnlyChangedFiles`、`RemoteUploadDetectsConflict`、`FileService.ConflictDetectionRefusesStaleWrite`、`FileService.BacksUpBeforeOverwrite` | ✅（本轮修复，见 §3 B-P1） |
| 车体文件只读浏览与模型/点云导入 | `VehicleFileBrowserDialog` + `RemoteVehicleFs::listEntries` + `JsonEditorPage::importVehicleModelFile/importPointCloudFile` | `VehicleFileBrowser.StaticPathAndSelectionRules`、`RemoteVehicleFs.ParseListResponseBuildsRelativePaths`、`JsonEditorPage.ImportPointCloudFileShowsImportedSource`、`JsonEditorPage.ImportVehicleModelFileValidatesStl` | ⬜ 用例已写；本机缺 GTest，待 CI/完整环境运行 |
| 车体联动（`/current_pose` → 车体图标 + 基于位姿添加站点） | `setVehiclePose` + `publishPose("/current_pose")` | `VehiclePoseReachesPoseSink` | ✅ |
| 点云来源（自动/外部/导入/同时/隐藏） | `RvizEmbedWidget` 替身 + `EditorPointCloudController` 替身 | `CanvasShim.AutoModeKeepsImportedPointCloud`、`SwitchingPointCloudSourceKeepsImportedCloud` | ✅ 导入可用（本轮修复，见 §3 B-P2）；**外部来源待协议接线（阶段 C / N2）** |
| 运行方式（`--open-map` / `--connect`） | `src/main.cpp:238-262` | 离屏冒烟（`--open-map`）实测通过 | ✅ |
| 车体文件服务安全边界（沙箱/分块/SHA-256/备份/冲突） | `forklift_nav_deploy` 的 `bus/file_service.cpp` | `FileService.*` 共 9 个用例 | ✅ |

## 3. 发现问题与处置

| 编号 | 问题 | 影响 | 处置 |
|---|---|---|---|
| **B-P1** | `uploadChangedFiles()` 以空 `expect_sha256` 调用 `writeAtomically()`，车体侧冲突检测从未生效；README 却宣称"冲突检测" | 别人在车体上改过同名文件时，本地保存会**静默覆盖**对方版本 | 已修：每个文件以打开时的哈希作为 `expect_sha256`；冲突时不更新快照、提示"已被改动，请重新从车体打开"。回写逻辑抽为 `JsonEditorPage::uploadChangedFilesTo()` 便于用 `LocalFs` 单测 |
| **B-P2** | `applyPointCloudMode()` 恒传 `importedDataAvailable=false` | 导入点云后只要动一次「点云来源」下拉框，「自动」就退化为「外部」并把点云清空 | 已修：替身新增 `importedPointCloudAvailable()`，页面按真实可用性下发 |
| B-P3 | 断网时保存失败即丢回写机会（改动只在本地缓存，且无"待回传"记录） | 拔网线保存 → 无提示、重连后不会自动补传 | 归入阶段 C 的 **N4b 断网补存** |
| B-P4 | `模型` 下拉与「调整模型位置」只存参数不绘制 | 与工具存在可见差异 | 归入阶段 C 的 **N1 车体 STL 渲染** |
| B-P5 | 点云来源「外部/同时」无协议数据源 | 只能看导入点云 | 归入阶段 C 的 **N2 外部点云接线** |
| B-P6 | README「与工具的唯一差异」未声明冲突提示语与工具不同（工具在列表页提示，ant_ui 在状态栏提示） | 文档不精确 | 已在 README 补一行说明（该表已改为「与工具的差异」） |
| B-P7 | 缩小到全景时工具仍绘制糊成一团的标签，1 万站点每帧要多付 ~27 ms | 帧率被压到 36 FPS 以下 | 阶段 C 曾改为按字高裁剪（`< 7 px` 不绘制）；**2026-11-22 按现场要求撤销该裁剪**：站点 ID 任何缩放下都保留，字号下限 10 px，性能代价见 README「性能」 |
| B-P8 | README「一键验收」只列了功能脚本，没有性能脚本 | 验收不完整 | 已补 `tools/perf_check.sh` |

## 4. 工具侧改动清单（替代附录 N0-1 的"提交"）

`forklift_nav_deploy/` **不是 git 仓库**，因此无法按 N0-1 原意"提交 + 写 CHANGELOG"。
改为在此固化"最低版本"要求：ant_ui 编译/运行所依赖的工具侧改动共有两处，
必须与 ant_ui 同版本提供，否则从干净副本构建会失败或 `--open-map` 静默失效。

| # | 文件 | 改动 | 缺失后果 |
|---|---|---|---|
| 1 | `src/ui/json_editor_widget.cpp` + `include/forklift_nav_deploy/ui/json_editor_widget.h` | `JsonEditorWidget::loadDirectory(const QString&, QString*)`（供 ant_ui 从车体缓存目录打开地图） | 编译失败（`JsonEditorPage::openDirectory` 调用它）；或 `--open-map` 无法打开目录 |
| 2 | `src/json/json_rviz_marker_builder.cpp` | 站点/路径/箭头/库位的颜色与尺寸常量（与工具截图逐像素校准） | 画面比例、配色与工具不一致 |

**依赖替身清单**（新增工具源文件前先确认这里的 shim 面够不够）：

| 类别 | 文件 | 作用 |
|---|---|---|
| 画布 | `tool_shim/rviz_embed_widget_compat.cpp` + `tool_shim/forklift_nav_deploy/ui/rviz_embed_widget.h` | 工具 `RvizEmbedWidget` 的替身，内部托管 `GlMapView`；转发全部方法/信号 |
| 点云管理器 | `tool_shim/point_cloud_manager_compat.cpp` | 去掉 PCL 的 `PointCloudManager` 替身（`instance()/setCurrentFloor()` 等最小面） |
| 点云导入/出图 | `tool_shim/editor_point_cloud_controller_compat.cpp` | 用 `ant_ui::view` 的 PCD/PLY 解析替代 PCL/OpenCV |
| ROS 头替身 | `compat/ros/log.h`、`compat/ros/pose_sink.h`、`compat/ros/subscriber.h`、`compat/geometry_msgs/PoseStamped.h` | 提供 IDL 结构体与进程内发布/订阅；**不提供** `ros::init/NodeHandle/param`（真依赖会编译期失败，而不是静默跑错） |

## 5. 遗留限制（阶段 C 入口）

见 `README.md`「下一阶段」表（N1–N5）与总计划附录 N。本轮之后仍存在的差异：

1. 车体 STL 模型未渲染（N1）；
2. 车体外部点云无数据源（N2）；
3. 断网补存未实现（N4b）；
4. Windows 真机未验收（N5）；
5. HiDPI/上下文丢失恢复待验证（N4）。

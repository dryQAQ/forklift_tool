# forklift_perception_console 版本变更记录

本文记录 `forklift_perception_console` 软件包的功能、配置和 ROS 接口变化，不替代 [README.md](README.md) 及消息、服务定义中的详细说明。

版本条目按版本从新到旧排列。只记录已核实的变化；没有影响的类别可以省略。软件包版本与所展示配置中的 Profile、schema 或 calibration 版本相互独立。

## 2.1.3 - 控制台状态展示改进（2026-10-28）

- 弹窗问题修复
- 增加Rviz显示范围限制
- 增加显示界面的缩放按钮,取消滚轮调用,修正为orb格式

## 2.1.2 - 控制台状态展示改进（2026-10-15）

- 弹窗问题修复
- 增加Rviz显示范围限制
- 增加显示界面的缩放按钮,取消滚轮调用,修正为orb格式

## 2.1.1 - 控制台状态展示改进（2026-10-14）

- 顶部读取 VERSION 软件版本；固定尺寸八项状态灯及中文详情。
- 操作结果以中文弹窗展示，运行故障不自动弹窗；异步超时与迟到结果去重。
- ROS 消息与服务接口保持兼容。

## 2.1.0 - 区域组编辑扩展（2026.09.28）

- 保留现有方向编辑布局，增加区域组选择、新增和删除控件。
- 当前组独立编辑启用状态、点云来源、减速框和停车框。
- 快照转换、Profile 编辑、Save-as-new、Apply、回显和 RViz 预览保留多组结构。
- 空框数组和禁用框状态保持往返；保存时对缺少启用减速框或停车框给出可取消的非阻断提示。

## 2.1.0 - 追踪基线

- 日期：`2026.09.23`
- 状态：基线记录；历史变更未追溯，不代表正式发布日期或完整发布历史。
- 功能：提供 ROS 1 Qt/RViz 感知控制台，显示安全状态、区域反馈、路线状态、配置回显和点云视图。
- 配置：通过 Business 服务读取/列举 Profile 与 Template、提交运行配置，并创建 Profile 或保存配置套件；界面接收 Filter、Protection 和 Evaluator 的已应用配置回显。
- ROS 接口：订阅 `/forklift_perception/safety_status`、`/forklift_perception/safety_feedback`、`/forklift_perception/trajectory_avoidance_status`、`/forklift_perception/route_attribute_status` 及 `/forklift_perception/applied_config/*`；点云视图使用 `/forklift_perception/points_fused` 或 `/forklift_perception/<sensor_id>/filtered`，路线输入默认为 `/task/route/local/path`。配置请求经 `/forklift_perception/` 下的 Business 服务处理；RViz 标记发布于 `/forklift_perception_console/*`。
- 兼容性：不适配之前的任何版本。

## 后续版本记录格式

新版本追加在本文顶部，按以下格式填写；删除没有影响的类别。

### X.Y.Z

- 日期：YYYY-MM-DD（确认后填写）
- 功能：
- 配置：
- ROS 接口：
- 兼容性：


控制台顶部从 `VERSION` 读取软件版本。八项固定尺寸指示灯使用绿（正常）、黄（减速触发）、红（停车触发或异常）、灰（禁用或等待数据）；后方两个叉臂合并显示。状态详情通过中文悬浮提示查看，运行状态不自动弹窗。用户提交、校验、保存、新建、加载及管理员验证失败时显示中文操作结果；提交成功须等待三个运行节点共同回显确认。未知诊断可展开技术详情查看。

CPU 显示优化：默认预览 4 Hz、5000 点预算。先按原始点判断 ±5m 内的安全框和路线区域，再采样真实点；每个命中框至少保留一个代表点，代表点超过预算时优先保留。`display_voxel_leaf_size` 仅保留启动参数兼容，不对侵入点使用体素质心。全部显示项保留，俯视及三维统一裁剪到 base_link 的 X/Y ∈ [-5m,5m]。路线端点外的点不再通过截断投影误判。

减速框编辑区提供“建议速度 (km/h)”输入框，默认值为 1.0；该值按减速框独立保存，并随 Profile 的加载、Apply 和 Save-as-new 往返传递。

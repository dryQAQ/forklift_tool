# docs —— 文档索引

分两类：**跨包文档**（本目录）与**包内文档**（跟着包走，进源码包一起分发）。

## 跨包文档（本目录）

| 文档 | 说明 |
|---|---|
| [目录规范.md](目录规范.md) | 目录布局、分层与依赖方向、命名规则、仓库纳管范围、本次整理记录 |
| [设置保存即时刷新画布-执行计划.md](设置保存即时刷新画布-执行计划.md) | 「设置 → 保存」后即时刷新画布的根因、修复方案、验收标准与实施记录（2026-12-09） |
| [车体手动点动数据流与接口方案.md](车体手动点动数据流与接口方案.md) | 笔记本 ↔ 网关 ↔ 车体的手动点动（WASD）数据流、线缆帧与 ROS 字段、`bus.yaml` / `ant_ui.json` 配置、门控与看门狗（客户端键盘点动已实现，车体控制器待接） |
| [行车日志下载接入说明.md](行车日志下载接入说明.md) | 行车日志 HTTP 下载场景、入口/网络/账号需确认项与调用清单（ANT 主动 HTTP，不经过 HP-Socket 网关） |
| [日志服务器接入实现说明.md](../src/ant_ui/docs/日志服务器接入说明.md) | **已实现**：菜单「日志 → 日志服务器」按钮显隐由 `display.log_server.show_entry` 控制（默认 true）；日志下载页签与 `show_retention` 控制的留存页签及行为、测试 |
| [shortcuts.md](shortcuts.md) | 快捷键清单（**菜单栏按钮开发用**）：全部键位、生效条件与让位关系；菜单栏「快捷键」直点入口、一览窗口（搜索框用 AntInput 开源组件）、数据源与验收结果 |
| [遗留文件/](遗留文件/README.md) | **不再使用的实现与素材归档区**：HPSocket 上游片段、旧 TXT 编辑器、旧图标、一次性探针、手工验收程序（21 个文件，含原路径对照与恢复步骤） |
| [HP-Socket网络通信框架开发指南.pdf](HP-Socket网络通信框架开发指南.pdf) | 第三方通信库参考手册 |

## 包内文档

### `src/ant_ui/docs/`

| 文档 | 说明 |
|---|---|
| [README.md](../src/ant_ui/README.md) | **主文档**：构建、运行、配置键位、部署工具页全部行为、已知问题修复记录 |
| [日志服务器接入说明.md](../src/ant_ui/docs/日志服务器接入说明.md) | 「日志 → 日志服务器」菜单按钮显示开关 `display.log_server.show_entry`（默认 true）与留存页显示开关 `show_retention`、接口约束与实现/测试清单（2026-12-21） |
| [协议v1规范.md](../src/ant_ui/docs/协议v1规范.md) | 协议权威规范（**默认 16 字节 v2 帧头**、v1 兼容、v1.2 文件服务、订阅） |
| [协议示例集.md](../src/ant_ui/docs/协议示例集.md) | 各用例的请求体、帧长、帧头、HEX 与实测结果 |
| [通信协议方案讨论.md](../src/ant_ui/docs/通信协议方案讨论.md) | 早期选型讨论（已被规范取代） |
| [非阻塞架构.md](../src/ant_ui/docs/非阻塞架构.md) | 收帧/渲染线程模型 |
| [车体文件读写技术实现.md](../src/ant_ui/docs/车体文件读写技术实现.md) | 文件服务、沙箱、冲突检测、回写链路 |
| [init-pose-file.md](../src/ant_ui/docs/init-pose-file.md) | `ndt_init_pose.yaml` 的位置、格式、弹窗读写与**启动时自动应用车体位姿** |
| [ant-message-component.md](../src/ant_ui/docs/ant-message-component.md) | 主窗口底部（状态栏上方）状态消息条（AntMessage）的本地文件清单、与参考组件的对照、依赖方向与外部依赖审计 |
| [ant-controls-component.md](../src/ant_ui/docs/ant-controls-component.md) | 设置窗口按钮/输入框/数字框/下拉框（AntButton / AntBaseInput / AntBaseDoubleSpinBox / AntComboBox）的本地集成、与参考组件的差异、使用约定与审计 |
| [high-latency-runbook.md](../src/ant_ui/docs/high-latency-runbook.md) | 高延迟链路排查手册 |
| [同端口三连接16字节方案.md](../src/ant_ui/docs/同端口三连接16字节方案.md) | 默认三连接 + 16 字节头；v1 兼容与回退 |
| [Windows部署与验收.md](../src/ant_ui/docs/Windows部署与验收.md) | 现场部署清单与逐项验收表 |
| [点云栅格图层与后续编辑扩展.md](../src/ant_ui/docs/点云栅格图层与后续编辑扩展.md) | 导入点云自动出图的图层模型、更新契约，以及橡皮擦（已实现）、保存时另存编辑 PNG（已实现）、PNG+JSON 点云图导入（已实现）与移动/复制（后续）的接入方式 |
| [QtCreator-Windows构建.md](../src/ant_ui/docs/QtCreator-Windows构建.md) | QtCreator Kit 与构建排错 |
| [README-Windows-Build.md](../src/ant_ui/docs/README-Windows-Build.md) | Windows 源码包的三步上手（打包时拷到 zip 根） |
| [安装编译使用-Ubuntu笔记本.md](../src/ant_ui/docs/安装编译使用-Ubuntu笔记本.md) | 无 ROS 的 Ubuntu 笔记本构建 |
| [阶段B自检.md](../src/ant_ui/docs/阶段B自检.md)、[阶段C验收.md](../src/ant_ui/docs/阶段C验收.md) | 阶段验收证据 |
| [v2.2.14更新核对.md](../src/ant_ui/docs/v2.2.14更新核对.md) | 版本差异核对 |

### `src/forklift_nav_deploy/docs/`

工具侧文档：`signal_configuration*.md`（声光配置需求/评审/修复记录）、
`json_*_2026-11-11.md`（JSON 编辑器的崩溃安全与曲线重编辑修复）。

`docs/<topic>_<date>/` 三个子目录保存当时的复现截图与**构建/运行日志**——这些日志
被上面的 md 以相对链接直接引用，属于审计证据（IEC 61508 / ISO 13849 追溯需要），
因此**随仓库保留**，与「日志不入库」的一般规则例外处理；见
[目录规范.md §5](目录规范.md#5-仓库纳管范围)。

## 追溯关系

- 目录 ↔ 需求/设计：包内 `docs/` 的每份文档在开头写明「适用代码」与「依据」；
- 目录 ↔ 测试：测试分层与套件覆盖面见 [主文档「单元测试」](../src/ant_ui/README.md#4-单元测试)；
- 目录 ↔ 变更：本目录 [目录规范.md](目录规范.md) 的「整理记录」记录每次结构调整。

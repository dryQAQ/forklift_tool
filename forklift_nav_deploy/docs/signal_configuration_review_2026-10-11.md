# 声光配置代码审查记录

审查日期：2026-10-11。审查对象为当前工作区代码，验证环境为 `ant_ros_sim` 中的 ROS Melodic / Qt5。本轮不修改业务实现、实际 YAML 或正在运行的编辑器，仅新增本报告及构建目录中的隔离诊断文件。

共确认 7 项实现缺陷、3 项使用或部署风险、1 类测试缺口。测试失败数量不等于独立缺陷数量：7 个失败用例共享同一个脏状态判断问题。

## 发现清单

| 编号 | 优先级 | 类型 | 发现 | 主要位置 |
| --- | --- | --- | --- | --- |
| F01 | P1 | 实现缺陷 | 保存过程中出现的外部修改可能被覆盖 | [signal_config_document.cpp](/home/lrt/work_sim/signal_control_ws/src/forklift_nav_deploy/src/ui/signal_config_document.cpp:186) |
| F02 | P2 | 实现缺陷 | 初次加载、保存及还原后仍被误判为有修改 | [signal_config_document.cpp](/home/lrt/work_sim/signal_control_ws/src/forklift_nav_deploy/src/ui/signal_config_document.cpp:167) |
| R01 | P2 | 部署风险 | 编辑器通过校验的文件不一定能被当前运行节点加载 | [signal_config_validation.cpp](/home/lrt/work_sim/signal_control_ws/src/forklift_nav_deploy/src/ui/signal_config_validation.cpp:164) |
| F03 | P2 | 实现缺陷 | 网页下载首次失败后，同一会话不再接收后续正常文件 | [signal_audio_web_session.cpp](/home/lrt/work_sim/signal_control_ws/src/forklift_nav_deploy/src/ui/signal_audio_web_session.cpp:205) |
| F04 | P2 | 实现缺陷 | 安装环境下直接 rosrun 的默认配置定位错误 | [signal_config_document.cpp](/home/lrt/work_sim/signal_control_ws/src/forklift_nav_deploy/src/ui/signal_config_document.cpp:56) |
| F05 | P2 | 实现缺陷 | 未引用的 254 音频可被删除，但新增界面无法恢复它 | [signal_config_document.cpp](/home/lrt/work_sim/signal_control_ws/src/forklift_nav_deploy/src/ui/signal_config_document.cpp:280) |
| F06 | P2 | 实现缺陷 | 合法的较长快照周期会使状态界面反复误报未连接 | [vehicle_error_monitor.cpp](/home/lrt/work_sim/signal_control_ws/src/forklift_nav_deploy/src/ui/vehicle_error_monitor.cpp:14) |
| R02 | P2 | 操作风险 | 数值输入框仍可被滚轮误改 | [signal_config_dialog.cpp](/home/lrt/work_sim/signal_control_ws/src/forklift_nav_deploy/src/ui/dialogs/signal_config_dialog.cpp:248) |
| R03 | P2 | 资源校验风险 | 伪造 ID3 前缀的无效文件可被当成 MP3 保存 | [signal_audio_web_session.cpp](/home/lrt/work_sim/signal_control_ws/src/forklift_nav_deploy/src/ui/signal_audio_web_session.cpp:228) |
| T01 | P2 | 测试缺口 | 浏览器测试缺少前置条件，真实 Chrome 流程未在当前环境验证 | [signal_audio_web_test.cpp](/home/lrt/work_sim/signal_control_ws/src/forklift_nav_deploy/test/signal_audio_web_test.cpp:117) |
| F07 | P3 | 实现缺陷 | 拖拽后声光下拉框的悬停提示保留旧状态的选项说明 | [signal_config_dialog.cpp](/home/lrt/work_sim/signal_control_ws/src/forklift_nav_deploy/src/ui/dialogs/signal_config_dialog.cpp:854) |

P1 表示可能覆盖配置数据，应优先处理；P2 表示功能错误、部署失败或明显误操作风险；P3 表示展示错误。本表没有把已修复的 `~` 展开和下拉框滚轮问题重新列为缺陷。

## 缺陷与证据

### F01：外部写入发生在保存期间时，保护失效

`save()` 在第 188-193 行读取两份文件并比较加载时的原文，随后执行序列化、原文编辑、备份和提交。比较与提交之间没有跨进程互斥。`writePair()` 虽然再次读取目标以备份，但没有将此次读取与先前校验的版本比较。

触发条件：编辑器正在保存时，另一个进程修改同一份配置。已用临时副本、inotify 和独立子进程复现：在保存首次读完文件后，将启动音量由 50 改为 77。保存返回成功，最终文件音量为 50，外部修改只留在备份中。

```text
race_save_succeeded=true
race_external_update_retained=false
race_final_volume=50
race_external_update_present_in_backup=true
```

影响：界面报告保存成功，但并发更新被覆盖。现有 `ProtectsExternallyModifiedFiles` 只测试保存开始前已经发生的修改，因此没有覆盖这个窗口。

修复方向：同一编辑工具的多个进程遵守共同的文件锁协议，持锁期间校验版本并提交；冲突时拒绝覆盖并保留待保存数据。任意外部写入者不遵守锁协议时，不能声称严格互斥，提交前再检查只能缩小竞态窗口。该问题与文档明确说明的双文件断电原子性限制不同。

### F02：序列化文本比较造成脏状态误判

加载时第 150-151 行使用 `YAML::Clone()` 建立基线。第 167-169 行和第 194-195 行使用序列化后的整段文本判断是否变化。当前 yaml-cpp 环境中，克隆前后映射的遍历顺序不同，键值不变也会产生不同文本。

诊断保存了克隆前后的 dump。声光文件中 `schema_version`、`transport` 的位置发生变化，业务文件中 `topics`、`states` 内的键顺序发生变化。这些变化被误认为内容修改。

```text
fresh_dirty=true
signal_equal_to_clone=false
constraints_equal_to_clone=false
save_without_edits=true
backups_without_edits=2
dirty_after_save=true
dirty_after_reset=true
```

影响：刚打开就提示未保存修改；关闭时出现无意义的放弃确认；无编辑也会创建两份备份；仅编辑一份文件时另一份也被备份；保存或还原后仍无法回到干净状态。复现中未编辑配置的原文字节保持一致，但仍发生备份和写入动作。

现有失败用例中的 7 项均与该问题有关。修复方向是按键和值做顺序无关的语义比较，或使用稳定的规范表示。`yaml_source_editor.cpp` 已有映射顺序无关的 `sameValue()` 思路，可整理为一致的比较机制。

### F03：下载失败会永久消耗本次会话

第 205 行在 `saveMp3()` 成功前就设置 `captured_ = true`。失败分支保留下载目录并发出错误，但浏览器继续运行。后续轮询和退出时的最终收集都会因第 201 行直接返回。

本地模拟浏览器先投递伪装成 MP3 的 HTML 文件，1.1 秒后再投递正常的测试 MP3：

```text
audio_started=true
audio_failures=1
audio_saves=0
audio_target_exists=false
```

影响：用户在同一网页重新生成并下载正确音频，编辑器也不会接收；必须结束会话重新打开，或手动到保留目录导入。

修复方向：将完成状态与失败文件分开记录；成功保存后才完成会话。若失败后要求结束会话，应明确关闭浏览器并在界面说明，不应让用户继续下载而保持无法捕获的状态。

### F04：直接运行时安装目录的回退路径错误

未提供私有参数时，第 61-62 行从 `ros::package::getPath("forklift_nav_deploy")` 拼接同级包目录。在当前 colcon 隔离安装中，得到：

```text
/home/autoware/work/signal_control_ws/install/forklift_nav_deploy/share/forklift_nav_deploy/../signal_controller/config/signal_outputs.yaml
fallback_signal_exists=false
fallback_constraints_exists=false
```

该位置属于编辑器自己的安装前缀。源码中的邻包位于 `src/signal_controller` 和 `src/business_status`，并不位于上述位置。README 给出的无参数 `rosrun` 因此不能自动加载配置。launch 的显式路径已解决其自身的启动流程，未解决这条回退路径。

修复方向：明确支持的源码和安装目录布局，并与 launch 使用同一定位规则；或者要求直接运行时显式传参并更新运行说明。保持编辑器不依赖两个运行包的编译产物这一约束。

### F05：删除 254 后常规新增界面无法补回

`removeSound()` 保护 0、253、当前默认音频和被状态引用的音频。将自动默认音频改为 1 后，未引用的 254 可以删除，删除后配置仍通过校验。新增对话框第 773 行却只允许编号 1-252。

```text
unreferenced_bgm_can_be_deleted=true
deleted_bgm_configuration_valid=true
```

影响：保存删除结果后，用户不能通过“新增音频”恢复 254，也无法在默认音频下拉框中重新选择 254。可以通过导入或手工修改 YAML 恢复，但通常界面操作缺少对应入口。

修复方向：统一保留编号规则。可以保护 254 不被删除，或提供明确恢复该保留条目的入口；不能让删除规则与新增规则互相矛盾。

### F06：监视超时与可配置发布周期不一致

状态监视在第 14 行固定使用 2000 ms 超时，第 69-72 行超过该时间就撤销连接状态。配置校验却允许 `active_snapshot_period_ms = 5000`、`snapshot_stale_timeout_ms = 10000` 的组合。

当前运行节点在收到业务快照时执行 `applyOutput()` 并发布 active code；watchdog 在快照未超时期间不会额外发布心跳。因此采用上述合法配置时，两次消息之间会有约 3 秒被界面判定为未连接。

证据：诊断中该组合通过编辑器校验；发布位置见 `signal_controller_node.cpp:99`，超时判断见 `vehicle_error_monitor.cpp:69`。本项依据代码契约确认，没有修改运行车辆的实际发布周期。

修复方向：让监视超时与实际心跳周期保持一致，或提供独立且稳定的状态心跳。固定 2 秒不能覆盖当前配置界面允许的全部周期。

### F07：拖拽后 tooltip 与当前值不一致

`syncPriorityOrder()` 在第 854-855 行屏蔽下拉框信号后修改 current index。`choices()` 的 tooltip 更新位于 `currentIndexChanged` 回调，第 230 行因此不会执行。

```text
dragged_combo_text=21 · 机器人发生碰撞。
dragged_combo_tooltip=8 · 机器人被急停了。
dragged_tooltip_matches=false
```

已核对行对应的状态码和当前选项正确，问题是悬停提示保留旧内容。修复方向是在屏蔽信号设置选项后，显式同步 tooltip。

## 风险与测试缺口

### R01：格式校验不等于当前版本的部署校验

编辑器只检查话题映射非空、话题项的字段以及两份配置的状态集合一致。当前运行加载器要求完整的 12 个指定话题和完整运行状态目录。

已直接编译并调用当前运行加载器对临时文件验证：

```text
missing_topic_editor_accepts=true
missing_topic_runtime_accepts=false
missing_topic_runtime_error=missing required field in topics: /can_info
missing_state_editor_accepts=true
missing_state_runtime_accepts=false
missing_state_runtime_error=missing runtime output mapping: C1121001
```

从两份文件同时删除 `C1121001` 后，编辑器可接受并显示 87 项，但当前运行节点拒绝加载。少一个 `/can_info` 话题也有相同部署风险。

动态接受未来状态目录是当前明确设计，已有测试专门验证。因此不建议直接让编辑器链接固定业务目录来消除这一差异。需要额外的版本兼容性校验或部署清单，并明确“格式合法”与“当前部署可运行”的区别。

### R02：数值输入框滚轮仍可误改

所有声光下拉框已使用 `SignalComboBox` 忽略滚轮；`number()` 创建的 `QDoubleSpinBox` 仍使用默认滚轮行为。已在临时配置窗口中向快照发布周期输入框发送滚轮事件：

```text
numeric_wheel_before=1000
numeric_wheel_after=1001
```

这种微小改动仍然合法，用户在滚动页面时不一定察觉。若目标是整体降低声光配置误操作，建议同时禁止数值框通过滚轮修改值，保留键盘输入和步进按钮。

### R03：MP3 检查只能识别前缀，不能保证可播放

第 228-234 行在检查大小后，接受任意以 `ID3` 开头的文件，没有验证后面的标签结构和音频帧。诊断中字符串 `ID3 this is not an MPEG audio stream` 被成功保存；当前容器的 ffprobe 无法解析同样内容。

```text
fake_id3_saved=true
ffprobe: Failed to read frame size
```

HTML 伪装检查已通过现有测试，但不足以覆盖这种文件。风险是界面报告保存成功，音频实际上不可播放；确认覆盖时还可能替换此前正常的音频。应增加媒体解析校验，并明确检查能力的边界。

### T01：浏览器测试会因缺少浏览器而失败或虚假通过

`start()` 在检查 profile lock、Preferences 内容之前，先确认浏览器可执行文件存在。当前环境没有找到真实 Chrome / Chromium。

- `LockedProfileIsNotModified` 期望“已有配音网页”的错误，但实际提前得到缺少浏览器的错误，构成第 8 项测试失败。
- `CorruptProfileIsPreservedAndLockIsReleased` 只检查返回 false、文件未变及锁可取得，缺少浏览器时不进入 JSON 校验也能通过。
- 用本地模拟浏览器满足可执行文件前置条件后，上述两个用例均通过，因此不能把此次锁提示断言失败直接归为生产代码锁失效。
- 当前旧版 GoogleTest 将真实 Chrome 测试标为 `DISABLED_`，本轮没有验证实际 Chrome 的 Cookie 持久化、登录状态或 DevTools 正常退出。

修复方向：普通状态机测试注入可控的浏览器启动器，断言具体失败阶段；真实浏览器测试显式声明依赖。保留真实集成测试和模拟测试两种结果，避免相互替代。

## 逐行段审查覆盖

专属实现文件共 8 个、2481 行；支持头文件 10 个、547 行；两份测试源码共 1070 行。以下按连续行段记录逐行阅读后的作用、保护机制和结论，声明、包含、样式及回调也包含在覆盖范围内。另追踪入口、主窗口接入、launch、构建和运行加载器的相关代码。

### signal_config_document.cpp：1-296

| 行段 | 审查内容 | 结论 |
| --- | --- | --- |
| 1-19 | 依赖、命名空间、私有辅助函数范围 | 未发现新增问题 |
| 20-25 | YAML 序列化及缩进设置 | 输出文本用于语义比较时触发 F02 |
| 27-39 | 文件打开、读取及错误返回 | 读取失败可返回具体路径，不继续写入 |
| 41-48 | QSaveFile 写入、字节数检查、提交 | 单文件提交失败可报告，不能提供双文件断电原子性 |
| 50-54 | 按路径更新节点，使用 reset 遍历 | 修改共享模型节点，调用者提供的键均来自已知界面字段 |
| 56-63 | 私有参数及邻包路径回退 | `~` 展开通过；安装路径回退存在 F04 |
| 65-81 | 双文件路径比较、备份编号、临时写对象 | 拒绝同路径或同一规范路径，备份名称唯一 |
| 82-95 | 备份、准备两份写入内容 | 准备第二份失败时不会先提交第一份，备份可能保留 |
| 96-110 | 逐份提交和失败回滚 | 正常失败路径有回滚；并发版本保护存在 F01 |
| 112-120 | 配置路径公开解析接口 | 与私有参数名一致，继承 F04 |
| 122-152 | 规范路径、解析、双文件校验、安装模型及基线 | 无效加载保留原模型；克隆基线造成 F02 |
| 155-165 | 导入为待保存模型，不替换目标路径 | 导入与保存目标分离，现有测试通过 |
| 167-175 | 脏状态与还原 | F02；不能用映射序列化顺序代表编辑变化 |
| 177-184 | 已加载检查及配置校验 | 校验失败阻止保存 |
| 186-205 | 外部修改比较、局部编辑、写入、更新基线 | F01、F02；实际原文保留测试通过 |
| 207-226 | 导出目标检查、原文生成、双文件写入 | 拒绝覆盖当前打开文件；兼容性风险见 R01 |
| 228-248 | 优先级排序、边界、连续唯一 rank | 偏移仅允许 -1/+1，排序按 rank，重排覆盖全部状态 |
| 250-268 | 声光、约束、话题行为和字典设置 | CONTINUOUS 删除保持时间，其余设置固定保持时间 |
| 270-278 | 音频编号和非空说明校验 | 模型允许 0-254；UI 新增范围需要与 F05 一致 |
| 280-296 | 音频删除保护及结尾 | 保护当前默认和所有状态引用；存在 F05 |

### signal_config_validation.cpp：1-233

| 行段 | 审查内容 | 结论 |
| --- | --- | --- |
| 1-16 | 依赖与统一 require | 异常在公开校验函数转换为错误字符串 |
| 18-36 | 映射键、重复键、必需和可选字段 | 未知字段、缺失字段和重复字段均能拒绝 |
| 38-58 | 整数、毫秒、有限非负数和描述 | 负值、溢出、NaN/Inf、空描述有测试覆盖 |
| 60-75 | 状态码格式、字典编号及重复数值键 | 格式规则与当前运行格式规则对应，不含固定状态目录 |
| 77-99 | 声光结构、周期、灯光字典和默认音频 | 拒绝自动静音默认、继承默认，以及未定义引用 |
| 101-115 | 可选灯光硬件和喇叭设置 | 支持缺失 light，不在打开时插入默认字段 |
| 117-135 | 输出项、rank 唯一性、音频引用、voice_once | 结构和范围有保护；完整部署目录需 R01 |
| 137-163 | 业务版本、全局字段及阈值关系 | 时序和阈值校验与运行加载器对应 |
| 164-176 | 话题行为及条件保持时间 | 单项字段规则正确；完整话题集合风险见 R01 |
| 178-200 | 状态样本、窗口、保持时间和驾驶模式 | 活动事件保持时间有保护；固定目录风险见 R01 |
| 202-233 | 公开接口、错误转换、集合和跨文件时序 | 两份状态集合必须相同；合法较长周期仍触发 F06 |

### yaml_source_editor.cpp：1-282

| 行段 | 审查内容 | 结论 |
| --- | --- | --- |
| 1-10 | 依赖及私有范围 | 未发现新增问题 |
| 11-34 | 标量、序列、映射语义比较 | 映射比较与顺序无关，适合 F02 的比较需求 |
| 36-59 | 节点及新增条目生成、引号和换行 | 发射器失败可报告，原文字节保留测试通过 |
| 61-65 | 替换记录结构 | 起止位置与替换内容分离 |
| 67-102 | UTF-8/BOM 偏移、解析、逗号 token、资源释放 | 已覆盖中文、BOM、CRLF；扫描失败清理已创建对象 |
| 104-119 | 排序并应用替换，检查重叠和边界 | 异常时不输出可写入的替换结果 |
| 121-150 | 源节点定位、行范围、逗号、尾部和键查找 | 复杂键明确拒绝；位置由解析器 token 决定 |
| 151-186 | 标量、序列、映射的递归差异编辑 | 不支持的结构变化会拒绝，不退回整份重写 |
| 187-217 | 映射删除及注释保留 | 删除行尾说明转为独立注释，现有测试通过 |
| 218-253 | flow 逗号、尾逗号和新增条目位置 | 组合删除、注释含逗号及新增测试通过 |
| 255-282 | 成员状态、公开编辑入口、重新解析和错误返回 | 写入前复核结果语义，未发现本轮可复现破坏原文问题 |

### signal_config_dialog.cpp：1-958

| 行段 | 审查内容 | 结论 |
| --- | --- | --- |
| 1-39 | 依赖、匿名命名空间 | 与 Qt5 构建匹配 |
| 41-51 | 防滚轮下拉框 | 有焦点时也不改值，弹出列表点击选择测试通过 |
| 53-81 | 排序表及拖拽起点 | 非编辑或过滤状态禁用拖拽，起点限定前 3 列 |
| 84-128 | 拖拽阈值、移动、释放和回调 | 已有顺序及绑定测试通过；展示同步涉及 F07 |
| 130-173 | 插入位置、指示器、交换表项、状态成员 | 控件保留在行位，后续重新绑定状态码 |
| 175-202 | 复选框绘制 | 事件仍使用 QCheckBox，paint override 不替代切换逻辑 |
| 204-245 | 文本、表项、字典和驾驶模式下拉框 | 初始化后才连接修改回调；tooltip 更新依赖信号，见 F07 |
| 248-270 | 数值输入和表单页构造 | 初始值在连接前设置，R02 涉及默认滚轮行为 |
| 274-350 | 构造、控件、色板、样式和搜索标识 | 状态文本使用 PlainText；本轮没有调整样式 |
| 351-384 | 路径显示、工具栏及底部操作 | 路径只读，操作入口清楚 |
| 385-416 | 打开、导入、导出、还原、编辑切换及保存回调 | 放弃修改需确认；当前误提示来自 F02 |
| 417-422 | 默认配置加载和初始错误显示 | 加载失败可显示具体错误，其他编辑功能可继续使用 |
| 424-467 | 表格工厂、页面重建及删除延迟 | 重建过程中避免刷新；延迟删除保护编辑信号发送对象 |
| 469-513 | 声光状态表、音频和灯光编辑 | 状态码属性绑定，修改暂存在模型，保存时统一校验 |
| 515-558 | 业务状态、使能、驾驶模式和数值字段 | 可选字段显示默认值而不在加载时写入；数字风险 R02 |
| 560-628 | 空闲输出、默认音频、音量、传输和硬件设置 | 缺失可选灯光硬件时可打开；变更需最终校验 |
| 630-674 | 全局阈值、时间字段和布尔参数 | 数字转换分别保留 uint32 和 double；周期风险 F06 |
| 675-711 | 输入话题及条件保持时间 | CONTINUOUS 的保持时间隐藏且禁用，切换编辑后仍正确 |
| 713-758 | 字典表、编辑及音频操作按钮 | 文案修改刷新引用选项；0、253 无配音生成入口 |
| 759-766 | 网页配音子对话框入口 | 读取当前音频编号和文案，不自动修改 YAML |
| 767-811 | 新增音频、中文输入及重复编号检查 | 编号限制 1-252，涉及 F05；中文输入测试通过 |
| 812-823 | 删除音频及页面加入 | 引用保护由文档模型承担，涉及 F05 |
| 825-837 | 状态码/描述过滤及跨表描述同步 | 过滤后优先级操作被禁用，完整顺序不被过滤裁剪 |
| 838-859 | 拖拽后重新分配 rank 和控件绑定 | 当前值绑定正确；tooltip 存在 F07 |
| 861-888 | 编辑权限同步 | 下拉框、数值、复选框、表格和文本按编辑状态控制 |
| 889-905 | 状态和命令可用性 | dirty 控制保存、还原和关闭提示，因此 F02 影响多个入口 |
| 906-915 | 上下调整优先级及选择恢复 | 边界由模型控制，重建后恢复选中状态 |
| 916-932 | 放弃确认及两份文件选择 | 无效加载保留既有模型，不先删除待保存内容 |
| 934-958 | 保存、拒绝和窗口关闭 | 保存前转移焦点提交描述编辑，失败保留窗口；F02 引发误提示 |

### signal_audio_web_session.cpp：1-253

| 行段 | 审查内容 | 结论 |
| --- | --- | --- |
| 1-18 | 依赖和 Linux 系统接口 | 与当前 ROS1/Linux 环境匹配 |
| 19-48 | 管道、描述符复制、notifier 和析构 | 创建失败可被 hasControlPipe 检出，真实浏览器关闭流程仍需集成验证 |
| 49-65 | Browser.close 命令和子进程描述符映射 | 私有管道不开放 TCP；本轮未验证真实 Chrome 协议行为 |
| 67-97 | 轮询、超时、完成、失败和诊断输出连接 | 失败启动释放锁；浏览器诊断内容不写入应用日志 |
| 99-112 | 析构停止、等待及活动判断 | 正常请求关闭后有 kill 兜底，等待可能暂时阻塞 GUI |
| 114-133 | 可执行文件、URL、后缀和目标目录检查 | T01：浏览器检查早于 profile 分支 |
| 135-153 | 专用 profile、QLockFile、临时下载目录 | 模拟可执行文件条件下锁测试通过 |
| 154-181 | Preferences 解析和保存 | 损坏 JSON 会拒绝覆盖；T01 涉及该测试实际是否命中 |
| 182-191 | 会话状态、参数和启动 | 启动器不执行 shell 拼接，参数经 QStringList 传入 |
| 193-198 | 正常关闭请求和超时 | 实际 Cookie 刷新未由模拟浏览器验证 |
| 200-215 | 完整下载检测、保存、错误与停止 | F03；实际诊断确认大写 `.MP3` 文件可以被捕获 |
| 217-235 | 源读取、目标后缀、文件大小和头检查 | HTML 伪装拒绝通过；媒体可靠性边界见 R03 |
| 236-253 | 覆盖保护、读取错误、原子写入 | 未确认覆盖时保护已有文件；验证不足仍可能写入无效媒体 |

### signal_audio_web_dialog.cpp：1-189

| 行段 | 审查内容 | 结论 |
| --- | --- | --- |
| 1-23 | 依赖和命名空间 | 未发现新增问题 |
| 24-89 | 目录、文件名、文案、代理、工具按钮和设置恢复 | 文案和目标可以手工调整，保存目录由 QSettings 记忆 |
| 91-110 | 复制、目录选择和网页启动 | 覆盖需确认，启动成功后缓存目录/代理偏好 |
| 111-126 | 导入、停止和试听 | 导入共用 saveMp3，继承 R03；停止需确认 |
| 127-135 | 会话信号及关闭状态 | 失败信息保留，未收到 MP3 时提示会话结束 |
| 137-155 | 文件名限制、目录存在和覆盖确认 | 不允许文件名含路径；该手工目录输入框未承诺支持 `~` |
| 157-174 | 活动期间禁用编辑及保存结果 | 输出目标在会话中保持稳定，保存后可试听 |
| 176-189 | 关闭确认和等待会话结束 | 不直接销毁活动中的会话，保留已保存 MP3 |

### vehicle_error_monitor.cpp：1-124

| 行段 | 审查内容 | 结论 |
| --- | --- | --- |
| 1-17 | 依赖、话题和固定周期 | 固定断连阈值存在 F06 |
| 19-38 | 初始配置、专用回调队列、定时器及析构 | 回调在 GUI 定时处理，订阅关闭时清空队列 |
| 40-65 | 路径变更、配置解析及描述字典 | 载入异常转为配置错误，不直接中止编辑器 |
| 67-81 | 接收、接收时间和超时撤销 | 超时使用单调计时器；阈值契约见 F06 |
| 83-124 | 断连、配置错误、空码、未知码和正常码 | 严重程度取第 4 个字符，仅用于展示；未知码保留原始字符串 |

### vehicle_error_widget.cpp：1-146

| 行段 | 审查内容 | 结论 |
| --- | --- | --- |
| 1-28 | 依赖及等级样式映射 | 等级与正常、警告、错误、未知、断连一一对应 |
| 29-69 | 详情窗口构造及状态更新连接 | 详情随 monitor 更新，配置错误可以在详情查看 |
| 70-100 | 详情字段、时间和成员 | 未连接保留接收时间作为历史信息；不向车辆发布控制消息 |
| 104-124 | 状态条和连接 | 主消息显式 PlainText，生命周期由主窗口拥有 |
| 126-146 | 详情入口及状态条刷新 | F06 会使正常运行期间的状态条显示未连接 |

### 接口、入口、构建及配置

| 文件 / 位置 | 覆盖和结论 |
| --- | --- |
| `signal_config_document.h:1-57` | 公共接口、非拷贝约束、只读访问和两份基线成员全部检查；比较策略见 F02 |
| `signal_config_validation.h:1-12` | 两个校验接口及错误输出约定检查 |
| `yaml_source_editor.h:1-15` | 编辑结果与错误输出接口检查 |
| `signal_audio_web_session.h:1-50` | QObject 信号、QProcess、计时器、锁、临时目录及会话状态检查；captured 语义见 F03 |
| `signal_config_dialog.h:1-67` | 路径输出、关闭重载、所有页面及按钮成员检查 |
| `signal_audio_web_dialog.h:1-46` | 会话成员、已保存路径、received 和 closing 状态检查 |
| `vehicle_error_monitor.h:1-76` | 状态对象、回调队列及订阅生命周期检查 |
| `vehicle_error_widget.h:1-32` | 展示接口及 monitor 所有权假设检查 |
| `path_utils.h:1-18` | `~` / `~/` 展开；绝对路径、普通相对路径和 `~other` 保持原值 |
| `dialog_presenter.h:1-174` | owner、窗口模态、Qt 文件对话框、居中及延迟激活检查；延期访问使用 QPointer |
| `main.cpp:1-83` | ROS 初始化、Qt 初始化顺序、参数、运行入口和退出检查 |
| `deploy_main_window.cpp:189-212,1184-1195` | monitor 初始化、配置窗口传参、会话路径记忆及关闭后重载检查 |
| `forklift_nav_editor.launch:1-40` | 参数进入同名私有节点；两份 YAML 默认路径由 HOME 展开，地图/点云默认值仍为原目录 |
| `CMakeLists.txt:325-355,450-459,514-542` | 模块链接、MOC、测试源、测试宏和安装规则检查 |
| `package.xml:1-55` | ROS、Qt、yaml-cpp、libyaml 和 rostest 声明检查；本轮编译依赖已可用 |
| `business_status/constraint_config.cpp:1-277` | 完整读取校验逐行对照，确定 R01 的话题和状态要求 |
| `signal_controller/signal_config.cpp:1-262` | 完整读取校验逐行对照，音频/硬件规则基本一致，目录要求见 R01 |
| `signal_controller_node.cpp:10-106` | 初始化、快照、watchdog 和 active code 发布位置检查，确定 F06 |
| `status_catalog.hpp`、`status_code.hpp`、`audio_policy.cpp` | 对照状态目录、码格式和保留音频规则；未修改运行代码 |

## 测试复核

声光测试入口为 `test/signal_ui.test`。rostest 使用独立 master；诊断只操作临时副本，没有向正在运行的车辆状态话题发布消息。

全量声光套件登记 47 项：38 通过、8 失败、1 禁用。实际执行 46 项。另 5 组地图测试共 28 项通过。colcon 的总计会包含 CTest 和 rostest 包装测试，不能把其 9 次失败统计理解为 9 个独立业务用例。

| 覆盖领域 | 当前结果 |
| --- | --- |
| `~` 展开、路径传参、缺失路径提示 | 通过 |
| 初次加载、保存、还原和无编辑状态 | 7 个相关用例失败，根因 F02 |
| rank 排序、过滤、拖拽及行绑定 | 通过；新增诊断发现 F07 的 tooltip 缺口 |
| 下拉框轮询防误操作、焦点及弹出列表点击 | 通过 |
| 中文输入、编辑权限、条件保持时间 | 通过 |
| 双文件结构、范围、重复键、非法值和跨文件时序 | 通过；当前部署完整性见 R01 |
| 原文注释、空格、引号、CRLF、BOM、flow 逗号及局部删除 | 通过 |
| 保存开始前的外部修改 | 通过；保存期间的修改由新增诊断复现 F01 |
| 导入与保存目标隔离、失败加载保留模型 | 通过 |
| MP3 普通保存、覆盖保护、HTML 伪装拒绝 | 通过；后续重试和媒体完整性分别见 F03、R03 |
| profile 锁 | 原环境 1 个断言失败；补充模拟可执行文件后通过 |
| 损坏 Preferences 保护 | 满足浏览器前置条件后通过；原测试缺少命中分支的断言 |
| 实时码、空码、未知码、断连和恢复 | 通过；不同合法心跳周期的适配见 F06 |
| 实际 Chrome Cookie / 登录 / 正常关闭 | 当前禁用，未验证 |

两份测试源码 `signal_ui_test.cpp:1-849` 与 `signal_audio_web_test.cpp:1-221` 已逐行核对断言及触发路径。完整套件 XML 保存在构建目录的 `review_20261011/full_signal_suite.xml`，后续两项锁/损坏 profile 专项测试均通过。

## 诊断复现入口

诊断源码和可执行文件位于：

```text
build/forklift_nav_deploy/review_20261011/
  probe.cpp
  probe
  fake_browser.cpp
  google-chrome
  full_signal_suite.xml
  signal-original.dump
  signal-clone.dump
  constraints-original.dump
  constraints-clone.dump
  invalid_id3.mp3
```

在当前 ROS 容器中，先加载 ROS 与编辑器安装环境，可执行：

```bash
source /opt/ros/melodic/setup.bash
source /home/autoware/work/signal_control_ws/install/setup.bash
cd /home/autoware/work/signal_control_ws
build/forklift_nav_deploy/review_20261011/probe baseline "$PWD"
build/forklift_nav_deploy/review_20261011/probe contracts "$PWD"
build/forklift_nav_deploy/review_20261011/probe ui "$PWD"
timeout 15s build/forklift_nav_deploy/review_20261011/probe race "$PWD"
```

网页会话模拟使用专用 profile 和临时目录，不访问 TTS 网站、不读取真实账号：

```bash
export PATH="$PWD/build/forklift_nav_deploy/review_20261011:$PATH"
export REVIEW_MP3_SOURCE="$PWD/src/forklift_nav_deploy/test/data/silence.mp3"
REVIEW_AUDIO_SCENARIO=retry build/forklift_nav_deploy/review_20261011/probe audio "$PWD"
REVIEW_AUDIO_SCENARIO=upper build/forklift_nav_deploy/review_20261011/probe audio "$PWD"
```

大写 MP3 模拟结果为保存成功，不构成缺陷。两种模拟都能证明伪造 ID3 前缀被接收；实际 Chrome 行为不能由模拟浏览器替代验证。

## 修复顺序与范围

先处理 F01 与 F02，保证保存冲突可识别、未编辑保持干净、保存和还原能清除修改状态。随后处理 F03、F04、F05、F06 和部署兼容性提示。最后完善 F07、数值防误操作、MP3 校验及浏览器测试前置条件。

双文件断电原子性、保存后运行节点需重启、网页验证码需人工完成，以及 `voice_once` 为运行兼容保留字段，均属于当前已说明的行为边界，本轮没有将它们计为新缺陷。

本次范围是声光配置模块及其直接调用和配置契约。未对业务规则、CAN 硬件协议、底盘控制和整个地图编辑器进行全面审查，也没有实际执行硬件下发或验证外部配音网站。仍需确认编辑器保存目标与运行节点实际加载的文件相同，以及是否允许编辑未来版本目录；这些决定部署兼容性检查应采取的形式。

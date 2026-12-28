# 声光配置

编辑器只支持新版运行包的两份配置。

| 配置 | 格式 | 负责内容 |
| --- | --- | --- |
| `signal_controller/config/signal_outputs_light_strip.yaml`（灯条，灯光编号 0–16）<br>`signal_controller/config/signal_outputs_ruibote.yaml`（瑞博特，灯光编号 1–6） | `schema_version: 1` | 字符串状态码、中文描述、唯一 `rank`、灯光型号与映射、默认输出、硬件及传输参数 |
| `business_status/config/legacy_state_constraints.yaml` | `schema_version: 3` | 状态使能、驾驶模式、确认样本数、滑动窗口、最短保持、全局阈值、安全输入超时/启动宽限和输入话题行为 |

打开配置时先选声光输出文件，再选业务状态约束文件；编辑器不做文件角色推断，
也不会自动交换两份路径。声光输出文件按型号命名，瑞博特配置需要用
`signal_outputs_file` 参数或配置对话框显式选择 `signal_outputs_ruibote.yaml`；
导出时也按 `hardware.light.model` 生成同名文件。

## 灯光型号与编号范围

`hardware.light.model` 必填，决定可用的灯光编号：

| `model` | 灯光编号范围 | `light_modes` 要求 |
| --- | --- | --- |
| `light_strip` | 0–16 | 0–16 必须全部登记 |
| `ruibote` | 1–6 | 1–6 必须全部登记 |

`idle.light_mode` 和每个 `outputs.*.light_mode` 必须落在该型号范围内，且引用
`light_modes` 中已登记的编号。`hardware.light.model` 只允许这两个值；型号与
灯光编号范围不一致时校验失败。对话框的“默认输出与硬件”页提供灯光型号下拉；
切换型号后界面会重建，但灯光下拉仍直接读取文件里的 `light_modes`，不会自动裁剪
或补全编号（字典页只支持改说明，不支持增删编号），需把 `light_modes` 条目、
默认灯光和各状态灯光都改到新范围内才能保存。

## 驾驶模式过滤器

`states.*.mode_filter` 使用 `/can_info.devmode`（0 手动，1 自动）：

| 取值 | 含义 |
| --- | --- |
| `MANUAL_ONLY` | 手动模式，`devmode == 0`，不依赖车辆状态 |
| `AUTO_NO_TASK` | 自动模式无任务，`devmode == 1` 且 `Vehicle.vehicle_state == 1` |
| `AUTO_WITH_TASK` | 自动模式有任务，`devmode == 1` 且有效的 `Vehicle.vehicle_state != 1` |
| `ANY` | 合法手动和自动模式都允许，不依赖车辆状态 |

编辑器只接受上表四个取值，与 `business_status` 解析器一致。

## 安全输入

车体业务约束的 `topics` 中，两路安全输入联合判断 3D 防护区域等级和道路线避障状态：

| 配置 | 含义 |
| --- | --- |
| `/safety/detailed_command` | 总安全动作；`behavior` 固定为 `CONTINUOUS` |
| `/safe/perceptions` | 感知报告；`behavior` 固定为 `CONTINUOUS` |
| `global.safety_input_stale_timeout_ms` | 任一路安全输入超过该时间未更新即激活安全输入中断；已判定的区域状态保留至明确恢复（必须大于 0） |
| `global.safety_input_startup_grace_ms` | 启动后两路安全输入尚未同时收到时不报输入中断，可为 0 |

两路话题使用持续条件快照，不配置 `non_continuous_hold_ms`。旧的
`protection_feedback_stale_timeout_ms`、`protection_feedback_startup_grace_ms`
以及旧话题名 `/forklift_perception/safety_feedback`、
`/forklift_perception/trajectory_avoidance_status` 不再使用；打开仍含旧字段名的
文件时，编辑器会提示字段已更名为 `safety_input_*`。话题集合是否被目标运行版本
接受，以“部署校验”结果为准。

## 构建依赖

编辑器直接使用 yaml-cpp 读写两份配置，不依赖 `business_status`、`signal_controller` 的头文件、库、消息或 catkin 导出，也无需编译这两个包。保留编辑器原有 ROS、Qt、PCL、OpenCV 等依赖，可单包构建：

```bash
colcon build --packages-select forklift_nav_deploy
source install/setup.bash
```

声光配置保存使用 libyaml 的原文位置标记，构建还需 `libyaml-dev`，运行依赖 `libyaml-0-2`。MP3 校验使用 `ffmpeg` 包中的 `ffprobe`。基本编辑只需要部署两份 YAML 文件；“部署校验”额外需要下文的两个运行版本检查工具。若 `src/CMakeLists.txt` 是 catkin 顶层文件，colcon 可能把整个 src 识别为一个包；改用 colcon 时应先保留备份并移开这个顶层文件。

## 启动

启动路径参数：

```bash
roslaunch forklift_nav_deploy forklift_nav_editor.launch \
  signal_outputs_file:=/path/to/signal_outputs_light_strip.yaml \
  state_constraints_file:=/path/to/legacy_state_constraints.yaml
```

直接运行时也使用私有参数 `~signal_outputs_file` 和 `~state_constraints_file`。未指定时
优先使用车体统一布局 `~/work/workspace/config/sensor/signal_outputs_light_strip.yaml`
与 `~/work/workspace/config/sensor/legacy_state_constraints.yaml`（按运行用户 HOME 展开）；
该布局不存在时再定位编辑器所属工作区，优先选择 src 下完整的一对配置，再检查相邻目录和
合并/隔离安装目录（旧布局 `~/work/signal_control_ws/src` 仍兼容），不查询这两个 ROS 包，
不混用不同候选目录的半套配置。所有候选都不存在时仍以前述车体统一布局为默认值，不再返回
包目录旁的猜测路径。显式参数优先，即使路径不存在也不会悄悄回退。目录结构不同时显式传入
路径。两份路径均可在配置对话框重新选择，当前会话保留选择；文件缺失不会阻止其他编辑
功能使用。

当前 launch 默认使用 `$(env HOME)/work/workspace/config/sensor` 下的两份配置
（`signal_outputs_light_strip.yaml` 与 `legacy_state_constraints.yaml`），由 roslaunch
展开为启动用户的绝对路径；切到瑞博特时把 `signal_outputs_file` 指向同目录的
`signal_outputs_ruibote.yaml`。程序也会展开私有路径参数中的 `~/`。修改 launch 后需
重新构建以更新安装目录，并重新启动编辑器；已运行的进程不会自动应用新的默认值。

编辑器的 launch 文件会为 Qt 设置 IBus 输入法变量；程序启动时还会从 `/run/user/<uid>/` 恢复 `XDG_RUNTIME_DIR` 和用户 DBus 地址（仅在调用者没有提供时设置），这样正常桌面用户只需执行 `roslaunch`。桌面会话仍必须运行 IBus 中文引擎；程序不会把英文按键伪装成汉字，也不会覆盖用户明确选择的其他输入法。

## 模块边界

- `signal_config_lib`：`SignalConfigDocument` 负责两份 YAML 的编辑、备份及保存；独立的 `signal_config_validation` 负责格式和字段校验，`yaml_source_editor` 使用 libyaml 定位原文、使用 yaml-cpp 复核修改结果。依赖 yaml-cpp、libyaml 和 Qt Core，不依赖运行包、地图数据或 Qt Widgets。路径参数读取使用编辑器原有 roscpp、roslib。
- `signal_ui_lib`：`SignalConfigDialog` 负责界面；`VehicleErrorMonitor` 订阅实时状态；`VehicleErrorWidget` 展示状态。此库不依赖地图 UI、地图管理器、点云或 RViz 实现。
- `DeployMainWindow` 仅传入配置路径并展示对话框，关闭后重载状态描述。
- 状态和话题列表来自 YAML；校验字段类型、范围、枚举、唯一 rank、字典引用、窗口约束和两份文件的状态集合一致性。只接受新格式：`hardware.light.model` 必填，灯光编号按型号收敛，`mode_filter` 仅 `MANUAL_ONLY` / `AUTO_NO_TASK` / `AUTO_WITH_TASK` / `ANY`。编辑器不复制运行包的完整状态目录，不判断业务触发条件，也不能验证某个部署版本是否实现了 YAML 中的全部状态。

UI 不维护 `SituationRow`、`DefaultOutputRow`、独立报警等级、逐状态音量、通用条件表达式等旧模型。声光表按 `rank` 降序显示；提高/降低优先级后，对包含禁用项在内的全部状态连续赋值 `N..1`，不按严重程度分组。音频 0 表示静音，253 表示继承模式默认，254 表示默认 BGM；默认音频选项遵守运行包对手动和自动模式的限制。音量统一使用 `hardware.horn.startup_volume_percent`。

声光配置的下拉框和数值输入框均忽略鼠标滚轮，仍可通过下拉列表、键盘和数值箭头修改。保留编号 0、253、254 不能删除；旧配置缺少 254 时显示“恢复默认 BGM”，仅在编辑模式下显式添加，保存前不写文件。

## 保存与生效

打开、切换编辑模式、还原和导入都不修改文件。导入将两份配置作为待保存内容，保留当前目标路径；导出按灯光型号生成 `signal_outputs_light_strip.yaml` 或 `signal_outputs_ruibote.yaml`，另加 `legacy_state_constraints.yaml`，禁止覆盖当前打开的配置。

保存前在内存中校验两份 YAML，并检查 `snapshot_stale_timeout_ms > active_snapshot_period_ms`。无效配置不会写入任何一份文件。脏状态按 YAML 字段值判断，忽略映射顺序；没有实际修改时保存不写入文件、不生成备份，也不创建锁文件。未改变的数值保留原来的小数写法。

仅修改过的文件会写入，并先创建同目录的 `.bak.<UUID>` 备份。保存和导出以加载时的原文为基础，只替换修改的值，并局部插入或删除字段，保留未修改区域的注释、空行、空格、缩进、引号和换行格式。调整优先级只修改 `rank`，不会重排文件中的状态或分组注释。新增条目使用所在映射的缩进；删除单行字段时将其行尾注释保留为独立注释。已有字段的时间间隔数值在未编辑时不变。

写入前重新解析结果并核对与内存配置一致。遇到无法可靠定位的特殊 YAML 结构（例如改变序列长度或别名共享节点造成重叠修改）时拒绝保存并报告原因，不会退回整份重写，也不会写入任何一份文件。导入的值会应用到当前目标文件布局，而不是覆盖为导入文件的排版。

双文件写入通过同目录 `.forklift.lock` 的 flock 协调编辑器，锁文件保留，关闭描述符即释放锁。加锁后、每次提交前及全部提交后重新核对文件；导出覆盖确认前绑定目标版本。冲突时拒绝覆盖，需重新打开配置。第二份提交失败时仅回滚仍为本次写入版本的文件，保留外部程序的新内容，并报告备份位置。该流程不提供跨文件的断电原子性；不遵守锁的外部编辑器仍存在最后检查到重命名之间的竞争窗口。保存不执行重启或发布硬件指令，需部署到节点实际加载路径并重启 `business_status` 和 `signal_controller` 才生效。

## 部署校验

“部署校验”异步调用 `business_status_config_check` 和 `signal_controller_config_check`，使用当前暂存内容的临时快照，不写当前配置、不创建控制节点。工具直接复用对应版本的实际解析器，检查完整状态目录和必要话题等运行约束。编辑器仍允许编辑其他版本的目录，普通格式校验通过不等于目标运行版本兼容。

优先使用私有参数 `~business_status_config_checker`、`~signal_controller_config_checker` 指定工具；其次查 PATH 和工作区安装目录。结果显示包版本和构建标识，暂存内容、源文件、工具或加载器库变化后结果失效。检查工具必须来自目标部署版本；本机工具通过不代表另一台机器或已运行的旧进程也兼容。

正常构建运行包会安装检查工具。缺少车辆消息依赖时，也可独立构建同一解析器的检查工具：

```bash
cmake -S src/business_status/tools -B build/business_status_config_tools \
  -DBUILD_TESTING=OFF -DCMAKE_INSTALL_PREFIX="$PWD/install/business_status"
cmake --build build/business_status_config_tools -j4
cmake --install build/business_status_config_tools
cmake -S src/signal_controller/tools -B build/signal_controller_config_tools \
  -DBUILD_TESTING=OFF -DCMAKE_INSTALL_PREFIX="$PWD/install/signal_controller"
cmake --build build/signal_controller_config_tools -j4
cmake --install build/signal_controller_config_tools
```

独立构建需要 CMake、C++17、yaml-cpp、Boost 和 Python 3，工具将解析器静态链接，构建标识绑定可执行文件。完整运行包的动态链接工具同时报告所加载的核心库。

## 实时状态

订阅 `/signal_controller/active_code`，消息类型为 `std_msgs/String`。显示控制器实际选中的状态码及 YAML 的 `description`，空字符串显示“无激活状态”，未知码保留原始字符串。严重程度仅按新状态码的第 4 个字符展示，不参与优先级。未收到消息的超时阈值默认取 `max(2000, 2 * active_snapshot_period_ms)` 毫秒；可用正整数私有参数 `~active_code_timeout_ms` 覆盖。约束文件无效时回退到 2000 毫秒并显示告警。关闭配置窗口时重载两份路径和监控周期，恢复消息后自动更新。

## 网页配音与 MP3 资源

保存根目录下按音频编号自动建立三位数子目录，例如音频 23 保存为 `023/23.mp3`，音频 8 保存为 `008/8.mp3`，音频 254 保存为 `254/254.mp3`。网页导出和手动导入采用相同路径规则。修改文件名不会改变音频编号对应的子目录；对话框显示最终保存路径，存在同名文件时仍需确认覆盖。

在“音频说明”页选择音频编号，点击“网页配音 / 导出 MP3”。指定保存目录和文件名（默认 `<编号>.mp3`），点击“打开配音网页”，工具会打开专用的 Chrome/Chromium 窗口，地址固定为 `https://ttsmaker.cn/`。页面加载完成后，通过私有浏览器控制通道将当前文案填入中国站正文输入框，并触发字数统计和草稿保存事件；不使用国际站 API。填入成功后不会重复覆盖网页内的后续修改。工具显示实际填入结果；网页连接或登录未就绪、输入框变化、文案超过输入框上限时明确提示，不截断文案。手动复制按钮仍保留。选择声音、完成验证码和转换后，选择 MP3 下载。工具在下载完成后把文件保存到指定位置，并关闭本次网页窗口。支持通过系统播放器试听，也可直接导入已有 MP3。没有自动下载监测能力的“用系统浏览器打开”入口已移除。

该流程使用中国站网页，不调用任何 TTS API，不需要 Token 或国际站订阅。需要本机有 Chrome/Chromium 和网络连接；网页的验证码、配额和服务可用性由网站控制。专用浏览器配置持久保存在 `${XDG_DATA_HOME:-~/.local/share}/forklift_nav_deploy/ttsmaker-profile`，保留登录 Cookie 和网站设置；网站主动过期的登录或验证码仍需重新验证。每次下载使用新的临时目录，不会接收上次会话的旧音频，不影响日常浏览器的下载目录和登录状态。同一用户同时只能打开一个配音网页，避免并发修改配置。

配音窗口默认直连，以避免系统代理导致中国站连接关闭。网络必须经过代理时，可勾选“使用系统代理”，该设置与保存目录一起记住，无需启动前声明环境变量。

若浏览器显示 `ERR_CONNECTION_CLOSED`，可在启动 `roslaunch` 的同一个终端检查：

```bash
getent hosts ttsmaker.cn
curl --noproxy '*' -sS -o /dev/null -w '%{http_code}\n' --connect-timeout 8 --max-time 12 https://ttsmaker.cn/
```

第一条没有地址表示当前终端无法解析域名；第二条检查直连的正常网页请求，超时或连接被关闭表示当前网络无法建立或完成 HTTPS 请求。关闭网页后可切换“使用系统代理”重试；网站自身返回 HTTP 错误时仍需要等待网站恢复。

每次网页会话成功接收一个 MP3；`.crdownload` 文件不会被当作已完成下载。下载和导入在后台线程创建同一内容快照，用 ffprobe 验证 MP3 容器及音轨，再通过临时文件提交，大小上限 64 MiB，解析超时默认 10 秒，可取消。解析不代表逐帧完整解码保证。已有文件需明确确认覆盖，确认后或解析期间目标改变则拒绝覆盖；失败保留原目标。无效下载不会终止会话，同名文件内容变化后可重试，浏览器提前退出时会等待已开始的保存完成。下载后保存失败会保留临时音频并显示其路径。音频 0（静音）和 253（继承标记）不能生成资源。MP3 生成、导入不会修改 YAML，也不会把音频上传到喇叭，硬件录音仍需按编号部署。

## 车体侧远程编辑（ant_ui / 网关）

笔记本上的 ant_ui 不解析本机工作区，而是编辑**车体上的**两份 YAML：

- 车体 `forklift_bus_gateway` 的 `config/bus.yaml` 顶层新增：

  ```yaml
  signal_config:
    outputs: ~/work/workspace/config/sensor/signal_outputs_light_strip.yaml
    constraints: ~/work/workspace/config/sensor/legacy_state_constraints.yaml
  ```

  路径按网关运行用户的 HOME 展开 `~/`，必须是绝对路径、两份成对且不同；`fs_root` 必须有效
  （备份目录在 `<fs_root>/backups/`）。网关启动时校验，并在 pong 的 `signal_config`
  字段（能力位 `signal-config`）里上报；文件不存在只告警，仍会上报路径。
- 网关文件服务只对这两个文件额外放行 `read/stat/write`（可位于 `fs_root` 之外），
  `list/mkdir/remove/rename` 仍只允许 `fs_root` 内，不能借白名单列举或删除其目录。
- ant_ui 连上车体后，「车体配置」用 pong 上报的路径，初次加载异步预读、保存逐文件写，
  并带上加载时内容的 SHA-256 作为 `expect_sha256`；车体侧据此拒绝覆盖别人刚改过的文件，
  覆盖前自动备份。两份文件**没有跨文件事务**：第二份写失败时第一份已生效，
  对话框会点名失败项，重试只写未成功的一份。
- 车体模式下对话框标题为「声光配置（车体）」，「打开配置」变为「重新读取」，
  「导入」隐藏，「部署校验」禁用（它需要车体本机运行环境）；「导出」仍导出到本机目录。
- 工具本体（`forklift_nav_editor` / `DeployMainWindow`）行为不变：`SignalConfigDocument`
  的远程文件访问默认未注入，仍按本机路径解析、加锁与备份。

## 验证

声光配置及地图的既有 6 组回归已在屏幕框选改造后重新执行并通过。
按用户要求，UI 验证完成后删除了本模块的 `test` 目录及对应构建入口。
验证记录见 [屏幕框选 UI 验证](box_selection_ui_2026-10-12/README.md)；
此前声光修复的历史记录仍保留在 [修复结果](signal_configuration_fix_results_2026-10-12.md)。

工作区 `tools/test_signal_config_checkers.py` 检查真实工具的返回协议、目录拒绝和合法自定义优先级。其 `--runtime-fixtures` 生成独立预设夹具供运行包既有回归测试使用，避免用用户定制 YAML 验证出厂值断言。通过 `BUSINESS_STATUS_TEST_CONFIG`、`SIGNAL_CONTROLLER_TEST_CONFIG` CMake 参数指定夹具；旧 ctest 版本需进入各构建目录后运行 `ctest --output-on-failure`。

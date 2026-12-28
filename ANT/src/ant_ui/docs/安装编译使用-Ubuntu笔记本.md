# 在 Ubuntu 笔记本上安装、编译与使用 ant_ui

本文对应**现有阶段实现**：`ant_ui` 通过 HP-Socket TCP 收发协议帧，不直连 ROS master。
笔记本只用界面时**不需要安装 ROS**，也不需要 `roscore`；用 `ANT_UI_WITH_ROS=OFF` 的纯 CMake
构建即可。默认把 `forklift_nav_deploy` 的地图 / JSON v2 编辑器编进「部署工具」页。

> 系统基线：Ubuntu 20.04 / 22.04，x86_64，Qt 5.12+。
> 已在 Ubuntu 20.04.6 + Qt 5.12.8 + CMake 3.16 上验证。

## 零、最快路径（一条命令）

```bash
cd ~/catkin_ws/src/ant_ui
./install_ubuntu_laptop.sh --yes
```

它会依次完成：装 apt 依赖 → 找/下载并解压 HP-Socket Linux SDK → 纯 CMake 构建 →
无界面自检，最后打印可执行文件路径。全程无需手工搬运任何文件；没有 sudo 密码时
会自动退到「解压到用户目录」的免 sudo 方案。

想看它每一步在做什么，或先只检查环境：

```bash
./install_ubuntu_laptop.sh --check     # 只检查，不安装、不下载
./install_ubuntu_laptop.sh             # 交互式（apt 前会询问）
```

其余分步说明见下文 1~10 节。

## 1. 目录准备

纯 CMake 构建要求两个源码目录同级：

```text
~/catkin_ws/
└── src/
    ├── ant_ui/                 # 本程序
    └── forklift_nav_deploy/    # 地图/JSON 编辑器源码（部署工具页）
```

`ANT_UI_TOOL_ROOT` 默认就是 `ant_ui/../forklift_nav_deploy`。缺少它时构建不会失败，但
「部署工具」页会被静默跳过（配置日志出现 `工具可移植层: 跳过`）。

如果确实只需要协议调试壳：

```bash
cmake -S src/ant_ui -B build-ant-ui -DANT_UI_WITH_TOOL=OFF ...
```

本工作区中 `src/ant_ui` 已存在，`src/forklift_nav_deploy` 也在；新机器按同样布局拷贝即可。

## 2. 安装系统依赖

```bash
sudo apt update
sudo apt install -y \
  build-essential cmake pkg-config \
  qtbase5-dev qtbase5-private-dev libqt5opengl5-dev libx11-dev \
  libyaml-cpp-dev libyaml-dev \
  libgtest-dev ffmpeg
```

| 包 | 用途 | 是否必需 |
|---|---|---|
| `build-essential` / `cmake` / `pkg-config` | 编译工具链 | 必需 |
| `qtbase5-dev` | Qt5 Core / Gui / Widgets / Network | 必需 |
| `qtbase5-private-dev` | QtGui 私有头 `QZipReader/QZipWriter`（地图压缩包 `storage/zip_archive`） | 必需 |
| `libqt5opengl5-dev` | 3D 地图视图（`Qt5::OpenGL`） | 必需 |
| `libx11-dev` | 窗口嵌入后端 `x11` | 建议（缺失时自动降级，仅告警） |
| `libyaml-cpp-dev` | 部署工具页的声光信号配置 | 编入工具层时必需 |
| `libyaml-dev` | 工具页的 YAML 文本编辑 | 编入工具层时必需 |
| `libgtest-dev` | 单元测试 | 可选（缺失时测试被跳过） |
| `ffmpeg` | 工具页音频试听（`ffprobe`） | 可选 |

确认版本：

```bash
cmake --version          # 需 >= 3.5
dpkg -s qtbase5-dev | grep Version
```

## 3. 准备 HP-Socket（Linux SDK）

`ant_ui` 用 HP-Socket 的 **C API**（`libhpsocket4c`）。SDK 根目录必须同时具备：

```text
<HPSOCKET_ROOT>/include/hpsocket/HPSocket.h
<HPSOCKET_ROOT>/lib/hpsocket4c/x64/libhpsocket4c.so
```

### 3.1 取得 Linux 包

从 HP-Socket 发布页下载 **`hp-socket-6.0.9-lib-linux.7z`**（或更新的 6.x 同名包）。
注意不要拿成 `hp-socket-*-lib-win` / `hp-socket-*-sdk-win`：那是 Windows SDK，
里面只有 `.lib` / `.dll`，Linux 链接会失败。

```bash
sudo apt install -y p7zip-full
cd ~ && 7z x hp-socket-6.0.9-lib-linux.7z
```

### 3.2 放置（三种布局都能识别）

| 布局 | 示例 |
|---|---|
| 扁平（推荐） | `~/hp-socket/include/hpsocket/HPSocket.h` |
| 保留包目录名 | `~/hp-socket/hp-socket-6.0.9-lib-linux/include/hpsocket/HPSocket.h` |
| 放进工作区 | `src/ant_ui/third_party/hp-socket/include/hpsocket/HPSocket.h` |

脚本与本文档的检查会自动在候选目录下展开 **1~2 层子目录**，
所以直接 `7z x` 到 `~/hp-socket`（会多出一层 `hp-socket-6.0.9-lib-linux/`）也能用。

自检：

```bash
cd ~/catkin_ws/src/ant_ui
./tools/setup_ubuntu_laptop.sh --check | sed -n '/== 3/,/== 4/p'
#   PASS HP-Socket: /home/<user>/hp-socket/hp-socket-6.0.9-lib-linux
#   PASS 库: .../lib/hpsocket4c/x64/libhpsocket4c.so
```

CMake 的查找顺序是：`-DHPSOCKET_ROOT=...` > 环境变量 `HPSOCKET_ROOT` >
`ant_ui/third_party/hp-socket`。脚本还会额外尝试 `~/hp-socket`、`~/sdk/hp-socket`、
`~/sdk`、`third_party`、`/opt/hp-socket`，并把命中的实际目录回报给你。

> HP-Socket 官方 Linux 包分 x86 与 x64；本机是 x86_64。ARM 笔记本请先确认 SDK 是否提供对应架构。
> 若库只在 `lib/hpsocket4c/libhpsocket4c.so`（少一层 `x64`），CMake 也会查找。
> 只有 `libhpsocket4c.a`（静态库）同样可用。

### 3.3 `FAIL 未找到可用的 HP-Socket Linux SDK`

按脚本列出的「查找过的目录」逐项确认，常见原因只有三种：

| 原因 | 处理 |
|---|---|
| 还没下载/解压 | 回到 3.1，确认解压出 `include/` 与 `lib/` 两个目录 |
| 解压位置的层级比预期深 | 不用移动文件，直接把上层目录传给脚本：`--hpsocket ~/hp-socket` 或 `export HPSOCKET_ROOT=~/hp-socket` |
| 只有头文件没有库 | 包不完整（裁剪版）；重新下载完整 `lib-linux` 包 |

## 4. 脚本

两个脚本，二选一：

| 脚本 | 用途 |
|---|---|
| `./install_ubuntu_laptop.sh` | **一键**：装依赖 + 下载/解压 HP-Socket + 构建 + 自检 |
| `./tools/setup_ubuntu_laptop.sh` | 分步：只检查 / 只构建 / 只自检，适合已备好 SDK 或排障 |

两个脚本都不修改仓库源码，也不改系统配置。

### 4.1 `install_ubuntu_laptop.sh`（一键）

```bash
cd ~/catkin_ws/src/ant_ui

./install_ubuntu_laptop.sh --yes          # 全自动，一条命令到底
./install_ubuntu_laptop.sh                # 交互式：装软件前会询问
./install_ubuntu_laptop.sh --check        # 只检查环境（不装、不下）
./install_ubuntu_laptop.sh --offline      # 不联网，只用已有 SDK
```

| 参数 | 说明 |
|---|---|
| `--yes` / `-y` | 不再询问（apt 直接执行） |
| `--check` / `--build` / `--selftest` | 只做其中一步 |
| `--offline` | 不下载；SDK 缺失即报错 |
| `--skip-deps` | 不碰 apt |
| `--sdk-dir <目录>` | SDK 存放/解压位置，默认 `~/hp-socket` |
| `--hpsocket <目录>` | 直接用已有的 SDK（可指父目录） |
| `--hp-version <版本>` | 默认 `6.0.9` |
| `--build-dir` / `--jobs` / `--no-tests` | 透传给构建 |
| `--map <目录>` | 结束后打印用该地图启动的命令 |

下载源顺序：gitee（`ldcsaa/hp-socket`）→ GitHub release；包名按架构选
`hp-socket-<版本>-lib-linux.7z`（aarch64 用 `lib-arm-raspberry.7z`）。

解压优先用系统 `7z`；没有时用 `apt-get download p7zip` 解到 `~/.local/p7zip`
（**不需要 sudo**），再退到 `py7zr`。因此即使没有管理员密码也能装完。

### 4.2 `setup_ubuntu_laptop.sh`（分步）

脚本只做检查、配置、构建和自检，不修改仓库源码。

```bash
cd ~/catkin_ws/src/ant_ui

# 1) 环境检查（默认动作）
./tools/setup_ubuntu_laptop.sh --check

# 2) 查看需要安装的包；加 --yes 才会真正调用 sudo apt
./tools/setup_ubuntu_laptop.sh --deps
./tools/setup_ubuntu_laptop.sh --deps --yes

# 3) 构建（默认 build-ant-ui）
./tools/setup_ubuntu_laptop.sh --build

# 4) 无界面回环自检
./tools/setup_ubuntu_laptop.sh --selftest

# 或一次跑完：检查 → 构建 → 自检
./tools/setup_ubuntu_laptop.sh --all
```

常用参数：

| 参数 | 说明 |
|---|---|
| `--hpsocket <目录>` | 指定 HP-Socket 根目录；也可指向包含 SDK 的父目录（自动展开 1~2 层） |
| `--tool-root <目录>` | 指定 `forklift_nav_deploy` 根目录 |
| `--build-dir <目录>` | 构建目录，默认仓库根下 `build-ant-ui` |
| `--jobs <N>` | 并行编译数，默认 `nproc` |
| `--no-tests` | 传 `-DANT_UI_BUILD_TESTS=OFF`，只编程序 |
| `--map <目录>` | 只打印用该地图启动的命令 |
| `--yes` | 配合 `--deps` 真正执行 apt 安装 |

脚本失败会以非 0 退出，并在最后一行给出修复提示。

## 5. 手动构建

不使用脚本时：

```bash
cd ~/catkin_ws

cmake -S src/ant_ui -B build-ant-ui \
      -DCMAKE_BUILD_TYPE=Release \
      -DANT_UI_WITH_ROS=OFF \
      -DANT_UI_TOOL_ROOT="$PWD/src/forklift_nav_deploy" \
      -DHPSOCKET_ROOT="$HOME/hp-socket"

cmake --build build-ant-ui -j"$(nproc)"
```

配置成功的标志（关键几行）：

```text
-- HP-Socket: /home/<user>/hp-socket/lib/hpsocket4c/x64/libhpsocket4c.so  [hpsocket4c (C API)]
-- 嵌入后端: x11
-- 部署工具页面: 工具编辑器原码（json_editor_page.cpp）
-- yaml-cpp: 系统包
-- libyaml(系统): /usr/lib/x86_64-linux-gnu/libyaml.so
-- 工具可移植层: 启用（.../forklift_nav_deploy）
-- ROS 话题名查询: 关闭（纯 Qt 构建）
```

产物：`~/catkin_ws/build-ant-ui/ant_ui`。

> **旧缓存坑**：仓库里已有的 `build-ant-ui/CMakeCache.txt` 可能记着
> `HPSOCKET_ROOT=/path/to/hp-socket`。上面的命令每次都会显式覆盖该缓存值；
> 仍然异常时执行 `rm -rf build-ant-ui` 后重配。

### 5.1 构建选项

| 选项 | 默认 | 说明 |
|---|---|---|
| `ANT_UI_WITH_ROS` | 找到 catkin 时 ON | 笔记本只用界面请显式 `OFF` |
| `ANT_UI_WITH_TOOL` | ON | 是否编入部署工具源码 |
| `ANT_UI_TOOL_ROOT` | `../forklift_nav_deploy` | 工具源码根目录 |
| `ANT_UI_BUILD_TESTS` | ON | 是否构建测试 |
| `ANT_UI_EMBED_BACKEND` | `auto` | `auto` / `x11` / `none` |
| `HPSOCKET_ROOT` | 环境变量或 `third_party/hp-socket` | HP-Socket 根目录 |

### 5.2 单元测试

```bash
cd ~/catkin_ws/build-ant-ui
ctest -R ant_ui --output-on-failure
```

无显示器的机器用：

```bash
QT_QPA_PLATFORM=offscreen ctest -R ant_ui --output-on-failure
# 或
xvfb-run -a ctest -R ant_ui --output-on-failure
```

只跑与笔记本部署最相关的三组：

```bash
QT_QPA_PLATFORM=offscreen ctest -R "ant_ui_protocol|ant_ui_config|ant_ui_tool_portable" --output-on-failure
```

## 6. 运行

```bash
cd ~/catkin_ws
./build-ant-ui/ant_ui
```

启动后默认在本机 `0.0.0.0:9201` 监听协议帧，并显示主窗口。监听地址与端口取自
`ant_ui.json` 的 `protocol.server` 段（`bind`/`port`，见 [README](../README.md)），
改完重启生效。

### 6.1 命令行参数

| 参数 | 作用 |
|---|---|
| `--listen <端口>` | 覆盖本机监听端口（地址仍取 `ant_ui.json` 的 `protocol.server.bind`，端口默认 `9201`） |
| `--connect <host:port>` | 启动即连车体网关（默认端口 `9100`） |
| `--open-map <目录>` | 启动后直接打开地图视图 |
| `--data-root <目录>` | 工具层配置/数据根目录，默认程序所在目录 |
| `--selftest [端口]` | 无界面自检，本机起监听 + 回环发一帧 |

环境变量：

| 变量 | 作用 |
|---|---|
| `QT_QPA_PLATFORM=offscreen` | 无显示器运行/自检 |
| `ANT_UI_TRACE=1` | 打印每一帧的 `[ant_ui] RX …` 到 stderr |
| `ANT_UI_EXIT_AFTER_MS=<毫秒>` | 到时自动退出，便于脚本冒烟 |

### 6.2 无界面自检

```bash
QT_QPA_PLATFORM=offscreen ./build-ant-ui/ant_ui --selftest 19201
```

期望输出并返回 0：

```text
server received 120 bytes, reserved=7, frame=128 -> OK
```

### 6.3 桌面快捷方式

新建 `~/.local/share/applications/ant-ui.desktop`：

```ini
[Desktop Entry]
Type=Application
Name=ANT 上位机
Exec=/home/<user>/catkin_ws/build-ant-ui/ant_ui --connect 192.168.1.100:9100
Path=/home/<user>/catkin_ws
Terminal=false
Categories=Utility;
```

把 IP 换成车体网关地址；不需要自动连接就删掉 `--connect ...`。
双击首次运行时，若文件管理器提示不受信任，右键选择「允许启动」。

配置文件由 Qt 保存在 `~/.config/ANT/ANT UI.conf`（连接地址、监听端口、上次地图目录等）。

## 7. 使用流程（只做上位机）

### 7.1 连接车体

车体侧需运行车体网关 `windows_bus_gateway`（车体只装网关时就用它，
`forklift_bus_gateway` 是仓库内的开发版），默认监听 `0.0.0.0:9100`。笔记本侧二选一：

- 菜单 **车体文件 → 连接IP…**，填 IP（默认 `192.168.1.100`）与端口（默认 `9100`）；
- 启动参数 `--connect 192.168.1.100:9100`。

连接状态显示在状态栏；断线会自动重连。地址会被记住。

连接成功、网关上报 `file-service` 能力后，如果部署工具页来源仍是「车体文件」且页面
仍是空白（没有打开地图、没有导入点云），软件会自动读取车体上的默认文件：

- 地图：`fs_root` 相对的 `MAPS/load`（车体统一布局 `fs_root: ~/work` 时即
  `~/work/MAPS/load`）；默认 `fs_root: ~/work/MAPS` 时自动回退到 `load`；
- 点云：`pointcloud_map` 下按车体目录顺序的第一个 `.pcd`（`~/work/pointcloud_map`）；
  回退目录为 `MAPS/pointcloud_map`。

地图按「车体文件」来源打开，之后保存会写回同一目录；「点云来源」保持默认
「自动」（该按钮已隐藏）。自动加载不弹模态框，结果写状态栏与操作日志；已有地图或已导入点云时
不会覆盖。目录不存在或文件服务未启用时只提示「未找到…」，不影响手动导入。

### 7.2 打开本地地图

部署工具页默认是**车体文件**来源；点顶栏「保存」左侧的「切换本机文件」后，再用「导入地图」/Ctrl+O
选择包含 JSON v2 六个文件的目录：

```text
meta.json  nodes.json  edges.json  bindings.json  zones.json  landmarks.json
```

仓库内可用样例：

```text
~/catkin_ws/src/forklift_nav_deploy/schema/schema_v2/converted
```

窗口内可切换楼层（F1/F2…）、`俯视（编辑）` / `透视（观察）`，点「适应视图」自动取景。
目录中有 `.pcd` / `.ply` 时会一并加载点云（原样加载，不抽稀）。
本机目录选择会被记住，但启动时不再自动加载上次本机地图。

### 7.3 从车体查看文件 / 导入地图、模型、点云

先连接车体，再使用 **车体文件** 菜单：

- **查看文件…**：只读浏览 `fs_root` 下的目录，显示名称/类型/大小/修改时间；JSON/YAML/TXT 等文本文件可只读预览，不提供写/删/改名；
- **导入 → 地图…**：在目录浏览器中选择 JSON v2 地图目录（含 `meta.json`、`nodes.json` 等六个文件），
  只需读取地图文件，适合笔记本不保存地图副本的场景；
- **导入 → 模型…**：选择车体上的 `.stl`，作为画布中的车体显示模型；
- **导入 → 点云图…**：选择 `.pcd` / `.ply`，立即在画布显示（点云来源按钮已隐藏，默认「自动」）；
- **退出连接**：停止自动重连并清除状态栏链路信息。

导入只读取车体文件；地图保存时同步回写车体并确认落盘，失败的文件进入待回传队列。

### 7.4 部署工具页

主窗口标签页中的「部署工具」是工具编辑器的 1:1 复刻：站点 / 路径 / 区域、撤销、
保存、快捷键、右键菜单、俯视编辑与透视观察。配置与上次本机目录记录来自
`--data-root` 指定的位置（默认程序目录）；启动默认车体文件，不自动打开上次本机地图。

若该页显示为协议调试页，说明构建时没有编入工具层，检查第 5 节的配置日志。

### 7.5 车体配置（声光输出 / 业务约束）

「部署工具 → 配置 → 车体配置」编辑**车体上的**两份 YAML（不是笔记本本地文件）：

- 前提：车体 `forklift_bus_gateway` 可连接，两份配置在车体统一布局
  `~/work/workspace/config/sensor/` 下：

  ```yaml
  bus:
    fs_root: ~/work
  signal_config:
    outputs: ~/work/workspace/config/sensor/signal_outputs_light_strip.yaml
    constraints: ~/work/workspace/config/sensor/legacy_state_constraints.yaml
  ```

- 网关在 pong 里上报 `signal_config` 时直接用上报路径；没上报（旧网关/独立网关/
  `bus.yaml` 未配该段）时显示车体统一布局 `~/work/workspace/config/sensor/...`，
  并经文件服务按 `fs_root` 相对路径 `workspace/config/sensor/...` 读写——因此
  `fs_root` 需要覆盖 `~/work`（如 `fs_root: ~/work`）；
- 打开时从车体读取两份 YAML；「保存」经文件服务写回车体（分块 + SHA-256），
  车体侧覆盖前自动备份到 `<fs_root>/backups/`，若文件已被别人改动则提示冲突、不覆盖；
- 车体模式下「打开配置」变为「重新读取」（路径由网关/统一布局提供，不能在本机另选
  文件），「导入」隐藏，「部署校验」禁用；「导出」仍是导出到笔记本本地目录；
- 未连接车体：「车体配置」只提示两条车体路径并要求先「车体文件 → 连接IP…」，
  不再读写笔记本 `%USERPROFILE%\work\workspace\...`。

### 7.6 本机协议联调（可选）

本机监听 `9201` 后，用仓库自带的纯标准库脚本发帧（不需要 ROS）：

```bash
cd ~/catkin_ws/src/ant_ui
python3 tools/send_topic.py --host 127.0.0.1 --port 9201 \
  --topic /chassis/battery --op publish --mode data \
  --msg-type custom_msgs/BatteryState \
  --json '{"voltage":48.2,"percent":86}'
```

帧会出现在状态栏与终端；设置 `ANT_UI_TRACE=1` 可看到完整收帧日志。
全部合法/非法用例见 `协议示例集.md` 与 `tools/protocol_examples.py`。

## 8. 常见问题

| 现象 | 原因与处理 |
|---|---|
| 检查报 `FAIL 未找到可用的 HP-Socket Linux SDK` | 见 3.3：多为未解压、解压后多一层、或误放了 Windows SDK。脚本会打印查找过的目录与命中的归档 |
| 配置时报 `未找到 HP-Socket` | `HPSOCKET_ROOT` 不对。确认 `include/hpsocket/HPSocket.h` 与 `lib/hpsocket4c/x64/libhpsocket4c.so` 同时存在，或传 `-DHPSOCKET_ROOT=...` |
| 运行时 `libhpsocket4c.so.6: cannot open shared object file` | 构建目录被移动/拷贝到别的机器。CMake 已为可执行文件写入 `BUILD_RPATH`（含 `build-ant-ui/hpsocket-runtime` 软链）；请在目标机重编，或临时 `export LD_LIBRARY_PATH="$HPSOCKET_ROOT/lib/hpsocket4c/x64:$LD_LIBRARY_PATH"` |
| 配置报 `Could NOT find Qt5` | 没装 `qtbase5-dev`；3D 视图还缺 `libqt5opengl5-dev` |
| 配置报「QtGui 私有头不可用 / 未找到 qzipreader_p.h」 | 没装 `qtbase5-private-dev`（地图压缩包模块需要 QZipReader/QZipWriter） |
| 启动报 `Could not find the Qt platform plugin "xcb"` | Wayland 会话可试 `QT_QPA_PLATFORM=xcb ./ant_ui`；仍失败则重装 `qtbase5-dev` / `libqt5gui5` |
| 3D 区域显示降级提示 | 需要 OpenGL 3.3 Core。用 `glxinfo -B`（`mesa-utils`）确认；远程桌面/虚拟机常只有软件 GL，换本地会话测试 |
| 配置日志里「部署工具页面: 跳过」 | `ANT_UI_TOOL_ROOT` 不对，或传了 `-DANT_UI_WITH_TOOL=OFF` |
| 测试数比 README 少 / 提示未找到 GTest | 安装 `libgtest-dev`，或忽略（不影响程序运行） |
| 连不上车体 | `ping <车体IP>`；确认车体 `windows_bus_gateway` 已启动且监听 9100（`ss -lntp \| grep 9100`）；检查车体防火墙 |
| 本机监听 9201 失败 | 端口被占用：`ss -ltnp \| grep 9201`，换 `--listen 9202` |
| 音频试听报 `未找到音频解析器 ffprobe` | `sudo apt install ffmpeg` |
| 中文显示为方块 | 安装中文字体：`sudo apt install fonts-noto-cjk` |

## 9. 更新与清理

```bash
cd ~/catkin_ws/src/ant_ui
git pull                       # 或重新拷贝源码
cd ~/catkin_ws
cmake --build build-ant-ui -j"$(nproc)"
```

彻底重来：

```bash
rm -rf ~/catkin_ws/build-ant-ui
rm -f ~/.config/ANT/"ANT UI.conf"     # 清掉记住的连接地址/端口/地图目录
```

## 10. 与 catkin 开发机的区别

| 场景 | 构建方式 | ROS | 说明 |
|---|---|---|---|
| Ubuntu 开发机 | `catkin_make --pkg ant_ui` | 需要 | 可查 ROS 话题名；`devel/lib/ant_ui/ant_ui` |
| Ubuntu 笔记本（本文） | 纯 CMake，`ANT_UI_WITH_ROS=OFF` | 不需要 | 只做协议收发与界面；功能与上面一致，除了 ROS 话题名查询 |
| Windows | MinGW 交叉编译 / MSVC | 不需要 | 见 README「在 Ubuntu 上交叉编译出 `ant_ui.exe`」 |

笔记本方案不运行 `tools/acceptance_check.sh`（它需要 `roscore` 与网关节点），
用第 6.2 节的 `--selftest` 和 5.2 节的 ctest 作为验收即可。

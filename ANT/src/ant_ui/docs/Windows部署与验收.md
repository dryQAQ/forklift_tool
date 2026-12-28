# Windows 部署与验收（阶段 C / N5）

本文回答两件事：**Windows 机器上需要转移哪些文件**、**怎么一键装起来**，
以及附录 N5 的验收清单。

---

## 1. 需要转移的文件

### 1.1 最短清单（必须，少一个就起不来）

发布目录 `build-mingw/dist/`（或发布的 zip）里这 10 个文件是**硬依赖**：

| # | 文件 | 约大小 | 用途 | 缺失表现 |
|---|---|---:|---|---|
| 1 | `ant_ui.exe` | 8.3 MB | 主程序（PE32+ GUI 子系统，双击不弹黑框） | — |
| 2 | `HPSocket4C.dll` | 0.4 MB | TCP 协议栈（HP-Socket C API） | 启动即报缺 DLL |
| 3 | `Qt5Core.dll` | 6.2 MB | Qt 运行时 | 启动即报缺 DLL |
| 4 | `Qt5Gui.dll` | 6.3 MB | Qt 图形 | 启动即报缺 DLL |
| 5 | `Qt5Widgets.dll` | 5.5 MB | Qt 控件 | 启动即报缺 DLL |
| 6 | `Qt5Network.dll` | 1.7 MB | Qt 网络（连接车体） | 启动即报缺 DLL |
| 7 | `libwinpthread-1.dll` | 0.6 MB | MinGW 线程运行时 | 启动即报缺 DLL |
| 8 | `libstdc++-6.dll` | 1.7 MB | GCC C++ 运行时（**Qt 的 DLL 也依赖它**） | 启动即报缺 DLL |
| 9 | `libgcc_s_seh-1.dll` | 0.1 MB | GCC 异常处理运行时（Qt 也依赖） | 启动即报缺 DLL |
| 10 | `platforms\qwindows.dll` | 1.8 MB | Qt 平台插件 | `could not load the Qt platform plugin "windows"` |

> 为什么用 MinGW 构建还要带 `libwinpthread-1.dll`：`-static-libgcc -static-libstdc++`
> 只静态链接**本程序**的 GCC/C++ 运行时，Qt 自己的 DLL 仍是动态链接，
> 仍需 `libwinpthread-1` / `libstdc++-6` / `libgcc_s_seh-1`。
> `tools/build_mingw_cross.sh` 现在会按**每个已收集 DLL** 的导入表递归补齐，
> 并在自检里逐个复核（早期版本只扫 exe，会漏掉 `libstdc++-6.dll`）。

### 1.2 建议清单（可选功能）

| 文件 | 对应功能 | 缺失影响 |
|---|---|---|
| `imageformats\qico.dll` | 标题栏 / 任务栏的窗体 logo（`resources/logo.ico`） | 窗体图标退回 `logo.png` |
| `imageformats\qjpeg.dll` / `qgif.dll` | 旧 pcd2grid 导出对话框的 JPG/GIF 写盘；当前「导出图片」只导出画布 PNG，不再依赖 | 无（当前 UI 不再调用） |
| `imageformats\qsvg.dll` | 顶部分组栏 / 左侧动作栏的 `resources/icons/fa-*.svg` 图标 | 按钮只显示文字，不显示图标 |
| `install_ant_ui.bat` | 一键安装（批处理） | 需手动复制 |
| `install_ant_ui.ps1` | 一键安装（PowerShell，推荐） | 同上 |
| `ant_ui.json` | 统一配置（`protocol`/`display`/`topics` 三段，带注释；`display.pages` 管模块页启用/命名）；改协议/显示/订阅都只改这一个文件 | 程序全部使用内置默认值（协议 `auto`、监听 `0.0.0.0:9201` 等） |
| `link_check.ps1` | 现场链路诊断脚本（只读，输出 `link_report.txt`） | 需手工 ping/查看 Wi‑Fi 信息 |
| `文件清单.txt`、`README-Windows.txt` | 现场交接说明 | 无功能影响 |

### 1.3 **不需要**转移

| 项 | 原因 |
|---|---|
| `models\*.STL`（叉车模型） | 车体模型由现场选择（`车体文件 → 导入 → 模型…` 或本地 `模型 → 选择 STL`），生产环境由 `GlobalParam.yaml` 指向；包内不带避免版本漂移 |
| 地图数据（`nodes.json` 等） | 属现场资产：由「车体文件 → 导入 → 地图…」取，或本地选目录 |
| Qt 安装包 / VC++ Redistributable / MinGW 运行时安装包 | 全部运行库已随包提供；本构建不依赖 MSVC 运行时 |

### 1.4 传输方式

把**整个目录**拷走即可（U 盘 / 内网共享）：

```bash
# Linux 侧：打包（会自动交叉编译并附安装脚本）
cd ~/catkin_ws/src/ant_ui
./tools/package_windows.sh                 # 可选 VERSION=2.3.0
# → build-mingw/ant_ui-win-x64-<版本>.zip 与同名 .sha256
```

Windows 侧核对完整性：

```powershell
Get-FileHash .\ant_ui-win-x64-*.zip -Algorithm SHA256
# 与 .sha256 文件里的值比对
```

### 1.5 如果要自己编译（源码包）

运行包是"拿来就跑"，不含源码。**Windows 上改代码/调试**需要另一条产物：

```bash
cd ~/catkin_ws/src/ant_ui
./tools/package_windows_source.sh          # 可选 VERSION=2.3.0
# → build-win-src/ant_ui-win-src-<版本>.zip 与同名 .sha256
```

包内是 `ant_ui/`（含 `third_party/`、`CMakeLists.txt`、`ant_ui.pro`）与
`forklift_nav_deploy/` 两个兄弟目录，用 QtCreator + Qt 5.12.8 `mingw73_64`
直接构建。步骤与排错见 [QtCreator-Windows构建.md](./QtCreator-Windows构建.md)。

| 对比 | 运行包（本节 1.1–1.4） | 源码包（1.5） |
|---|---|---|
| 内容 | exe + DLL + 安装脚本 | 源码 + `third_party/` + 构建脚本 |
| 需要 Qt | 不需要 | 需要 Qt 5.12.8 mingw73_64 |
| 目标机器 | 现场部署 | 开发机（Win10/11 x64） |
| 产出自 | `tools/package_windows.sh` | `tools/package_windows_source.sh` |

---

## 2. 一键安装（Windows）

### 2.1 推荐：批处理（双击即可）

1. 解压 zip（**整个文件夹**，不要只拖 `ant_ui.exe` 出来）；
2. 双击 `install_ant_ui.bat`；
3. 装完自动建桌面快捷方式，并跑一次 `ant_ui.exe --selftest`（协议回环，不开窗口）。

脚本做的事：

```
检查 x64 + ant_ui.exe + platforms\qwindows.dll
  → 复制到 %LOCALAPPDATA%\ant_ui
  → 生成 uninstall.bat 与「启动 ant_ui.bat」
  → 桌面快捷方式（失败不致命）
  → --selftest 自检
```

可选参数：

| 参数 | 作用 |
|---|---|
| `/dir D:\apps\ant_ui` | 自定义安装目录 |
| `/portable` | 只在当前位置生成启动脚本，**不复制任何文件**（U 盘直跑） |
| `/?` | 帮助 |

不需要管理员权限，不写注册表，不装服务；卸载 = 运行安装目录里的 `uninstall.bat`
（地图数据与 `~/.config` 下的用户配置**不会**被删）。

### 2.2 PowerShell 版（同功能，便于域环境批量）

```powershell
powershell -ExecutionPolicy Bypass -File .\install_ant_ui.ps1
# 或
powershell -ExecutionPolicy Bypass -File .\install_ant_ui.ps1 -InstallDir D:\apps\ant_ui -SkipSelfTest
```

> **编码要求**：两个安装脚本都必须是 **纯 ASCII**；`.ps1` 还必须带 UTF-8 BOM。
> Windows PowerShell 5.1 在中文系统上按 GBK 读取无 BOM 的 `.ps1`，
> 一旦脚本里有中文，就会被解成乱码并报
> `表达式或语句中包含意外的标记` / `UnexpectedToken`。
> `tools/package_windows.sh` 打包时会强制加 BOM 并检查非 ASCII 字符，
> 所以**从发布包解压出来的脚本可以直接跑**；如果自己改过脚本，请保持 ASCII。

### 2.3 什么都不装（绿色运行）

直接双击 `ant_ui.exe` 也能跑，前提是同目录的 8 个硬依赖都在。

---

## 3. Linux 侧构建（生成上面这些文件）

```bash
cd ~/catkin_ws/src/ant_ui

./tools/setup_mingw_toolchain.sh --check   # 先确认环境
./tools/build_mingw_cross.sh               # 编译 + 收集运行库 + 导入表自检
./tools/package_windows.sh                 # 打 zip + 安装脚本 + 文件清单
```

环境由 `tools/setup_mingw_toolchain.sh` 准备（全部装用户目录，无需 sudo）：

| 组件 | 位置 | 说明 |
|---|---|---|
| MinGW-w64 交叉编译器 | `~/toolchains/mingw64/usr` | apt 的 `.deb` 解包，不污染系统 |
| Qt5 for Windows (MinGW) | `~/QtWin/5.12.8/mingw73_64` | 版本必须与宿主 `moc` 一致（脚本会核对） |
| HP-Socket Windows SDK | `~/sdk/hp-socket-win` | 取 x64 的 `HPSocket4C.lib` + `HPSocket4C.dll` |
| yaml-cpp / libyaml | `~/sdk/yaml-cpp-win`、`~/sdk/libyaml-win` | 源码交叉编译成静态库 |

`build_mingw_cross.sh` 会**按每个已收集 DLL 的导入表递归**收集运行库
（Qt 的 DLL 自己也依赖 `libstdc++-6.dll` / `libgcc_s_seh-1.dll`，
只看 exe 会漏），并用 `objdump -p` 逐项复核，所以新增依赖时不需要手工维护清单
（早期版本漏过 `qwindows.dll`，后来漏过这两个运行时）。

---

## 4. N5 验收清单

在**真实 Windows 机器**上逐项打勾（`wine` 只够冒烟，不能代替本条）。

| # | 事项 | 操作 | 判据 | 状态 |
|---|---|---|---|---|
| 1 | 启动无缺 DLL | 双击桌面快捷方式 | 主窗口出现，无「缺少 xxx.dll」弹窗 | ⬜ |
| 2 | 无控制台黑框 | 同上 | 只出现 GUI 窗口（GUI 子系统） | ⬜ |
| 3 | 打开真实地图 | 文件 → 打开地图目录 → `schema\schema_v2\converted` | 255 站点 / 312 路径全部画出，取景正确 | ⬜ |
| 4 | 右键菜单 | 在地图上右键 | 菜单贴着指针弹出（验证 `contextMenuEvent` 在 Win 下 `globalPos` 正确） | ⬜ |
| 5 | Tab 连线 | 选中 2 个站点按 Tab | 新增一条直线路径，且可撤销 | ⬜ |
| 6 | 点云导入 + 自动出图 | 「导入点云」选 PCD（「导出图片」默认显示，`deployment.show_export_image=false` 可隐藏） | 画布显示透明背景点图（Z=0 地面、只画 0.10–0.40 m 高度带内的保留点），不再绘制该层点云；自动出图不生成 PNG/JSON；手动「导出点云」按画布范围导出 PNG（含该点图）；转换失败时回退点云并给状态提示 | ⬜ |
| 6a | 橡皮擦 | 地图组点「橡皮擦」（默认隐藏，`deployment.show_eraser=true` 才显示），选择小/中/大笔刷，按住左键在点图上拖动 | 点即时消失、松开后保留；Ctrl+Z 撤销上一笔；PCD/PNG/JSON 不变；切楼层/隐藏来源/无图时自动退出 | ⬜ |
| 6b | 保存后另存编辑点云图 | 橡皮擦编辑当前楼层后点「保存」/Ctrl+S | 保存成功后弹出「状态消息」弹窗并显示地图保存位置（例如「已保存地图压缩包：…」）；**随后**弹出 PNG 路径对话框；默认 exe 目录、`<地图目录名>_F<楼层>_edited.png`；可选任意路径；PNG 透明背景保留；取消或 PNG 失败不影响地图保存 | ⬜ |
| 6c | 导入路径默认 exe 目录 | 点「导入地图」或「导入点云」 | 文件/目录对话框每次从 `ant_ui.exe` 所在目录开始，不再沿用上次目录（车体文件浏览器仍从车体目录开始） | ⬜ |
| 6d | 另存为/切换文件来源也提示 | 橡皮擦编辑后按 Ctrl+Shift+S，或点「切换车体文件/切换本机文件」 | 地图另存/切换并显示状态后，同样弹编辑点云 PNG 对话框；取消/失败不影响地图；未编辑点云图时不弹 | ⬜ |
| 6e | PNG+JSON 点云图导入 | 「导入点云」选 `66.png` + `66.json`（或只选 PNG 自动同名 JSON；车体「导入 → 点云图…」同样） | 按 JSON 的 origin/resolution 精确显示点云图（示例 645×1033、0.05 m/px、12337 像素）；来源切「导入」、橡皮擦可用、保存后可再导入；PNG/JSON/PCD/地图 JSON 不改；缺 JSON/尺寸不符/全白或混选 PCD 时明确报错且不清理原图层 | ⬜ |
| 6f | 「导出点云」按画布范围、1 m 标准比例导出 | 打开含站点/路线/标签/点云的地图，并让画布显示车体（实时位姿/车体 PNG）；俯视（可 Alt 旋转）把可见范围调到约 10 m×5 m，点「导出点云」；在保存对话框选目录、确认默认文件名后保存。再用不同缩放回到同一范围重复导出；最后切换透视再导出。然后把 `deployment.export_pointcloud_include_vehicle` 改为 `true` 后重启再导出一次 | 俯视成图固定为 **800×400 px**（1 m = 80 px，与标尺主刻度目标间距一致），不随画布缩放/DPI/点云图原生分辨率变成 4K 或更高；保存后同一范围再导仍为 800×400。点击时记录的中心/旋转/比例不被后续视图变化影响（自动化 smoke 覆盖）。**导出图默认不出现车体**（PNG 图标/STL/中心红点均忽略，即使画布有车体），开启配置后才与画布一样显示车体；实时画布始终显示车体。旋转方向保留，范围外内容不进入、范围内留白保留；站点/路线/标签/点云按目标比例对齐清晰，不额外叠网格或标尺。默认名为 `png<本地年月日_时分秒>.png`（如 `png20261217_091208.png`），可在对话框改自定义名和目录，记住所选目录；缺后缀补 `.png`。只写 PNG，分块进度可取消，取消/失败/无 GL 时不留文件也不降分辨率；按钮/菜单中**没有**「导出点云栅格图」入口。透视保留当前投影与旧高清规则，不冒充 1 m 比例 | ⬜ |
| 6g | 地图/点云按钮文案由配置控制 | 修改 `ant_ui.json` 的 `deployment.button_import_map`、`button_export_map`、`button_import_pcd`、`button_export_pointcloud` 为自定义文案后重启 | 左侧「地图」分组四个按钮显示配置的文案；缺键/空串回退「导入地图 / 导出地图 / 导入点云 / 导出点云」；不改工具独立界面 | ⬜ |
| 6h | 点云图导入格式配置 | 使用默认随包 `ant_ui.json`（`deployment.pointcloud_image_import_format` 默认 `1`）重启；用「导入点云」（本机/车体）分别试 PCD/PLY、JSON、JPEG/BMP 等、普通 PNG+JSON、编辑另存 PNG、导出点云 PNG、`pcd转png` 的 PNG（含同目录残留同名旧 JSON）；多选混合一批；车体「导入 → 点云图…」；再把该键设为 `0` 重启后试 PCD 与 PNG+JSON | 默认 `1` 时仅 `pcd转png` 生成的 PNG（同时内嵌 `ant_ui.world_rect_m` 与 `ant_ui.point_cloud_colors`）可导入且按内嵌坐标落位（忽略同名旧 JSON）；其余全部中文报错、保留原图层，混合批整批不改画布；车体浏览器仅 `.png` 可选；设为 `0` 后恢复现有逻辑（PCD/PLY、光栅图+JSON）；缺键/非法配置值告警并回退 1 | ⬜ |
| 7 | 车体 STL（N1，显式 stl 模式） | 先把 `ant_ui.json` 的 `display.vehicle_display_mode` 改成 `stl` 后重启；「模型」选 `叉车01.STL` → 拖动「调整模型位置」；同时在感知控制台/三维场景检查车体模型与 base_link 原点 | 车体显示为三维模型并跟随调整；不显示方块+箭头；**STL 按叉臂轮组中点对齐 base_link**（`叉车01.STL` 的轮组中点约 `(0, 11.62) mm`，不再按整车包围盒中心居中；底面仍贴地）；车体中心（base_link 原点）始终有半透明红点（大小同 `display.vehicle_center_dot_size`），无位姿时不显示 | ⬜ |
| 7a | 车体 PNG 图片（默认） | 保持/恢复 `display.vehicle_display_mode` 为 `png`（默认；缺键也是 png）后重启 | 有位姿时车体显示为内置 `agv-6.png` 图片（叉子朝车头、随位姿旋转、长度按 `vehicle_image_length_m`）；不画方块+箭头与 STL；两叉臂黑色标记中点对齐 base_link，半透明红点在该中点、随位姿移动且不随缩放改变大小；把 `display.vehicle_center_dot_size` 改成 20 后重启红点变大、改成 0 后不显示（非法值只告警并回退 8）；把 `vehicle_image` 指向不存在的文件后重启：日志告警、回退 STL/方块+箭头且不崩溃 | ⬜ |
| 7b | 车体图标调整与实时信息 | 配置组「车体实时信息」；默认配置下检查顶栏；把 `deployment.show_vehicle_icon_adjust` 改为 `false` 后重启，再改为 `true` 后重启 | 默认及 `false` 时无「图标调整」按钮；`true` 时按钮紧邻「保存」右侧，旋转围绕锚点、方向以车头为基准，仅 PNG 图标变化、base_link 红点不动，重启恢复默认；「图标调整」面板内连续点击不收起；实时信息弹窗显示声光状态 8 个字段、读取中占位、错误/未登记/断线兜底，点击打开不再要求 `/current_pose` | ⬜ |
| 8 | 外部点云（N2） | 车体发 `op:"pointcloud"` 一帧 | 画布 1 s 内出现（「点云来源」按钮已隐藏，来源默认「自动」） | ⬜ |
| 9 | 高 DPI（N4） | 显示缩放调 150% 后重启 | 文字不糊、线宽正确、框选矩形与指针一致 | ⬜ |
| 10 | 跨屏 DPI 切换 | 窗口从 150% 屏拖到 100% 屏 | 画面自动重排，无错位/模糊 | ⬜ |
| 11 | 上下文丢失恢复 | 切换显卡驱动/远程桌面重连（或 `WIN+CTRL+SHIFT+B` 重启显卡） | 画面自动恢复，不崩、不黑屏 | ⬜ |
| 12 | 协议自检 | `ant_ui.exe --selftest` | 输出 `server received ... -> OK` | ⬜ |
| 13 | 车体联调 | `--connect 192.168.1.100:9100` → 车体文件 → 导入 → 地图 → 保存 | 只回写改动文件；状态栏提示「已写回车体」 | ⬜ |
| 14 | 断网补存（N4b） | 保存时拔网线 → 重插 | 提示「改动已暂存本地，重连后自动补传」；重连后自动写回且哈希一致 | ⬜ |
| 15 | 冲突保护 | 车体侧改 `nodes.json` 后本地再保存 | 提示「车体文件已被改动」，**不覆盖**车体内容 | ⬜ |
| 16 | 退出无崩溃 | 关闭窗口 | 正常退出，无 `QOpenGLVertexArrayObject::destroy()` 报错 | ⬜ |
| 17 | 话题自动发现（方案 3） | 不改 `bus.yaml`；车体 `rostopic pub /demo/test std_msgs/String "hi" -r 5` | 网关 1 个发现周期内订阅；软件按 `ant_ui.json` 的 `topics` 段过滤后收到（无该段则全收） | ⬜ |
| 18 | 前缀模式免维护 | `ant_ui.json` 的 `topics.mode` 改 `list` 并写 `/task/*`；随后新起 `/task/foo` | 不改任何配置即可收到 `/task/foo` | ⬜ |
| 19 | 网关侧限制 | `bus.yaml` 的 `discovery.deny_types` 加 `sensor_msgs/Image` 后发一帧图像 | 收不到图像帧；其余话题不受影响 | ⬜ |
| 20 | 车体路径帧 | 车体发 `content.mode:"file"`、`content.filepath:"/home/robot/work/MAPS/a.pcd"` | 日志出现"读取车体文件"；点云在画布出现；不读本机路径 | ⬜ |
| 21 | 路径越界 | 把同一帧路径改成 `fs_root` 之外 | WARN `sandbox-violation`，连接与现有点云不受影响 | ⬜ |
| 22 | 点云抽稀系数 | `ant_ui.json` 的 `display.pointcloud_decimation` 改为 2 后重启，导入 `10lou01.pcd` | 日志「共 69697 点 → 显示 34849 点」，画面明显更稀疏 | ⬜ |
| 23 | 导入点云居中 | 导入任意 PCD | 点云自动居中铺满画布，无需点「定位车体」 | ⬜ |
| 24 | 画布配色 | 默认白底 `#ffffff`；把 `ant_ui.json` 的 `display.canvas_background` 改 `"#2B2F33"`（再试 `"#101418"`）后重启 | 默认画布为白色 `#ffffff`；改配置后底色随之变化，无网格；点云/框选/文字在深底上清晰。另在「设置 → 主题 → 地图画布」保存配色，**不重启**也立即变色；只改启动页/网络/监听保存时画布同样刷新一次；当前无画布时状态栏提示「当前无画布…将在打开画布后生效」，不写“已生效” | ⬜ |
| 25 | 站点 ID 始终显示 | 打开 `samples/maps/load` 或真实地图；缩到全景、窗口缩到 560×340、按住鼠标拖动/平移地图，再把 `station_size` / `label_text_height` 改到很小或很大并重启 | 视口内每个当前楼层站点都有 ID；拖动地图时 ID 不消失；字号不小于 10 px，贴边不被截掉半截 | ⬜ |
| 25a | 站点标签库位名称开关与颜色 | 打开带 STOCK 绑定的真实地图（可参考 `D:/ui/ant_ui-win-x64-20261207/地图和点云/load`）；先按默认配置看画布，再把 `display.show_stock_label` 改为 `true` 后重启；把 `display.label_color` 改成其它值后重启；再在「设置 → 主题 → 地图画布 → 站点名颜色」改色保存 | 默认 `show_stock_label=false`：库位站点标签只显示 `站点ID`，库位框上方不显示库位名/编号；改 `true` 后库位站点标签为 `站点ID(库位名称)`、库位框上方显示库位名（旧行为），普通站点仍为 `ID`/`ID(名称)`；默认颜色 `#9f28a9`；设置保存后当前画布立即换色、重启保留；配置文件改色需重启生效 | ⬜ |
| 26 | 车体文件只读浏览 | 连接后打开「车体文件 → 查看文件…」 | 可进入 `load` 等子目录并看到名称/类型/大小/修改时间；JSON 文本可只读预览；没有写/删/改名按钮 | ⬜ |
| 27 | 从车体导入模型（stl 模式） | 先把 `display.vehicle_display_mode` 改为 `stl` 后重启；「车体文件 → 导入 → 模型…」首次打开应停在 `PARAM/`（车体 `fs_root` 覆盖 `~/work`）；车体目录里没有 `.stl` 时看底部提示；选择 `叉车01.STL` | 下载完成后车体显示为 STL；无位姿时提示位姿有效后显示；操作日志「已从车体导入模型…」+「已记住车体模型…」 | ⬜ |
| 28 | 从车体导入点云 | 「车体文件 → 导入 → 点云图…」选择 `.pcd`/`.ply` | 点云显示并自动取景；侧栏无「点云来源」按钮（来源默认「自动」） | ⬜ |
| 29 | 退出连接 | 菜单「车体文件 → 退出连接」 | 自动重连停止；状态栏为「未连接车体」 | ⬜ |
| 30 | 车体配置（车体路径） | 连接车体后打开「配置 → 车体配置」（车体 `bus.yaml` 配 / 不配 `signal_config` 各试一次） | 路径框显示车体路径：上报时为车体绝对路径，未上报时为 `~/work/workspace/config/sensor/...`，都不是笔记本路径；能加载并保存，保存后车体文件 mtime 变化且 `<fs_root>/backups/` 有备份，本机同名路径不被创建/修改；冲突时拒绝覆盖 | ⬜ |
| 31 | 车体配置（未连接） | 不连接车体，打开「配置 → 车体配置」 | 弹框提示先连接并列出 `~/work/workspace/config/sensor/...`；不出现 `%USERPROFILE%\work\workspace\...`，也不打开本机文件 | ⬜ |
| 32 | 高延迟现场配置 | 现场 ping 100–300 ms 时，把 `ant_ui.json` 的 `protocol.heartbeat`/`protocol.file` 改为高延迟参考值，重启 | 状态栏悬停显示心跳 12 s；连续 30 min 不出现“链路中断”；`link_check.ps1` 报告可附 | ⬜ |
| 33 | 链路统计显示 | 连接车体后看状态栏 | 出现 `RTT 平滑/最大 · 抖动`，数值随 pong 刷新；不显示丢包/网关丢 | ⬜ |
| 34 | 初始化位置（车体 ndt_init_pose.yaml） | 车体 `bus.yaml` 设 `fs_root: ~/work`；连接后「配置 → 初始化位置」→ 修改四元数 → 保存 → 重新打开 | 路径显示 `~/work/workspace/param/ndt_init_pose.yaml`（有 `fs_root` 时为绝对路径）；文件内容为 `position`/`orientation` 嵌套结构；重新打开回显一致；`<fs_root>/backups/` 有备份；断开后保存写本机 `$HOME/work/...` 并提示“本机” | ⬜ |
| 35 | 统一配置 ant_ui.json | 把 `ant_ui.json` 放程序目录，改 `protocol.mode`、`display.pointcloud_decimation`、`topics.mode=list` 后重启；再放一份旧 `protocol.json` | 启动日志三段都指向 `ant_ui.json`；三处改动分别生效；旧 `protocol.json` 被忽略，日志提示“检测到旧配置文件（已不再读取）” | ⬜ |
| 36 | Ctrl+S 回写车体 | 从车体导入地图并修改站点；焦点放在画布/编辑器内按 Ctrl+S | 与顶栏「保存」同一条链路：只回写改动文件，同步写入并落盘，车体端 mtime 变化；保存成功后出现「状态消息」弹窗显示车体保存位置（「已保存地图压缩包到车体：…」或「已保存到车体 …」），本机缓存也更新 | ⬜ |
| 37 | 切换车体文件（本机地图） | 打开本机 JSON v2 地图 → 连接车体 → 点顶栏「保存」左侧的「切换车体文件」→ 选车体目录 | 当前地图内容不变，目标目录六个 JSON 同步写入并落盘；按钮变为「切换本机文件」；之后改图保存只写该车体目录 | ⬜ |
| 38 | 连续保存/断开恢复 | 切到车体文件后连续改图保存；保存时拔网线 | 第二次保存不叠加窗口；断网时保存明确提示失败、改动进待回传队列；重连后自动补传，`<fs_root>/backups/` 有备份 | ⬜ |
| 39 | 另存为切车体目录 | 车体目录 A 已保存过地图；车体文件模式下 Ctrl+Shift+S → 选车体目录 B | 六个文件写入 B；旧目录 A 不变；之后普通保存只写 B；本机文件模式另存为仍写本机 | ⬜ |
| 40 | 切换地图不误传 | 车体地图改站点但未保存，直接用「导入地图」打开本机目录并选择「保存」 | 旧车体地图的改动先补传回车体，再切换到本机目录；本机目录之后保存不再写旧车体目录 | ⬜ |
| 41 | 切换本机文件（车体地图） | 从车体导入地图并改站点 → 点顶栏「保存」左侧的「切换本机文件」→ 选本机目录 | 旧车体改动同步补传；本机目录六文件写入；按钮变为「切换车体文件」；之后保存只写本机，车体不再变化 | ⬜ |
| 42 | 打开地图跟随来源 | 车体文件模式点「导入地图」/Ctrl+O；再切本机文件模式重复 | 车体模式弹车体文件浏览器并加载所选车体目录；本机模式弹本机目录对话框；页面来源与按钮文案同步 | ⬜ |
| 43 | 点云导入跟随来源/切换保留 | 车体模式「导入点云」选 `.pcd/.ply`；本机模式「导入点云」选本机文件；再切换文件来源 | 车体模式从车体下载并显示，本机模式选本机文件；切换来源后已导入点云保留、显示点数不变（侧栏无「点云来源」按钮，来源默认「自动」） | ⬜ |
| 44 | 默认车体文件 | 启动部署工具页（此前打开过本机地图） | 顶栏「保存」左侧显示「切换本机文件」，不自动加载上次本机目录 | ⬜ |
| 45 | 未连接连续切换 | 不连接车体，在顶栏「保存」左侧连续点「切换本机文件 / 切换车体文件」 | 每次点击都切换来源与文案；未连接时切车体只切模式、不选目录，按钮始终可点 | ⬜ |
| 46 | 保存返回即落盘 | 车体文件模式下改站点 → 点「保存」；立即查看车体目录文件 | `保存` 返回时车体目录 `nodes.json` 等已更新（同步写入并落盘），状态栏不再显示“正在写入车体” | ⬜ |
| 47 | 车体保存操作日志 | 保存/切换车体/另存到车体后查看「属性」页底部操作日志；再做一次无改动保存、断网保存 | 出现“保存车体文件”记录，含 `vehicle:/...` 与实际写入文件；无改动显示“无文件变化，未写入”；失败/冲突也有记录 | ⬜ |
| 48 | 新建地图切车体后保存 | Ctrl+N 新建地图 → 点顶栏「保存」左侧的「切换车体文件」并选目录 → 新增站点/改站点属性 → 保存 | 来源保持车体文件（按钮仍是「切换本机文件」，不自动切回本机）；第一次保存选本机工作目录后六个文件写入车体；再次保存直接写车体；工具「新建」或打开其他地图后才回到本机来源，旧车体目录不再被写 | ⬜ |
| 49 | 导入地图保留点云 | 先导入 PCD（任一来源），再从本机/车体导入地图；另试先切换文件来源再导入，以及重新打开另一张地图 | 地图加载完成后点云仍在画布上，显示点数不变；切换来源/打开地图都不清空；只有重新导入点云（替换）才改变显示，「点云来源」按钮已隐藏 | ⬜ |
| 50 | 车体模型记忆与恢复（stl 模式） | 第 27 条导入成功后关闭程序；确认 `%LOCALAPPDATA%\ANT\ANT UI\cache\vehicle-files\vehicle-*.stl` 存在，保持 `vehicle_display_mode=stl` 再启动并连接车体 | 启动日志「已恢复上次车体模型：叉车01.STL（车体：PARAM/叉车01.STL）」；车位姿有效后直接显示 STL（不再出现方块+箭头）；注册表 `HKCU\Software\ANT\ANT UI\vehicleModel\localPath` / `remotePath` 有值，`link/vehicleModelDir=PARAM` | ⬜ |
| 51 | 车体模型缓存被清理（stl 模式） | 删除第 50 条的缓存文件后重启（保持 `vehicle_display_mode=stl`） | 不弹模态框；操作日志 WARN「上次的车体模型本地缓存已不存在…请重新导入」；「导入 → 模型…」仍默认 `PARAM`。png 模式（默认）下启动不恢复模型、也不产生该告警 | ⬜ |
| 52 | 主窗口标题可配 | 改**程序目录（`ant_ui.exe` 同目录）**的 `ant_ui.json` 的 `display.window_title` 为任意文字后重启；再清空该值重启 | 系统标题栏与任务栏显示配置文字；清空/删除后回退「新 · 部署工具 v2.3.0」 | ✅（2026-11-26 重建版本地验证：自定义/空串/纯空白/非字符串/删键 5 种均通过） |
| 53 | 模块页禁用可配 | 改 `ant_ui.json` 的 `display.pages.calibration.visible` / `tool2.visible` 为 `false`（其余页保持启用）后重启 | 只剩「部署工具」「工具1」「感知控制台」三个页签；「窗口」菜单不含标定工具/工具2；标定/工具2 页面对象未创建、`/calib/`、`/tool2/` 的 UI 投递在 dispatcher 计入 `gated` 并丢弃（工具1 调试台仍能看到原始帧）；地图编辑不受影响 | ⬜ |
| 54 | 模块页签命名可配 | 改 `display.pages.deployment.title` / `tool1.title` 为任意文字后重启 | 页签与「窗口」菜单显示新名称；部署工具页状态栏仍为 `版本号：v2.3.0`；`/calib/`、`/tool1/` 路由不变 | ⬜ |
| 55 | 全部模块页禁用兜底 | `display.pages` 的 5 个 key（`deployment`/`calibration`/`tool1`/`tool2`/`perception`）都设 `"visible": false` 后重启 | 仍显示并完整启用部署工具页；启动日志出现“5 个模块页都被禁用，强制启用…”告警 | ⬜ |
| 56 | 页签配置非法值 | `tool1.visible` 写 `"maybe"`、`title` 写数字后重启 | 启动不失败；tool1 回退默认启用/默认名；日志有对应字段告警 | ⬜ |
| 57 | 工具1 禁用不占调试性能 | 设 `display.pages.tool1.visible=false`（其余页启用）后重启，设 `ANT_UI_TRACE_UI=1`，再用脚本向本机监听端口发若干帧 | 无工具1 页签；`[pipeline]` 的 `dbgPending` 为 0、`gated` 随禁用页帧量增长，禁用前后内存/CPU 不随帧量增长；重新设为 true 后调试台恢复收帧 | ⬜ |
| 58 | 部署工具禁用后功能停止 | 设 `display.pages.deployment.visible=false`，`tool1.visible=true` 后重启；试「车体文件 → 导入」与 `--open-map` | 只有工具1 页签；无地图编辑器、无点云/位姿处理、无编辑器自动启动；「导入」菜单禁用；`--open-map` 仍打开只读地图窗口；`/current_pose` 不进入 UI，`/signal_controller/active_code` 照常更新实时状态数据但不显示底部状态消息条 | ⬜ |
| 58a | 感知控制台页显隐/命名可配 | 改 `ant_ui.json` 的 `display.pages.perception.visible` 为 `false` 后重启，再改回 `true` 重启；另改 `display.pages.perception.title` 验证页签改名 | `false` 时无「感知控制台」页签、也不入「窗口」菜单，`PerceptionPage`/控制器/场景/定时器不创建，`op=subscribe` 控制帧不转发、通道 3 感知点云不解析；改回 `true` 后页签恢复并正常握手；`title` 只改显示名，页面身份与功能不变 | ⬜ |
| 59 | 连接后自动加载默认文件 | 车体 `bus.yaml` 的 `fs_root` 覆盖 `~/work`（或保持默认 `~/work/MAPS`），`MAPS/load` 放 JSON v2 地图、`pointcloud_map` 放至少一个 `.pcd`；重启 ant_ui 并用 `--connect` 连接 | 部署工具页自动出现车体 `MAPS/load` 地图（默认 `fs_root=~/work/MAPS` 时为 `load`）和 `pointcloud_map` 第一个 PCD；「点云来源」按钮不出现（默认保持「自动」）；操作日志有「已自动加载车体文件…」/「自动加载车体文件未完成…」；连接车体期间的位置初始化、自动加载进度与结果等底部状态消息条全部隐藏，不弹模态框或状态消息条。先打开本机地图或先导入本机点云再连接时不覆盖；把两个目录改名后重启连接只在操作日志提示「未找到…」 | ⬜ |
| 60 | 点云来源按钮隐藏 | 打开部署工具页 → 顶栏「视图」 | 左侧栏只有「楼层 / 避障范围显示 / 快速添加站点」，无「点云来源」按钮；导入点云仍正常显示（来源默认「自动」） | ⬜ |
| 61 | 通用弹窗（设置） | 菜单「设置」；打开后点遮罩、拖标题栏、拖右下角、按 Esc/关闭/取消 | 无原生标题栏，背景变暗、卡片居中；标题/副标题/关闭按钮/底部按钮完整；点遮罩不关闭；标题栏可拖动、右下角可缩放；Esc/关闭/取消都能退出 | ⬜ |
| 62 | 设置主题字体/字号（保存即应用） | 菜单「设置 → 主题 → 界面字体」：选一个已安装字体、字号改 16，点「保存」；不重启直接观察列表/表格/日志与设置窗口；查看程序实际使用的 `ant_ui.json`；再改回「跟随系统 / 保持默认」保存；最后重启对比 | 保存后当前界面文字**立即**使用新字体字号（无需重启），不出现「界面字体已生效」状态消息弹窗；只改字体时画布也刷新一次；地图画布与标尺文字不变；`display.font_family` / `display.font_size` 更新，注释、其他 display 键和 protocol/teleop/topics 段原样保留；未改字体时保存其他设置不会改写 `ant_ui.json`；改回默认后界面文字立即恢复原层级；重启后配置仍生效；只读配置保存时弹错误、字体不变且原文件不被破坏 | ⬜ |
| 62 | 通用弹窗（初始化位置/车体文件浏览器） | 打开「配置 → 初始化位置」与「车体文件 → 查看文件…」；分别在读写进行中按 Esc/点关闭/点遮罩 | 两个窗口都是卡片式；读写期间关闭按钮禁用，Esc/遮罩不能退出；完成后 Esc/关闭正常；车体文件浏览器内的只读预览也是卡片式，点遮罩可关闭 | ⬜ |
| 63 | 通用弹窗（地图视图） | `--open-map` 或只读地图入口打开地图视图；缩放窗口、切换楼层/视角、适应视图 | 卡片标题/底部按钮正常，无原生标题栏；GL 地图正常绘制、缩放不黑屏；窗口右下角可缩放；关闭/Esc 正常 | ⬜ |
| 64 | 点云颜色可配（配置文件 + 保存即应用） | 先在 `ant_ui.json` 的 `display.pointcloud_color*` 写单色红 / 渐变两色并重启，导入 PCD；再打开「设置 → 主题 → 点云」确认显示当前生效色；分别改单色红、高度渐变、跟随画布保存；最后只改网络页保存一次 | 配置文件颜色在启动后生效（栅格点图同色，渐变用高处色）；设置窗口显示的是当前生效色；改动点云颜色后画布点云**立即**换色，不出现「点云颜色已生效」状态消息弹窗；**只改其它设置、不动点云颜色时保存不写 `param/pointcloud_color*`**（继续跟随配置文件）；改动颜色时写本机覆盖键（显式改回默认 #55aaff 也写单色覆盖键，画布显示 #55aaff）；无画布时提示改为「当前无画布…将在打开画布后生效」；重启后本机覆盖值优先 | ⬜ |
| 65 | 启动位姿来自 ndt_init_pose.yaml | 车体 `bus.yaml` 设 `fs_root: ~/work`；`~/work/workspace/param/ndt_init_pose.yaml` 写入非零位姿（如 x=9、y=2、单位四元数）；车体**不发布** `/current_pose`；`--connect` 启动 ant_ui（默认 png 模式；也可再验证 `stl` 模式） | 车体图标（PNG 图片或 stl 模型）出现在文件位姿并按车体取景，不显示状态消息条或状态栏提示「车体位置已按…」，操作日志有来源路径；**此时调试台里没有 `/current_pose` 帧、部署页「车体实时信息」显示声光实时状态（不因无位姿而拒绝打开）、「在车辆当前位置添加站点」提示未收到 `/current_pose`（文件值不得冒充话题数据）**；随后车体发布 `/current_pose`，画布车体移到实时位姿，调试台/实时信息与之一致；把文件改成损坏 YAML 后重启：只写操作日志、不弹窗、不产生位姿；未连接车体时读本机 `$HOME/work/...`，没有该文件时静默且不影响原有启动流程 | ⬜ |
| 66 | 感知配置模板读车体 | 车体 `bus.yaml` 配 `perception_config`（默认 `~/work/workspace/config/perception/runtime.yaml`）后重启网关；连接 ant_ui，打开「修改路线」或「批量修改路径属性」；再在车体上追加一个 `profile_id` 后切走/切回部署工具页；最后删除该文件 | 下拉候选来自车体 runtime.yaml（不是笔记本 `$HOME/work/...`；默认 `fs_root=~/work/MAPS` 也可读）；pong 上报路径优先于 `ant_ui.json` 的 `deployment.perception_profile_vehicle_path`；追加 profile 后切回页面能刷新；删除文件后不弹窗、操作日志说明并按 `default` 显示，地图中已有 `perception.name` 保留；断开连接后回退 `ant_ui.json` 的 `deployment.perception_profile_local_path`（未配则 `$HOME/work/...`） | ⬜ |
| 67 | 全局菜单栏可配显隐 | 改 `ant_ui.json` 的 `display.menus`：先隐藏 `window`、`log`，再打开 `export`、`run`，重启；最后把 9 项全设 `false` 重启 | 菜单栏只剩配置为 true 的项；`export`/`run` 出现且可点；隐藏项对应的 action 仍存在（快捷键/程序内触发不受影响）；9 项全 false 时菜单栏整体消失、不残留空条；非法 `visible` 值只告警并保留默认 | ⬜ |
| 68 | 保存先选车体/本机（需求 1） | 打开任意地图，点顶栏「保存」；再在站点属性页按 Ctrl+S | 每次都先弹「保存地图压缩包 / 车体文件 / 本机文件 / 取消」；取消后保持未保存且无保存成功弹窗；选本机写一个 zip 并弹出「状态消息」显示实际保存路径；选车体未连接只弹连接提示、不写盘 | ⬜ |
| 69 | 点云 10–40 cm 高度带（需求 2） | 导入含 z=0 地面、z=0.2 障碍、z=0.5 高点的 PCD | 画布透明点图只显示 z=0.2 障碍；0.5 高点不出现；无带内点时回退原始点云并提示「点云图生成失败」 | ⬜ |
| 70 | 定位车体（需求 3） | 在未连接车体时点击顶栏「定位车体」；再连接车体分别验证有位姿/无位姿时点击 | 按钮为「定位车体」；**未连接时只弹「未连接车体」连接提示窗（可填 IP/端口连接）并写状态，相机不动、不回退地图取景**；已连接后有位姿时以车体为中心，无位姿时以当前楼层地图取景；左侧「地图」分组不再有该按钮 | ⬜ |
| 71 | 橡皮擦默认隐藏（需求 4） | 默认配置打开地图分组 | 不显示「橡皮擦」；把 `deployment.show_eraser` 设 true 重启后显示，功能正常 | ⬜ |
| 72 | 导出图片默认显示（需求 4） | 默认配置打开地图分组 | 显示「导出点云」；点击先锁定画布范围再进入保存对话框（不再弹菜单、无点云栅格图入口）；把 `deployment.show_export_image` 设 false 重启后隐藏，功能代码保留 | ⬜ |
| 73 | 控制时自动打开快速添加站点（需求 6） | 进入控制车辆，观察视图侧栏 | 「快速添加站点」自动勾选、P 可用；退出控制恢复进入前状态 | ⬜ |
| 74 | 未连接状态栏红色（需求 7） | 未连接启动 / 主动退出连接 | 右下角「未连接车体」为红色加粗，不再灰色 | ⬜ |
| 75 | 状态消息弹窗仅保留保存成功位置提示 | 触发导入点云、点云图显示/生成、导入地图压缩包、连接、导出、设置保存、保存失败/取消等；再执行本机保存、车体保存或另存为（含带编辑点云图的保存），连续保存多次；拖动左右分栏/切换模块页 | 导入、点云图、地图路径、连接、导出、设置保存（无位置）、失败/取消等全程不出现「状态消息」弹窗；保存/另存成功只出现「状态消息」弹窗，正文包含实际保存位置（如「已保存地图压缩包：`<路径>`」「已保存地图压缩包到车体：`<路径>`」「已另存到车体：`<目标>`（已写入）」「已另存编辑点云图：`<路径>`」）；非模态且须点「确定」关闭、连续消息按 FIFO 排队不重复；显式「未连接车体」提示窗、保存失败告警与 PNG 路径对话框照常 | ⬜ |
| 76 | Esc 紧急断开（需求 9） | 连上车体进入控制，按住 W 后按 Esc | 立即停发并断开；最后发出 mode=0 零帧；状态栏变红「未连接车体」；不自动弹未连接提示；WASD/1–5 不再发点动帧；重连后再断开恢复提示 | ⬜ |
| 77 | 底部瞬态状态消息条统一隐藏 | 进入/退出控制、编辑/保存控制设置，并令 `/signal_controller/active_code` 发布 `C2400001` | 底部不显示「控制车辆…」「失去控制…」「设置已保存…」及车体活动错误码等任何 `AntMessage` 状态消息条，也不写入底部状态栏；操作日志、右下角常驻链路状态和失败/确认告警框不受影响 | ⬜ |
| 78 | 路线属性为选中路线的只读属性文本（需求修订） | 打开地图 → 选中带路线的站点 → 切「路线」页 → 选中一条路线，向下滚动「路线属性」 | 仅有一个文本视图，按字段顺序连续逐行列出该路线已设置的属性（ID/名称/起点/终点/边类型/最大速度/方向/允许旋转/允许车辆/最大加速度/最大减速度/最大负载/避障/感知配置/禁用传感器/曲线采样间距等）；不显示模块标题、不插入空行，每行之间额外空出 0.3 倍行距（自动换行后的行同样生效）；一级字段顶格；同一字段子项 1–2 项同行用「、」连接，3 项及以上才逐项缩进分行（行首空两个全角字符）；避障四向距离归属「启用避障」子项；边类型只显示中文名；未设置或空值字段不显示；无「编辑 / 保存」按钮、无内嵌表单；窄面板无横向滚动条；切换路线内容即时更新；修改仍通过「路线操作 → 修改路线属性」对话框 | ⬜ |

### 4.1 无法在 Linux 上自动化的部分

| 项 | 原因 | 替代手段 |
|---|---|---|
| 真实帧率 | 桌面合成器/垂直同步影响 | `ANT_UI_TRACE_RENDER=1` 看 `paint` 纯绘制耗时（Linux 已测：约 16 ms） |
| 跨屏 DPI | 需要多显示器 | 单屏 `QT_SCALE_FACTOR=1.5` 可覆盖"文字/线宽/框选"三项 |
| 上下文丢失 | 驱动级事件 | 代码路径已就绪（见 README「上下文丢失」），需真机确认 |

---

## 5. 常见问题

| 现象 | 原因 | 处理 |
|---|---|---|
| `could not load the Qt platform plugin "windows"` | `platforms\qwindows.dll` 没解压出来，或目录结构被压平 | 保持 `platforms\` 子目录名不变 |
| 双击闪退、无任何窗口 | 缺 DLL 或 OpenGL 初始化失败 | 命令行跑 `ant_ui.exe --selftest`；再看 Windows 事件查看器 |
| 报缺 `libstdc++-6.dll` / `libgcc_s_seh-1.dll` | 只拷了 `Qt5*.dll`；这两个是 **Qt DLL 的依赖** | 用发布包（已含）；自己部署时加 `windeployqt --compiler-runtime` |
| `install_ant_ui.ps1` 报 `意外的标记` / `UnexpectedToken` | 脚本被存成 UTF-8 无 BOM（中文乱码导致解析失败） | 用发布包里的原始脚本（已带 BOM），或改用 `install_ant_ui.bat` |
| 自检「没输出就直接过了」 | `ant_ui.exe` 是 GUI 子系统，cmd 默认不等待 | 安装脚本已用 `start "" /wait`；手动执行时也要加 `/wait`（PowerShell 用 `Start-Process -Wait`） |
| 画面全黑但有界面 | 驱动没有 OpenGL 3.3 | 更新显卡驱动；或设 `ANT_UI_DISABLE_GL=1` 先用 2D 降级模式 |
| 中文显示为方块 | 系统缺字体 | 安装「微软雅黑」或任意中文字体 |
| 连接车体超时 | 防火墙拦 9100 | 车体侧放行 TCP 9100；确认 `bus.yaml` 的 `fs_root` 已配 |
| 初始化位置保存报 `sandbox-violation` | `ndt_init_pose.yaml` 在 `fs_root` 之外（默认 `~/work/MAPS`） | 车体 `bus.yaml` 设 `fs_root: ~/work`；地图相对路径相应改为 `MAPS/load`，详见 [init-pose-file.md](init-pose-file.md) |
| 「导入 → 模型…」里看不到 `PARAM/` 或 `.stl` | 车体模型在 `~/work/PARAM`，而车体 `bus.yaml` 的 `fs_root` 仍是默认 `~/work/MAPS`，文件服务沙箱只到 `MAPS` | 把 `fs_root` 改为 `~/work` 后重启网关；浏览器会回退到根目录并提示“车体模型通常在 PARAM/ 下” |
| 重启后没有车体模型（方块+箭头） | 上次导入的本地缓存被清理/换机器，或从未导入过 | 看操作日志：有「缓存已不存在」提示就重新「车体文件 → 导入 → 模型…」；缓存目录 `%LOCALAPPDATA%\ANT\ANT UI\cache\vehicle-files\` |
| 「车体配置」提示“读取车体配置失败”/`not-found` | 网关没上报 `signal_config`，客户端按 `workspace/config/sensor/...`（`fs_root` 相对）读取，而 `fs_root` 没覆盖 `~/work` | 车体 `bus.yaml` 配 `signal_config`（推荐），或把 `fs_root` 改为 `~/work` 后重启网关；详见 [安装编译使用-Ubuntu笔记本.md](安装编译使用-Ubuntu笔记本.md) §7.5 |
| ping 车体平均 100–300 ms、偶发 600 ms 尖峰 | Wi‑Fi 客户端省电 + 2.4GHz AP 中继；不是带宽 | 先插电；电池无线节能改最高性能、MIMO SMPS 关；优先 5GHz/有线；见 [high-latency-runbook.md](high-latency-runbook.md) |
| 9100 拒绝连接 / 连接超时 | 网关未启动、端口被占或防火墙（含 `fs_root` 目录不存在导致网关起不来） | 车体 `ss -lntp \| grep 9100`、`roslaunch windows_bus_gateway windows_bus_gateway.launch`（或 `tools/windows_bus_gateway_ctl.sh start`）、放行 9100 |
| 状态栏 RTT 后只有“抖动” | 丢包/网关丢改为不占状态栏 | 两项仍在控制台每 30 个 pong 的「链路统计」里：丢=未应答 ping/已发 ping；网关丢=`pong.dropped` |
| 改了 `ant_ui.json` 不生效 | 现场可能还残留旧 `protocol.json`/`display.json`/`topics.json`，容易误改；或改动的是别的目录的文件 | 旧文件已不再读取（启动日志会提示删除）；确认改的是程序目录/当前目录/用户配置目录的 `ant_ui.json`，或用 `--config <文件>` 指定 |

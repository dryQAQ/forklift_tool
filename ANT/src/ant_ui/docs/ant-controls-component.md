# Ant 风格基础控件（按钮 / 输入框 / 数字框 / 下拉框）：本地集成与依赖管理

> 适用代码：全局设置窗口「设置」中的按钮、单行输入框、数字框、下拉框。
> 依据：参考工程 QtAntWidgets 的 `AntButton` / `AntBaseInput` /
> `AntBaseDoubleSpinBox` / `AntComboBox`（仅开发期对照，不进入本仓构建输入）。
> 本文说明本地文件、与参考实现的差异、依赖方向、范围与升级方式。

## 1. 结论

- 本地控件的**源码、绘制逻辑、测试全部在本仓**，构建与运行不读取仓库外的参考工程；
- `CMakeLists.txt`、`ant_ui.pro` 只引用本仓相对路径；
- 不引入参考工程的 `DesignSystem` / `StyleSheet` / `MaskWidget` /
  `TransparentMask` / `Ripple` / `AntCompatQt` / `PopupViewController` / QtSvg；
  颜色与尺寸常量集中在 `include/ant_ui/ui/ant_style.h`（浅色单主题，不是第二套主题系统）；
- 不复制参考工程的 SVG 资源：数字框箭头、下拉框箭头与弹层阴影都由 QPainter / QIcon 生成，
  `ant_ui.qrc` 与 `resources/icons/NOTICE.md` 不新增条目；
- 当前接入范围：设置窗口、快捷键一览/操作日志/区域站点等浅色 AntDialog，以及使用
  AntInput/AntComboBox/AntToggleButton 的区域站点窗口；部署工具页深色框架未改。

## 2. 本地文件清单

| 文件 | 职责 |
|---|---|
| [include/ant_ui/ui/ant_style.h](../include/ant_ui/ui/ant_style.h) | 浅色 Ant 调色板（主色/文字/边框/禁用）与控件高度、圆角常量；仅常量与内联函数 |
| [include/ant_ui/ui/ant_button.h](../include/ant_ui/ui/ant_button.h)<br>[src/ui/ant_button.cpp](../src/ui/ant_button.cpp) | `AntButton`：Primary/Secondary 两态、圆角填充、悬停/按下/禁用/聚焦、按下点波纹动画、图标+文字、按字体计算 sizeHint |
| [include/ant_ui/ui/ant_base_input.h](../include/ant_ui/ui/ant_base_input.h)<br>[src/ui/ant_base_input.cpp](../src/ui/ant_base_input.cpp) | `AntBaseInput` + 私有 `AntBaseInputStyle`（QProxyStyle）：圆角面板、悬停/聚焦边框、聚焦内发光、内容内边距 |
| [include/ant_ui/ui/ant_base_double_spin_box.h](../include/ant_ui/ui/ant_base_double_spin_box.h)<br>[src/ui/ant_base_double_spin_box.cpp](../src/ui/ant_base_double_spin_box.cpp) | `AntBaseDoubleSpinBox`：属性选择器 QSS 圆角边框、NoButtons、两个自绘箭头按钮的悬停滑入动画、整数模式（`setDecimals(0)`） |
| [include/ant_ui/ui/ant_combo_box.h](../include/ant_ui/ui/ant_combo_box.h)<br>[src/ui/ant_combo_box.cpp](../src/ui/ant_combo_box.cpp) | `AntComboBox`：`QComboBox` 子类；字段自绘圆角描边/箭头/禁用态，内置 `Qt::Popup` 弹层（阴影白卡、36px 行、悬停/选中、滚动、上下翻转、键盘选择） |
| [include/ant_ui/ui/ant_dialog.h](../include/ant_ui/ui/ant_dialog.h)<br>[src/ui/ant_dialog.cpp](../src/ui/ant_dialog.cpp) | 新增 `addFooterButton(QWidget*)`：把宿主自建按钮加入底部操作区并显示 footer，不套用 `addActionButton()` 的 QSS |
| [include/ant_ui/ui/settings_dialog.h](../include/ant_ui/ui/settings_dialog.h)<br>[src/ui/settings_dialog.cpp](../src/ui/settings_dialog.cpp) | 设置窗口接入：底部保存/取消、网络页刷新/连接/断开、主题页 4 个颜色按钮、IP/监听地址输入框、端口/字号数字框、4 个下拉框；移除会被自绘控件覆盖的 QLineEdit/QSpinBox/QPushButton/QComboBox QSS 规则 |
| [include/ant_ui/ui/ant_input.h](../include/ant_ui/ui/ant_input.h)<br>[src/ui/ant_input.cpp](../src/ui/ant_input.cpp) | `AntInput`：在 `AntBaseInput` 左侧内嵌放大镜 `QToolButton`，文本左边距自动避让；点击按钮/回车发 `searchTriggered()`，有文本时 Esc 清空；图标注运行时 QPainter 绘制（灰/主色/禁用三态），无图片资源与 QtSvg 依赖 |
| [include/ant_ui/ui/ant_toggle_button.h](../include/ant_ui/ui/ant_toggle_button.h)<br>[src/ui/ant_toggle_button.cpp](../src/ui/ant_toggle_button.cpp) | `AntToggleButton`：继承 `QAbstractButton` 的 Ant 风格开关；主色/灰色滑轨、白色滑块、160ms 位置缓动、悬停/焦点/禁用态，尺寸随应用字体 |
| [include/ant_ui/ui/zone_station_dialog.h](../include/ant_ui/ui/zone_station_dialog.h)<br>[src/ui/zone_station_dialog.cpp](../src/ui/zone_station_dialog.cpp) | `ZoneStationDialog`：非模态区域站点窗口（搜索/区域类型与子类型筛选/四列列表/高亮开关）；列表行代理与细滚动条参考 `AntBaseListView`、`AntScrollArea` 的本地化绘制 |
| [test/qmake/settings_dialog_smoke.cpp](../test/qmake/settings_dialog_smoke.cpp)<br>[test/qmake/settings_dialog_smoke.pro](../test/qmake/settings_dialog_smoke.pro) | 冒烟断言控件类型/变体/整数模式/下拉弹层（含长列表高度封顶与滚动），并输出含聚焦态、数字框悬停态、下拉展开态的截图 |
| [test/qmake/zone_station_dialog_smoke.cpp](../test/qmake/zone_station_dialog_smoke.cpp)<br>[test/qmake/zone_station_dialog_smoke.pro](../test/qmake/zone_station_dialog_smoke.pro) | 区域站点窗口冒烟：四列内容、搜索/类型/子类型/组合筛选、高亮切片去重、开关与空态、关闭停闪/重开复位；可输出窗口截图 |
| `ant_ui.pro` / `CMakeLists.txt` | 显式源清单（主目标） |

调用链（只向下依赖）：

```
ui::SettingsDialog
  ├─ ui::AntButton
  ├─ ui::AntBaseInput
  ├─ ui::AntBaseDoubleSpinBox
  └─ ui::AntComboBox
       └─ ui::antstyle（ant_style.h）

ui::AntDialog::addFooterButton(QWidget*)
  └─ 由 SettingsDialog 传入 AntButton

ui::ShortcutOverviewDialog
  ├─ ui::AntInput（继承 AntBaseInput，内嵌放大镜按钮）
  ├─ ui::AntComboBox（分组过滤）
  └─ ui::AntButton（关闭）

ui::ZoneStationDialog
  ├─ ui::AntInput（搜索）
  ├─ ui::AntComboBox ×2（区域类型 / 子类型筛选）
  ├─ ui::AntToggleButton（高亮显示开关）
  ├─ ui::AntButton（重置筛选 / 关闭）
  └─ QListView + 自绘行代理（参考 AntBaseListView）/ 细滚动条（参考 AntScrollArea）
```

`ui/ant_*` 不 include `tool/`、不 include 工具源码，也不依赖协议/存储层。

## 3. 与参考组件的对照

| 参考组件/能力 | 本地落点 | 本地化改动 |
|---|---|---|
| `AntButton.h/.cpp` | `ui/ant_button.{h,cpp}` | 去掉 DesignSystem（颜色取 `ant_style.h`）、QSvgRenderer（图标改为 QIcon 通用绘制）、独立 `Ripple` 类（内建为按钮属性动画）；**新增 Secondary 态**（参考只有蓝色主按钮）；去掉固定 `textSize` 参数，字号跟随应用字体；波纹裁剪在按钮圆角内，不再依赖 8px 外边距 |
| `AntBaseInput.h/.cpp` | `ui/ant_base_input.{h,cpp}` | 去掉 DesignSystem；样式从「objectName==AntBaseInput」改为**绑定控件指针**，业务 objectName 可自由设置；保留 QLineEdit 默认右键菜单（参考禁用了）；聚焦光晕由外扩改为向内绘制，适配紧凑表单高度 |
| `AntBaseDoubleSpinBox.h/.cpp` | `ui/ant_base_double_spin_box.{h,cpp}` | 去掉 DesignSystem/StyleSheet/SVG 箭头资源；边框改为控件自身 QSS + 属性选择器 `[antSpinStyle="true"]`，避免占用调用方 objectName；箭头用 QPainter 画折线；保留 NoButtons、悬停滑入、`stepBy` 去选中；不写死 10.5pt 字号 |
| `AntComboBox.h/.cpp` | `ui/ant_combo_box.{h,cpp}` | 参考实现是 `QWidget` + `PopupViewController` + `TransparentMask` + QtSvg；本地改为 **`QComboBox` 子类**，保留 `addItem/findData/currentData/currentIndexChanged/activated` 等 API。去掉 DesignSystem/MaskWidget/TransparentMask/PopupViewController/QtSvg；弹层改为内置 `Qt::Popup` + `QListView`，阴影和箭头用 QPainter；只支持扁平单选（无二级子项）；字段/弹层尺寸随应用字体，不写死 11pt；弹层只做 120ms 淡入，不做参考组件的缩放动画 |
| `AntInput.h/.cpp` | `ui/ant_input.{h,cpp}` | 参考实现继承 `AntBaseInput` + 左侧 `QToolButton` + `PopupViewController` 候选弹层 + `DesignSystem`/`TransparentMask` 遮罩 + QtSvg 的 `search.svg`；本地保留“输入框内嵌放大镜按钮 + 文本避让”的交互，**去掉候选弹层与全局遮罩**（一键过滤由调用方实现），图标改 QPainter 自绘（常态/悬停/按下/禁用），增加 `searchTriggered()` 与 Esc 清空语义 |
| `AntToggleButton.h/.cpp` | `ui/ant_toggle_button.{h,cpp}` | 参考实现是自绘 `QWidget` + 两条 QPropertyAnimation；本地改为 `QAbstractButton` 子类（自带 checked/toggled、键盘与禁用语义），去掉 DesignSystem、固定 11pt 与 ON/OFF 内嵌文字，颜色取 `ant_style.h`、尺寸随应用字体；关闭/开启只动画滑块位置 |
| `AntScrollArea` / `AntBaseListView` | `ui/zone_station_dialog.cpp` 内的列表视图/行代理 | 不引入独立的 DesignSystem 控件；按参考外观本地化：白底圆角卡片、半透明主色选中行/浅灰悬停行、圆角滚动条、列内容与分隔线自绘；表头固定并在右侧预留 8px 滚动条槽，滚动条本体直接套 QSS 以去掉 Windows 原生上下箭头 |
| `Ripple` / `MaskWidget` / `TransparentMask` / `AntCompatQt` | 不引入 | 波纹动画内建在 AntButton；Qt5 直接使用 `QEvent*` 的 enterEvent；下拉弹层用 `Qt::Popup` 自带的外部点击关闭，不复制遮罩/主题基础设施 |
| DesignSystem 浅色主题色 | `ant_style.h` | 主色 `#1677FF`、悬停 `#4096FF`、按下 `#0958D9`、边框 `#D9D9D9`、禁用 `#F5F5F5`/`#BFBFBF` 等；输入框改为白底描边（参考实现是灰底），与同表单的白底描边数字框统一 |

**没有复制**参考工程的资源目录、`AntResources.qrc`、DesignSystem、StyleSheet 整包或
未使用的控件；避免形成与现有 `ui/` 平行的第二套基础设施。

## 4. 使用约定

- 只用在本仓 `ui/` 模块；不要在 `tool/`、`view/` 中直接 new，页面级使用放在 UI 层。
- 控件对象名（`settingsSaveButton` 等）保持业务/测试语义；各控件的内部绘制都
  不依赖 objectName。
- 数字框用于整数时：`setDecimals(0)` + `setSingleStep(1)` + 读取时 `qRound(value())`。
- 按钮语义：主操作用 `AntButton::Variant::Primary`，取消/刷新/连接设置类用
  `Secondary`；图标按钮先 `setIcon()`、再 `setIconSize()`，`sizeHint()` 会包含图标宽度。
- 下拉框用 `AntComboBox`：`addItem(text, data)`、`findData()`、`currentData()`、
  `currentIndexChanged` / `activated` 与 `QComboBox` 一致；设置页 4 个下拉框分别保留
  `settingsStartPage` / `settingsFontFamily` / `settingsCanvasMode` /
  `settingsPointColorMode` 对象名。弹层内部对象名为 `antComboBoxPopup` /
  `antComboBoxPopupList`，仅供冒烟定位。只支持扁平单选列表。
- 设置窗口的 QSS **不要再给 QLineEdit / QSpinBox / QPushButton / QComboBox 设背景和边框**：
  自绘控件会覆盖 QSS 面板，残留规则只会让尺寸/颜色不可预期。
- 需要“输入框 + 搜索按钮”时用 `AntInput`：`textChanged` 做即时过滤，`searchTriggered()`
  处理“点放大镜/回车”的显式搜索；放大镜按钮对象名 `antInputSearchButton`，
  输入框仍由调用方设置业务 objectName（快捷键一览窗口用 `shortcutSearchInput`）。
  有文本时 Esc 只清空输入，不关窗；无文本时 Esc 冒泡给 `QDialog` 关窗。
- 设置窗口底部按钮用 `AntDialog::addFooterButton()` 加入，不要再用
  `addActionButton()`（后者会套一层 QSS）。
- 需要开关时用 `AntToggleButton`：调用方设置业务 objectName（如 `zoneHighlightToggle`）与
  `setAccessibleName()`，打开/关闭分别对应 checked；可 `setAnimationEnabled(false)` 便于截图冒烟。
- 区域站点窗口用 `ZoneStationDialog::setStations()` 注入当前楼层数据，`highlightChanged`
  只上报“当前搜索/筛选结果去重后的站点 ID 集合”，画布层如何画由宿主决定；窗口隐藏时
  必发 `enabled=false`，宿主必须停表并清空 Highlight 层。

## 5. 构建与冒烟

按仓库的 shadow build 约定在**仓库外**目录编译，避免把 `moc_*/Makefile/*.o` 留在源码树：

```powershell
$build = Join-Path $env:TEMP 'ant-ui-settings-smoke'
mkdir $build; cd $build
qmake <仓库>\src\ant_ui\test\qmake\settings_dialog_smoke.pro CONFIG+=release
mingw32-make -f Makefile.Release
set QT_QPA_PLATFORM=offscreen   # 仅无显示器/无人值守时；外观核对请用 Windows 平台
release\settings_dialog_smoke.exe 网络页.png 网卡页.png 主题页.png 基础页.png overlay.png 悬停态.png 下拉弹层.png
```

期望输出 `settings_dialog_smoke: OK`，退出码 0；截图用于人工核对 Ant 按钮/输入框/
数字框/下拉框的常态、聚焦态、禁用态、悬停箭头与展开弹层。offscreen 插件不加载系统
字体，截图文字会缺失、卡片尺寸也会被虚拟屏幕裁小，只适合验证不崩；外观核对请用
Windows 平台。本轮核对截图保存在
[`debug_shots/settings_dialog_ant_*_2026-12-08.png`](../../../debug_shots/)（网络页 IP 聚焦 /
本机网卡 / 主题 / 基础 / overlay / 数字框悬停 / 下拉展开）。

全量构建：

```bat
cd src\ant_ui
build_win_qmake.bat            :: 需要 QTDIR / MINGWDIR 指向 Qt 5.12.8 mingw73_64
```

构建产物、`dist/` 发布目录与 qmake 中间文件都已被 `.gitignore` 排除；跑
`check-sources.ps1` 前应清掉或改用仓库外构建目录（脚本会把源码树里的产物残留列为失败）。

## 6. 升级/替换参考组件时

1. 对照参考组件新版本，只把设置窗口实际使用的差异移植到上表本地文件；
2. 不添加参考工程目录的 include、submodule、环境变量或构建路径；
3. 若新增箭头/图标资源：优先生成绘制；确需资源时复制到 `resources/icons/`，
   更新 `ant_ui.qrc` 与 `NOTICE.md`；
4. 若新增源文件：同步 `ant_ui.pro`、`CMakeLists.txt`（主目标）、
   `test/qmake/settings_dialog_smoke.pro` 与本清单；
5. 若参考组件新增 AntComboBox 多级列表/可编辑能力，先确认设置页是否真的需要；
   当前本地版刻意只保留扁平单选，不把未使用能力带进本仓；
6. 重新跑冒烟 + 全量构建 + `scripts/check-sources.ps1`。

## 7. 快速审计

```powershell
# 1) 构建清单不应出现仓库外绝对路径
Select-String -Path src\ant_ui\CMakeLists.txt,src\ant_ui\ant_ui.pro,src\ant_ui\ant_ui.qrc `
  -Pattern '[A-Za-z]:[\\/]'

# 2) 静态校验（清单路径存在性、include 解析、外部绝对路径、断链、分层）
powershell -ExecutionPolicy Bypass -File scripts\check-sources.ps1
```

参考工程只作为开发期对照；上面的审计通过即表示交付物不依赖它。

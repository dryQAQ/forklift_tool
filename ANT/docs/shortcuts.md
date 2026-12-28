# ant_ui 快捷键清单（菜单栏按钮开发用）

> 依据：`src/ant_ui` + 嵌入式 `forklift_nav_deploy` 编辑器源码（`ANT_UI_WITH_TOOL=ON`）。
> 整理日期：2026-12-09（第 7 章按“只保留菜单栏入口 + AntInput 搜索框”的定稿更新）。
> 说明：第 0～6 章只列代码中**实际注册或实际处理**的按键；键盘长按、输入框文本编辑等 Qt 默认行为不展开。
> 第 7 章是菜单栏「快捷键」入口与一览窗口的实现记录（2026-12-09 落地）。
> 第 8 章是旧工具参考，第 9、10 章是源码索引与备注。

## 0. 速查表

### 0.1 部署工具页（最常用）

| 快捷键 | 功能 | 生效条件 |
|---|---|---|
| `Ctrl+N` | 新建地图 | 部署工具页可见、编辑器会话激活 |
| `Ctrl+O` | 打开地图 | 同上；先选来源（车体/本机），再选 `.zip` 或旧六文件目录 |
| `Ctrl+S` | 保存 | 同上；先选车体/本机与文件名，只写一个 `.zip` 压缩包 |
| `Ctrl+Shift+S` | 另存为 | 同上；先选车体/本机与文件名，只写一个 `.zip` 压缩包 |
| `Ctrl+F` | 搜索定位 | 同上 |
| `Ctrl+Q` | 标尺测距 | 同上；再次按下结束测距 |
| `Ctrl+Z` | 撤销 | 同上；橡皮擦激活时改为“撤销上一笔擦除” |
| `Ctrl+Y` / `Ctrl+Shift+Z` | 重做 | 同上 |
| `Delete` | 删除选中站点/路径 | 画布获得键盘焦点 |
| `Esc` | 取消当前工具 / 清空选择 | 画布获得键盘焦点；橡皮擦激活时改为“退出橡皮擦”；**控制车辆激活时优先级最高，改为“紧急断开”** |
| `↑` `↓` `←` `→` | 微调选中对象 0.05 m | 画布获得键盘焦点 |
| `Ctrl+↑` `Ctrl+↓` `Ctrl+←` `Ctrl+→` | 沿车头方向前后/左右移动 0.05 m | 画布获得键盘焦点 |
| `A` / `D` | 逆时针 / 顺时针旋转 5° | 画布获得键盘焦点，且未进入控制车辆状态、橡皮擦未激活 |
| `W` / `S` | 抬升 / 下降 0.05 m | 画布获得键盘焦点，且未进入控制车辆状态、橡皮擦未激活 |
| `P` | 在车体位置快速添加站点 | 「快速添加站点」开关已打开，画布获得焦点 |
| `Shift` | 循环虚拟路径方向 | 有虚拟路径预览时 |
| `Tab` | 把虚拟路径提交为真实路径（快速连线） | 已选中 ≥2 个站点、存在虚拟路径时 |

### 0.2 控制车辆（点动）

| 快捷键 | 功能 |
|---|---|
| `W` / `S` | 前进 / 后退（按设定速度固定发送，按住不递增） |
| `A` / `D` | 转向 `+90°` / `-90°`，松开回 0° |
| `1` / `2` | 起升上升 / 下降，松开保持 |
| `3` / `4` | 倾斜后倾 / 前倾，松开停止 |
| `0` / `5` | 门架回零，松开固定当前角度 |
| `Esc` | 紧急断开：退出键盘控制、补 mode=0 零速帧并断开与车体的 TCP 连接；不自动重连 |

### 0.3 站点属性面板

| 快捷键 | 功能 | 生效条件 |
|---|---|---|
| `Ctrl+S` | 保存站点属性 | 焦点在站点属性面板内 |

### 0.4 画布鼠标组合键（补充）

| 操作 | 功能 |
|---|---|
| `Ctrl+左键单击` | 逐个多选/切换站点选择 |
| `Ctrl+左键拖动` | 框选；曲线路径面板打开时改为拖拽曲线控制点 |
| `Alt+左键拖动` | 平面旋转画布（只改相机，不改站点数据） |

---

## 1. 主窗口 / 菜单栏

当前主窗口**没有定义任何键盘快捷键**，菜单项也没有 `setShortcut()`。可见菜单结构如下（`src/main_window.cpp:3360-3454`）：

| 菜单/按钮 | 菜单项 | 当前状态 |
|---|---|---|
| 文件 | 打开地图、保存地图 | 静态示例，点击只提示“暂未接入” |
| 文件 | 退出 | 关闭窗口 |
| 车体文件 | 连接IP…、查看文件…、导入（地图/模型/点云图）、退出连接 | 已接入 |
| 窗口 | 各模块页签跳转 | 已接入 |
| 日志 | 导出日志 | 已接入：写入 TXT 并压缩为 ZIP（默认名 `log20261218-091806.zip`，可在 `ant_ui.json` 的 `logging` 段改命名格式） |
| 设置（菜单栏按钮） | 点击直接打开设置窗口 | 已接入 |
| 快捷键 | **快捷键一览** | 静态示例，当前只提示“暂未接入” |
| 帮助 | 使用帮助、关于 | 静态示例 |

此外还有两个**隐藏菜单**（`menuAction()->setVisible(false)`），不在菜单栏显示：

- 导出：导出设置、导出记录；
- 运行：启动编辑器、停止编辑器、监听设置…。

「快捷键」菜单的占位代码在 `src/main_window.cpp:3446-3448`：

```cpp
QMenu* shortcutMenu = menuBar()->addMenu(QStringLiteral("快捷键"));
shortcutMenu->setObjectName(QStringLiteral("shortcutMenu"));
addDemoAction(shortcutMenu, QStringLiteral("快捷键一览"));
```

`addDemoAction()` 只接一条“静态界面示例：… 暂未接入”的状态栏提示（`3456-3462`），因此这套按钮现在**点不出任何功能**。

> 结论：不能依赖当前菜单项。按钮怎么补、补哪些、怎么不破坏已有键位，见 §7（含接口签名、菜单结构与验收清单）。

---

## 2. 部署工具页：页面级快捷键

文件：`src/tool/json_editor_page.cpp`。

| 快捷键 | 功能 | 实现与条件 |
|---|---|---|
| `Ctrl+S` | 保存当前地图（先选车体/本机与文件名，只写一个 `.zip`） | `pageSaveShortcut_`，`WidgetWithChildrenShortcut`，父对象是编辑器；覆盖工具自带的 `Ctrl+S`（`3162-3169`） |
| `Ctrl+Shift+S` | 另存为 | `pageSaveAsShortcut_`，同上 |
| `P` | 在车体位置添加站点 | `quickAddStationShortcut_`，`WidgetShortcut`，只挂在画布上；需「快速添加站点」开关打开、页面可见、橡皮擦未激活（`3340-3353`、`7793-7800`） |
| `Ctrl+Z` | 撤销上一笔橡皮擦 | `eraserUndoShortcut_`，仅在橡皮擦激活时启用（`3360-3365`、`7858-7861`） |
| `Esc` | 退出橡皮擦 | `eraserCancelShortcut_`，仅在橡皮擦激活时启用（`3369-3374`、`7862-7865`） |

页面隐藏时：

- 工具会话 `deactivateSession()`，所有工具快捷键停用；
- 页面级 `Ctrl+S` / `Ctrl+Shift+S` 也显式停用，避免后台误保存（`8026-8041`）。

页面重新显示时：

- `activateSession()` 重新启用工具快捷键；
- 页面再压一次保存/快速添加/点动覆盖（`7980-7991`）。

> 工具自带的 `Ctrl+S` / `Ctrl+Shift+S` 会被页面收集并禁用，避免一次按键触发两次保存（`7480-7509`）。

---

## 3. 部署工具页：编辑器工具快捷键

来源：`forklift_nav_deploy/src/ui/editor_action_set.cpp:35-78`，绑定在 `json_editor_widget.cpp:2203-2239`。

### 3.1 工具动作（具体作用域见 3.3）

| 快捷键 | 动作 | 说明 |
|---|---|---|
| `Ctrl+N` | 新建 | 工具 `NewDocument` |
| `Ctrl+O` | 打开 | ant_ui 页面改绑为每次先选来源（车体/本机）再打开 `.zip` 或目录（`json_editor_page.cpp:2978-2984`） |
| `Ctrl+S` | 保存 | 页面级接管，见上一节 |
| `Ctrl+Shift+S` | 另存为 | 页面级接管，见上一节 |
| `Ctrl+F` | 搜索定位 | 打开搜索对话框 |
| `Ctrl+Q` | 标尺测距 | 已激活时再次按下结束测距 |
| `Ctrl+Z` | 撤销 | 橡皮擦激活时让位给“撤销擦除” |
| `Ctrl+Y` / `Ctrl+Shift+Z` | 重做 | 两个键都注册 |
| `Delete` | 删除选中 | 实际按 Canvas 作用域处理；文本输入框内不触发 |
| `Esc` | 取消当前工具 / 清空选择 | Canvas 作用域；橡皮擦激活时让位 |
| `↑/↓/←/→` | 沿地图 X/Y 轴微调 0.05 m | Canvas 作用域 |
| `Ctrl+↑/↓/←/→` | 沿车头方向前后/左右移动 0.05 m | Canvas 作用域 |
| `A` / `D` | 逆时针 / 顺时针旋转 5° | Canvas 作用域 |
| `W` / `S` | 抬升 / 下降 0.05 m | Canvas 作用域 |

### 3.2 虚拟路径专用

| 快捷键 | 动作 | 实现 |
|---|---|---|
| `Shift` | 循环虚拟路径方向 | 画布 `keyPressedSignal` 中处理（`json_editor_widget.cpp:2159-2164`） |
| `Tab` | 提交虚拟路径为真实路径 | 同上；画布替身会先截获 Tab，避免被焦点切换吃掉（`shims/tool_shim/rviz_embed_widget_compat.cpp:128-143`） |

### 3.3 作用域规则

`EditorActionSet::scopeAllows()`（`editor_action_set.cpp:123-135`）：

- **Page**：焦点在页面或其子控件内即可（`Ctrl+N/O/S/Shift+S/F/Q/Z/Y`）。
- **Canvas**：焦点必须在画布或其子控件内（`Delete/Esc/方向键/A/D/W/S`）。
- 焦点在文本输入控件（`QLineEdit`、`QTextEdit`、`QPlainTextEdit`、`QAbstractSpinBox`、可编辑 `QComboBox`）时，撤销/重做/删除不触发，避免抢文本编辑。
- 编辑器会话未激活（页面隐藏、页面被 `display.pages` 禁用）时全部停用。

> 步骤说明：方向键和 `Ctrl+方向键` 在 ant_ui 当前代码中都是 **0.05 m**（`json_editor_widget.cpp:2225-2232`）。
> `README.md:971` 写“沿车头前后 0.5 m”，与代码不一致，本文以代码为准。

---

## 4. 站点属性面板

| 快捷键 | 功能 | 实现 |
|---|---|---|
| `Ctrl+S` | 保存站点属性 | `station_property_panel.cpp:99-106`，`WidgetWithChildrenShortcut`，只在本面板内生效 |

它与页面级 `Ctrl+S` 是两条独立快捷键：

- 焦点在编辑器画布/面板 → 页面级“保存地图”；
- 焦点在站点属性面板 → 面板自己的 `saveRequested`，由页面统一走保存链路（`json_editor_page.cpp:3115`）。

---

## 5. 控制车辆（点动）

来源：`src/teleop/teleop_controller.cpp:355-409`、`420-465`；界面提示见 `teleop_control_panel.cpp:260-267`；求解见 `teleop_solver.cpp:8-42`。

| 按键 | 动作 | 松开/失焦 |
|---|---|---|
| `W` | 前进 | 清空按键并补零速帧 |
| `S` | 后退 | 同上 |
| `A` | 左转 `+90°` | 回 0° |
| `D` | 右转 `-90°` | 回 0° |
| `1` | 起升上升 | 保持（`HOLD`） |
| `2` | 起升下降 | 保持（`HOLD`） |
| `3` | 倾斜后倾 | 停止（`STOP`） |
| `4` | 倾斜前倾 | 停止（`STOP`） |
| `0` / `5` | 门架回零 | 固定当前角度（`STOP`） |
| `Esc` | 紧急断开 | 退出控制、补 `mode=0` 零速帧、断开 TCP；失败也继续断开 |

生效前提：

- 已点击部署工具页顶栏的「控制车辆」，控制器处于激活状态；
- 未在编辑速度/泵速输入框（输入框获得焦点时会先松开所有驾驶键）；
- 没有模态对话框、当前窗口在前台；
- `driveKeysEnabled_` 为真（「编辑」设置期间会暂停点动并禁用驾驶键）；
- Esc 紧急断开在输入框获得焦点、模态框打开、设置编辑暂停态下仍然生效（安全优先级最高）。

其他行为：

- 自动重复的按键事件被忽略，按住只保持状态；
- 窗口失焦/应用切后台会清键并补零速帧；
- 控制态下，部署页会**禁用工具的 `W/A/S/D` 快捷键**，避免与点动冲突（`json_editor_page.cpp`）；
  `1/2/3/4` 工具侧本就没有绑定，页面同样的扫描只是防御性的。
- 进入控制车辆时页面自动打开「快速添加站点」（P）；退出控制恢复进入前状态。
- Esc 由应用级事件过滤器在 `teleop_controller.cpp` 最前面截获：先 `stop()`（清键、停 20 Hz、
  补 `mode=0` 零帧），再由 `MainWindow::emergencyStopAndDisconnect()` 断开 TCP；本次断开
  抑制自动「未连接车体」提示，重连成功后再断开才恢复。

> 点动是应用级事件过滤器直接捕获按键，不走 `QShortcut`。菜单栏按钮应触发“开始/停止控制”，而不是模拟按键。

---

## 6. 冲突与优先级

| 按键 | 冲突方 | 实际优先级 |
|---|---|---|
| `Ctrl+S` | 页面级保存 / 工具保存 / 站点属性保存 | 工具保存被页面禁用；页面与站点面板按焦点上下文二选一 |
| `Ctrl+Shift+S` | 页面级另存为 / 工具另存为 | 工具另存为被页面禁用 |
| `Ctrl+Z` | 工具撤销 / 橡皮擦撤销 | 橡皮擦激活时页面接管，工具撤销停用 |
| `Esc` | 工具取消 / 退出橡皮擦 / 控制车辆紧急断开 | 控制车辆激活时优先级最高，直接紧急断开；否则橡皮擦激活时页面接管退出橡皮擦，其余交给工具取消 |
| `W/A/S/D` | 站点旋转/升降 / 控制车辆点动 | 控制车辆或橡皮擦激活时工具快捷键停用 |
| `1/2/3/4` | 点动起升/倾斜 | 工具侧没有这 4 个键的绑定（`editor_action_set.cpp` 无 `Key_1..4`），页面仍按这 4 个键位做防御性让位扫描（`7812-7816`），实际只有点动在用 |
| `P` | 快速添加站点 | 仅开关打开、画布焦点、非橡皮擦时生效 |
| `Shift/Tab` | 虚拟路径方向/提交 | 仅编辑器会话激活时生效；Tab 由画布替身优先截获 |

页面隐藏或被 `ant_ui.json` 的 `display.pages.deployment.visible=false` 禁用时，以上部署页快捷键全部不生效。

---

## 7. 菜单栏「快捷键」入口（实现记录）

> 需求定稿（2026-12-09）：菜单栏**只保留一个「快捷键」入口**，点击直接打开只读的快捷键一览窗口，
> 不做下拉命令菜单。窗口里的搜索框使用开源组件 **AntInput**（本地化实现见 `ant_input.h`）。
> 第 0～6 章的键位清单没有变化；本章记录入口形态、窗口规格、数据源与验收结果。

### 7.1 形态与结构

| 项 | 实现 |
|---|---|
| 菜单栏位置 | 文件 / 车体文件 / 窗口 / 日志 / 设置 / **快捷键** / 帮助（顶层顺序不变） |
| 控件 | `QAction`（`objectName=shortcutOverviewAction`）直接 `menuBar()->addAction()`，与「设置」同款；**不是 `QMenu`** |
| 点击 | `MainWindow::openShortcutOverview()` → `ShortcutOverviewDialog::show()`（单实例、非模态） |
| 入口键位 | 不设置；窗口内也**不注册任何 `QShortcut`** |
| 页面依赖 | 无。部署工具页被 `display.pages` 禁用时入口仍可点（清单是静态参考） |

```
文件 · 车体文件 · 窗口 · 日志 · 设置 · 快捷键 · 帮助
                                          └─ 点击 → 快捷键一览窗口（只读）
```

### 7.2 为什么不做下拉命令菜单

初版曾按「文件 / 编辑 / 工具 / 视图」把命令按钮塞进「快捷键」菜单，需要主窗口镜像部署页的
`QAction`、再给菜单项补 `\t` 键位列。定稿按“只保留菜单栏快捷键，点击即可有界面”的要求全部去掉：

- 菜单项和快捷键各自成入口，容易形成第二套触发路径（同一条保存链两条入口）；
- 一览窗口已经能完成“查键位”这件事，命令按钮不是它的职责；
- 去掉之后主窗口不再依赖 `EditorActionSet::trigger()` / 页面动作集，工具源码保持原样。

> 备查：Qt 的菜单文本里 `\t` 之后会画成右侧键位列（曾经用过），本设计不再使用。

### 7.3 搜索框：AntInput（开源组件本地化）

参考工程：`D:\ui\02\ANT00\ANT\11\QtAntWidgets\src\AntInput.{h,cpp}`（仓库外，仅作来源，不参与构建）。
本地化文件：`include/ant_ui/ui/ant_input.h`、`src/ui/ant_input.cpp`。

| 参考实现 | 本仓实现 | 原因 |
|---|---|---|
| 继承 `AntBaseInput` + 左侧 `QToolButton` | 同 | 保留“输入框内嵌放大镜按钮”的交互 |
| 图标 `:/Imgs/search.svg` + QtSvg | `QPainter` 画圆 + 手柄（常态灰、悬停/按下主色、禁用灰） | `docs/目录规范.md` §5.2：不新增图片、不引入 QtSvg |
| `PopupViewController` 候选弹层 + `DesignSystem` 遮罩 | 去掉 | 本仓没有全局遮罩/动画弹层；过滤是即时表格筛选，不需要候选列表 |
| 点击按钮 = 搜索（空实现） | `searchTriggered()` 信号：按钮点击、回车 | 窗口据此“立即过滤 + 焦点回输入框” |
| 无 Esc 语义 | 有文本时 Esc 清空；无文本时冒泡给 `QDialog` 关窗 | 与输入框习惯一致，两种意图都可达成 |

窗口接线：`QLineEdit::textChanged` → 即时过滤；`AntInput::searchTriggered` → 再过滤一次并把焦点留在输入框。
objectName：输入框 `shortcutSearchInput`，放大镜按钮 `antInputSearchButton`。

### 7.4 数据源：shortcut_catalog

```cpp
// include/ant_ui/ui/shortcut_catalog.h
struct ShortcutCatalogEntry
{
  QString group;                 // 文件 / 编辑 / 工具 / 视图 / 控制
  QString action;                // 动作名（与 §0 同名）
  QStringList keys;              // 展示用键位；空 = 无快捷键
  QList<QKeySequence> sequences; // 机器比对用（鼠标手势为空）
  QString context;               // 生效位置
  QString condition;             // 生效条件与让位说明
};
const QVector<ShortcutCatalogEntry>& shortcutCatalog();  // 31 行，构建一次
QStringList shortcutCatalogGroups();                     // 文件/编辑/工具/视图/控制
```

- 31 行 = §0 合并去重后的清单；其中 27 行有键位，桌面键位用 `QKeySequence::NativeText` 生成
  （Windows/Linux = `Ctrl`，以后 macOS = `⌘`）；
- `QKeySequence::SaveAs` 在 offscreen 等无主题绑定的平台返回空串：`nativeKeyOr()` 回退到
  `Ctrl+Shift+S`，窗口不会出现空白键位格；
- 鼠标手势（`Alt+左键拖动` 等）没有 `QKeySequence`，只写展示文本、`sequences` 留空；
- 维护口径：新增/修改键位必须同时改三处 —— 注册处（`QShortcut` / 事件过滤器）、本表、本文 §0。

### 7.5 窗口规格

| 项 | 规格 |
|---|---|
| 类 / 文件 | `ant_ui::ui::ShortcutOverviewDialog`（`shortcut_overview_dialog.{h,cpp}`），`objectName=shortcutOverviewDialog` |
| 外壳 | `AntDialog`：标题「快捷键一览」+ 副标题「只读参考 · 键位由页面与画布注册，本窗口不注册任何快捷键」 |
| 模态 / 遮罩 | 非模态（`setModal(false)`）、无遮罩（`setOverlayEnabled(false)`），可拖到一边照着按 |
| 尺寸 | 960×580，最小 620×380，可缩放 |
| 搜索 | `AntInput`（见 7.3），提示「搜索动作或按键…」 |
| 分组 | `AntComboBox`：「全部分组」+ 文件/编辑/工具/视图/控制 |
| 表格 | 只读、整行选择、隐藏行号；5 列，宽度 66 / 172 / 200 / 214，条件列自适应 |
| 标黄 | `condition` 含「让位」「互斥」的行整行 `#fff8e1` |
| 空态 | 无匹配时隐藏表格、居中显示「未找到匹配项」 |
| 底部 | 计数「共 30 条 · 当前显示 N 条」+「关闭」按钮 |
| 打开行为 | 复位过滤、滚动到顶部、焦点进入搜索框；`Esc` 在搜索框无文本时关窗 |

### 7.6 窗口内容（31 行）

由 `shortcutCatalog()` 提供，与 §0 同源；实现时不要在窗口里手写第二份。

| 分组 | 动作 | 快捷键 | 生效位置 | 条件与让位 |
|---|---|---|---|---|
| 文件 | 新建地图 | `Ctrl+N` | 部署工具页 | 编辑器会话激活 |
| 文件 | 打开地图… | `Ctrl+O` | 部署工具页 | 先选来源（车体/本机）再选 `.zip` 或目录；选车体未连接时提示 |
| 文件 | 保存 | `Ctrl+S` | 部署工具页 / 站点属性页 | 焦点在站点页时保存站点属性，否则先选车体/本机与文件名、只写一个 `.zip` |
| 文件 | 另存为… | `Ctrl+Shift+S` | 部署工具页 | 先选车体/本机与文件名、只写一个 `.zip`；页面隐藏时停用 |
| 文件 | 切换文件来源 | — | 部署工具页 | 顶栏按钮默认隐藏（`deployment.show_file_scope_switch=true` 才显示），无快捷键 |
| 文件 | 退出 | — | 主窗口 | 文件菜单，无快捷键 |
| 编辑 | 撤销 | `Ctrl+Z` | 部署工具页 | 橡皮擦激活时让位给「撤销擦除」；输入框内不触发 |
| 编辑 | 重做 | `Ctrl+Y` / `Ctrl+Shift+Z` | 部署工具页 | 同上；两个键都注册 |
| 编辑 | 删除选中 | `Del` | 画布焦点 | 有选中对象；输入框内不触发 |
| 编辑 | 搜索定位… | `Ctrl+F` | 部署工具页 | 打开搜索对话框 |
| 编辑 | 微调上/下/左/右 | `↑` `↓` `←` `→` | 画布焦点 | 每步 0.05 m |
| 编辑 | 沿车头前/后/左/右 | `Ctrl+↑` `Ctrl+↓` `Ctrl+←` `Ctrl+→` | 画布焦点 | 每步 0.05 m |
| 编辑 | 逆时针/顺时针旋转 | `A` / `D` | 画布焦点 | 5°；控制车辆或橡皮擦激活时让位 |
| 编辑 | 抬升/下降 | `W` / `S` | 画布焦点 | 0.05 m；控制车辆或橡皮擦激活时让位 |
| 工具 | 标尺测距 | `Ctrl+Q` | 部署工具页 | 再次按下结束测距 |
| 工具 | 快速添加站点 | `P` | 画布焦点 | 开关打开、页面可见、非橡皮擦 |
| 工具 | 橡皮擦 | — | 部署工具页 | 可勾选；当前楼层有可擦图层才可用 |
| 工具 | 撤销擦除 | `Ctrl+Z` | 橡皮擦激活时 | 与地图撤销互斥 |
| 工具 | 退出橡皮擦 | `Esc` | 橡皮擦激活时 | 与工具取消互斥 |
| 工具 | 定位车体 | — | 部署工具页 | 顶栏「控制车辆」与「保存」之间 |
| 工具 | 循环虚拟路径方向 | `Shift` | 画布焦点 | 有虚拟路径预览 |
| 工具 | 提交虚拟路径 | `Tab` | 画布焦点 | 已选 ≥2 个站点；画布替身优先截获 |
| 视图 | 平面旋转画布 | `Alt+左键拖动` | 画布 | 只改相机，不进撤销栈 |
| 视图 | 框选 | `Ctrl+左键拖动` | 画布 | 曲线面板打开时改为拖控制点 |
| 视图 | 逐个多选/切换 | `Ctrl+左键单击` | 画布 | 路径编辑期间仍保留 |
| 控制 | 前进/后退 | `W` / `S` | 控制车辆激活 | 固定速度，按住不递增 |
| 控制 | 转向 `+90°`/`-90°` | `A` / `D` | 控制车辆激活 | 松开回 0° |
| 控制 | 起升上升/下降 | `1` / `2` | 控制车辆激活 | 松开保持（HOLD） |
| 控制 | 倾斜后倾/前倾 | `3` / `4` | 控制车辆激活 | 松开停止（STOP） |
| 控制 | 门架回零 | `0` / `5` | 控制车辆激活 | 松开固定当前角度 |
| 控制 | 紧急断开（Esc） | `Esc` | 控制车辆激活（含设置编辑暂停） | 立即退出控制、补 mode=0 零速帧并断开连接；与工具取消/退出橡皮擦互斥 |

### 7.7 文件与构建

| 内容 | 位置 |
|---|---|
| 菜单栏入口 | `src/main_window.cpp`（`createMenus()` 里 `shortcutOverviewAction`）、`openShortcutOverview()`、`main_window.h`（`shortcutOverview_`） |
| 一览窗口 | `include/ant_ui/ui/shortcut_overview_dialog.h`、`src/ui/shortcut_overview_dialog.cpp` |
| 数据源 | `include/ant_ui/ui/shortcut_catalog.h`、`src/ui/shortcut_catalog.cpp` |
| 搜索组件 | `include/ant_ui/ui/ant_input.h`、`src/ui/ant_input.cpp` |
| 构建清单 | CMake `ANT_UI_UI_SOURCES` 与 `ant_ui_json_page_test` 目标；`ant_ui.pro` 显式登记（新增 3 个 cpp） |
| 无 CMake 冒烟 | `test/qmake/shortcut_overview_smoke.{pro,cpp}`（退出码 0 = 通过，可传一个截图路径） |

`docs/目录规范.md` §6 的 `test/qmake/` 工程数已从 8 更新为 12（此前就与目录实际条目不符）。

### 7.8 测试与验证

GTest（`test/gui/json_editor_page_test.cpp`，文件内共 185 条）：

- `ShortcutCatalogTest.CoversEditorActionSet`：工具侧每个键位都在目录表里登记；
- `ShortcutCatalogTest.ConflictsAreDocumented`：重复键位的两条都必须写明让位/互斥；
- `ShortcutCatalogTest.GroupsAndRowsAreStable`：31 行 / 27 条有键位 / 分组顺序 / keys 与 sequences 一一对应；
- `ShortcutOverviewDialogTest.ReportsCatalogWithFilters`：搜索、分组、空态、复位，并断言搜索框是
  `AntInput` 且有放大镜按钮；
- `JsonEditorPage.WiresEveryToolShortcut`：页面自有橡皮擦快捷键（`Ctrl+Z`/`Esc`，只在橡皮擦激活时启用）
  不计入“工具快捷键”统计。

独立冒烟 `test/qmake/shortcut_overview_smoke`：目录表完整性、窗口 5 列/31 行、AntInput 按钮/信号/
Esc 清空、搜索与分组、空态、复位、零 `QShortcut`、非模态、`Esc` 关窗。

验证结果（2026-12-09）：

- qmake Release 全量构建通过（`ant_ui.exe` 6,620,160 B），无新增编译告警；
- GTest 驱动与独立冒烟工程均编译链接通过（按“不启动程序”的要求未执行）；
- 菜单顺序与“点击入口打开窗口”的形态在改动前用一次性验收程序确认过；本次简化为直接入口后
  **未再运行 GUI，需要人工点一次**（见 7.9 第 1、2 条）；
- `scripts/check-sources.ps1`：468 PASS / 40 FAIL，40 条全部是既有构建产物残留
  （`build-qmake/`、`build-test-qmake/` 下的 `moc_*.cpp`），新文件的 CMake 登记 0 失败。

### 7.9 验收清单

| # | 验收项 | 结果 | 依据 |
|---|---|---|---|
| 1 | 「快捷键」在「设置」与「帮助」之间，点击直接弹窗、没有下拉 | 待人工 | 代码路径已实现；本次未启动 GUI |
| 2 | 窗口非模态、单实例，反复点击不叠窗 | 待人工 | `shortcutOverview_` 单实例代码 |
| 3 | 搜索框是 AntInput：左侧放大镜、点击/回车触发、Esc 清空 | 通过（构建 + 用例） | `ShortcutOverviewDialogTest` + 冒烟工程 |
| 4 | 31 行 × 5 列、分组过滤、空态、复位、让位行标黄 | 通过（用例） | 目录表/窗口用例 |
| 5 | 窗口不注册快捷键、不拦 `Ctrl+S` | 通过（用例） | 零 `QShortcut` 断言 |
| 6 | 部署工具页禁用时入口仍可打开 | 待人工 | 需改 `ant_ui.json` 的 `display.pages` 后点一次 |

> 第 1、2、6 条需要在有屏机器上人工点一遍；其余项在 7.8 的用例/冒烟里可复现。

### 7.10 明确不做

- 下拉命令菜单（定稿需求只保留菜单栏入口）；
- 自定义/重绑键位：要持久化并在启动时重建全部 `QShortcut`，与 `EditorActionSet` 的静态描述表冲突；
- 全局快捷键：与点动“前台才收键”的安全约束（§5）冲突；
- 一览窗口导出/打印：等于再造一份会过期的快捷键表；
- macOS 键位适配：键位文本已用 `NativeText` 生成留好口子，本期不验收。

### 7.11 风险与对策

| 风险 | 表现 | 对策 |
|---|---|---|
| 一览表与代码脱节 | 文档/窗口/注册处三份不一致 | 7.8 的目录表用例 + 冒烟；新增键位必须三处同步 |
| AntInput 自绘图标在高 DPI 下发虚 | 放大镜边缘模糊 | 图标按 34 px 绘制、`setIconSize(16)` 交给 Qt 缩放；需要 2x 时再补大图 |
| `Esc` 两种意图冲突 | 想关窗却先清空 / 想清空却关窗 | 有文本先清空、无文本才冒泡关窗；冒烟覆盖清空分支 |
| 入口被误认为可配置键位 | 用户期待点击后能改键 | 入口 tooltip 写「打开快捷键一览（只读…）」；窗口副标题写明只读 |

---

## 8. 旧工具 / 未编入 ant_ui 的快捷键（参考）

以下快捷键存在于 `forklift_nav_deploy` 旧工具，但 **ant_ui 当前构建不生效**，仅作迁移参考。

### 8.1 EditorModeWidget（旧 TXT 编辑器，未编入 ant_ui）

`editor_mode_widget.cpp:696-739`：

| 快捷键 | 动作 |
|---|---|
| `↑/↓/←/→` | 按 `moveStep` 移动选中站点 |
| `Ctrl+↑/↓/←/→` | 单选中时沿车头方向移动 |
| `A` / `D` | 逆时针 / 顺时针旋转 |
| `W` / `S` | 抬升 / 下降 |
| `Shift` / `Tab` | 循环虚拟路径方向 / 提交虚拟路径 |

### 8.2 MapCanvasWidget（旧画布，ant_ui 的 JSON 编辑器未使用）

`map_canvas_widget.cpp:532-550`：

| 快捷键 | 动作 |
|---|---|
| `Space` | 进入拖拽状态 |
| `Esc` | 清空站点选择 |
| `Delete` | 删除选中站点 |

### 8.3 StationMoveHandler（旧站点移动处理器，ant_ui 的 JSON 编辑器未使用）

`handlers/station_move_handler.cpp:84-162`：

| 快捷键 | 动作 |
|---|---|
| `↑/↓/←/→` | 沿地图 X/Y 轴移动 |
| `Ctrl+↑/↓/←/→` | 单选中时沿车头方向前后/左右移动 |
| `A` / `D` | 旋转 |
| `W` / `S` | Z 轴抬升/下降 |

### 8.4 旧 RvizEmbedWidget（ant_ui 已替换为 GlMapView 替身）

`rviz_embed_widget.cpp:1121-1145`：

| 按键 | 动作 |
|---|---|
| `Esc` | 取消框选 |
| `Ctrl` | 进入 Ctrl 交互状态（曲线控制点） |
| `Shift` / `Tab` | 转发给编辑器处理虚拟路径 |

---

## 9. 源码索引

> 路径基准：ant_ui 包内文件相对 `src/ant_ui/` 书写（`src/main_window.cpp` 即 `src/ant_ui/src/main_window.cpp`）；
> 工具侧写全 `src/forklift_nav_deploy/…`；未标包的 `include/`、`src/ui/` 均指 ant_ui 包内。

| 内容 | 位置 |
|---|---|
| 主窗口菜单 | `src/main_window.cpp`（`createMenus()`） |
| 「快捷键」入口 | `src/main_window.cpp`（`createMenus()` 里的 `shortcutOverviewAction` + `openShortcutOverview()`）、`include/ant_ui/main_window.h`（`shortcutOverview_`） |
| 菜单创建时机（页面先建、菜单后建） | `src/main_window.cpp:569-574`、`3693`、`3748` |
| 页面级快捷键 | `src/tool/json_editor_page.cpp`（`createEditor()` 中 `pageSaveShortcut_`/`quickAddStationShortcut_`/`eraserUndoShortcut_`/`eraserCancelShortcut_`） |
| 搜索组件（AntInput） | `include/ant_ui/ui/ant_input.h`、`src/ui/ant_input.cpp` |
| 一览窗口 | `include/ant_ui/ui/shortcut_overview_dialog.h`、`src/ui/shortcut_overview_dialog.cpp` |
| 快速添加 `P` | `src/tool/json_editor_page.cpp`（`buildQuickAddStationAction()`、`applyEditorShortcutOverrides()`） |
| 页面快捷键覆盖/恢复 | `src/tool/json_editor_page.cpp`（`collectToolSaveShortcuts()`、`applySaveShortcutOverrides()`、`applyEditorShortcutOverrides()`、`showEvent()`/`hideEvent()`） |
| 快捷键目录（单一数据源） | `include/ant_ui/ui/shortcut_catalog.h`、`src/ui/shortcut_catalog.cpp` |
| 工具动作枚举/描述结构 | `src/forklift_nav_deploy/include/forklift_nav_deploy/ui/editor_action_set.h:16-53` |
| 工具快捷键绑定 | `src/forklift_nav_deploy/src/ui/json_editor_widget.cpp:2203-2239` |
| 虚拟路径 Shift/Tab | `src/forklift_nav_deploy/src/ui/json_editor_widget.cpp:2159-2164`、`shims/tool_shim/rviz_embed_widget_compat.cpp:128-143` |
| 作用域规则 | `src/forklift_nav_deploy/src/ui/editor_action_set.cpp`（`scopeAllows()`） |
| 站点面板 `Ctrl+S` | `src/tool/station_property_panel.cpp:99-106` |
| 点动按键映射 | `src/teleop/teleop_controller.cpp:355-409`、`420-465` |
| 点动求解（HOLD/STOP/转向角） | `src/teleop/teleop_solver.cpp:8-42` |
| 点动界面提示 | `src/tool/teleop_control_panel.cpp:260-267` |
| 画布 Ctrl/Alt 鼠标手势 | `src/view/gl_map_view.cpp:2225-2276`、`2396-2437` |
| 画布按键上行 | `src/view/gl_map_view.cpp:2487` |
| 快捷键相关用例 | `test/gui/json_editor_page_test.cpp`（`ShortcutCatalogTest`、`ShortcutOverviewDialogTest`） |
| 快捷键独立冒烟（无 GTest/CMake） | `test/qmake/shortcut_overview_smoke.cpp`、`test/qmake/shortcut_overview_smoke.pro` |
| 旧 TXT 编辑器按键 | `src/forklift_nav_deploy/src/ui/editor_mode_widget.cpp:696-739` |
| 旧画布按键 | `src/forklift_nav_deploy/src/ui/map_canvas_widget.cpp:532-550` |
| 旧站点移动处理器 | `src/forklift_nav_deploy/src/ui/handlers/station_move_handler.cpp:84-162` |
| 工具动作集（键位注册，未改） | `src/forklift_nav_deploy/src/ui/editor_action_set.cpp`、`include/forklift_nav_deploy/ui/editor_action_set.h` |

---

## 10. 备注

1. `README.md` 的「快捷键与画布手势」表已有一份速查，本文在其基础上补齐了页面级快捷键、生效条件、冲突关系、点动与旧工具差异，并修正了 `Ctrl+方向键` 步长（代码为 0.05 m）。
2. 组合框 `F4` / `Enter` / `Esc` / `Tab` 是 Qt 控件内置行为（`src/ui/ant_combo_box.cpp:321-346`），不建议放进菜单。
3. 输入框内的 `Ctrl+A/C/V/X/Z` 是 Qt 文本编辑默认行为，不属于项目快捷键。
4. `README.md` 里旧的“M 标尺”与实际不符（全仓无 `Qt::Key_M` 键位处理，实际标尺键是 `Ctrl+Q`），本次已随文档回填修正。
5. 本文 §7 已在 2026-12-09 落地：菜单栏直接入口、`AntInput` 搜索框、目录表、一览窗口、用例与独立冒烟都已进仓库；
   `README.md`（菜单说明 + 快捷键段）、`docs/README.md` 索引、`src/ant_ui/docs/ant-controls-component.md`（AntInput）已同步。
6. 本文只对快捷键负责；菜单栏的其它静态占位项（文件、日志、帮助、导出、运行）不在本文范围。

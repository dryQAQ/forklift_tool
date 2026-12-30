# 保存卡死修复（2026-11-18）

## 1. 现象

客户设备：打开软件 → 添加站点 → 添加路径 → **连续多次 Ctrl+S** → 弹出对话框 → 选择「保存」→
**界面卡死**，只能重启或杀进程。

## 2. 根因

### 2.1 已实证：模态对话框被禁用后 `exec()` 永远不返回

当**正在 `exec()` 的模态对话框的父控件被 `setEnabled(false)`** 时（最小 Qt 程序验证）：

| 检查项 | 禁用父控件前 | 禁用后 |
| --- | --- | --- |
| `dialog->isEnabled()` | true | **false** |
| 对话框按钮 `isEnabled()` | true | **false** |
| `QApplication::focusWidget()` | 按钮 | **nullptr** |
| 按钮 `click()` | 生效 | **无效（clickedButton 为 null）** |
| `exec()` | 阻塞 | **仍然阻塞，无法退出** |

即：界面还在，但没有任何可交互/可聚焦窗口，`exec()` 卡在嵌套事件循环里 → 只能杀进程。

相关代码：`EditorModeWidget::deactivateSession()`、`JsonEditorWidget::deactivateSession()`
都会对页面 `setEnabled(false)`；离开编辑页、切协议、释放编辑页都会走到这里。

### 2.2 已实证：`QWidget::isAncestorOf()` 判断“对话框是否属于本页”是错的

对 `QDialog(parent = page)` 这类**是窗口的子控件**，`page->isAncestorOf(dialog)` 返回 **false**
（父链在窗口边界处中断），但该对话框的 `parentWidget()` 就是 `page`，禁用 page 时同样会被连带禁用。
因此修复时必须手动遍历 `parentWidget()` 链，而不能用 `isAncestorOf()`。

### 2.3 结构性风险（多处叠加）

1. 保存流程用**阻塞式** `QMessageBox` 在保存函数内部再开一层事件循环；
   连续 Ctrl+S 会逐个叠加「保存成功」提示，用户需要逐层关闭，期间任意一步让页面停用就会触发 2.1。
2. TXT 保存在 GUI 线程同步执行 `tar` 且 `waitForFinished()` **无超时**（最长 30s），
   慢盘/大地图时界面长时间无响应，用户会继续连按 Ctrl+S。
3. `DialogPresenter::configure()` 对**已可见**的对话框无条件 `setParent()`，
   重入/嵌套时会重建原生窗口并丢失焦点；`raiseAndActivate()` 的 `QTimer::singleShot` 之间还会互相抢焦点，
   X11 下可稳定复现“对话框存在但 `isActiveWindow()==false`、焦点为 nullptr”。
4. `EditorProtocolHost::confirmLeavePage()` 通过 `page()` 隐式 `ensurePage()`，
   会在模态事件循环里现场构造另一个协议的完整编辑器（RViz + ROS publisher）。
5. 备份名只到秒（`yyyyMMdd_HHmmss`），同一秒内多次保存互相覆盖。

## 3. 修复

| 编号 | 文件 | 改动 |
| --- | --- | --- |
| F1 | `src/ui/editor_action_set.cpp` | 存在任何模态窗口时，编辑器动作一律不触发（原来只判断焦点是否在页面子树内） |
| F2 | `editor_mode_widget.*`、`json_editor_widget.*` | 保存/另存加 `saveInProgress_` 重入守卫，重入直接返回并记录日志 |
| F3 | `editor_mode_widget.cpp` | 保存成功提示改为**非阻塞** `open()` + 复用单一提示窗口，不再在保存里开嵌套事件循环 |
| F4 | `editor_mode_widget.cpp` | `tar` 增加 10s 超时（超时 kill 并清理半截包）、备份名精确到毫秒且冲突时加序号、忙光标 |
| F5 | `include/.../dialog_presenter.h` | 已可见窗口不再 reparent/改 flags；存在其它模态窗口时不再抢焦点 |
| F6 | `dialog_presenter.h` + 两个编辑页 | 新增 `dismissModalsOwnedBy()`：`setEnabled(false)` 前先 reject 挂在本页的模态框（手动遍历父链） |
| F7 | `src/ui/editor_protocol_host.cpp` | `confirmLeavePage`/`savePage`/`discardPage` 只处理**已存在**的页面，不再隐式创建 |

## 4. 验证

用最小 Qt 程序直接链接真实的 `EditorActionSet` 与 `DialogPresenter`（Qt 5.12.8）：

| 用例 | 修复前 | 修复后 |
| --- | --- | --- |
| 无模态框时 Ctrl+S 正常触发 | PASS | PASS |
| 模态框打开且焦点仍停在页面（X11 排队按键） | 通过屏蔽模态拦截 | **PASS** |
| 模态框打开且焦点在对话框按钮 | PASS | PASS |
| 关闭模态框后 Ctrl+S 恢复 | PASS | PASS |
| 页面被禁用时 Ctrl+S 不触发 | PASS | PASS |
| `dismissModalsOwnedBy()` 能收起挂在本页的模态框 | — | **PASS** |

`catkin_make --pkg forklift_nav_deploy` 编译通过。

## 5. 残留风险

- 客户现场若再复现，日志中会看到：
  - `EditorModeWidget::saveSession - 上一次保存尚未结束，忽略本次重复保存`
  - `EditorModeWidget::deactivateSession - 关闭了仍挂在本页上的模态对话框`
  - JSON 日志面板的「忽略重复的保存请求 / 关闭了仍挂在本页上的模态对话框」
  这些条目可直接定位到具体路径。
- 同步 `tar` 仍是阻塞式（已加超时与忙光标）；彻底异步化需要改动保存流程的状态机，未在本次范围。
- TXT `saveToDirectory` 的断电安全仍是既有已知风险，本次未改动。

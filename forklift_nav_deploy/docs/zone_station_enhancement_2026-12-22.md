# 区域站点功能增强实现说明（2026-12-22）

## 1. 需求概述

本轮对 JSON V2 编辑器的“区域站点”功能做了以下增强和修复：

1. `GENERIC` 通用区域新增子类型 `DEADLOCK_AVOID`（避让区）。
2. `WORKSPACE` 工作区支持选择子类型：
   - `WORKSPACE`：工作区域（成员为路网节点，车辆可用区域由配置同步下发）。
   - `STAGING`：暂存区（接驳库位区，可作路径首末段，不可作中途穿越或临时停靠）。
3. 区域成员类型按选择方式自动判定：
   - Ctrl 拖框选中 **≥ 3 个站点** 时创建 `polygon` 多边形。
   - Ctrl 逐点选择站点，或框选少于 3 个站点时创建 `node_group` 节点组。
4. 区域站点列表同时展示 `node_group` 与 `polygon` 成员，修复新增框选区域后 UI 只显示前 8 个区域的问题。
5. 区域站点列表的表头与单元格文字统一居中显示。
6. 区域名称强制唯一：
   - 新建区域时若名称重复，提示并聚焦名称输入框要求重新输入。
   - 校验器增加空名称、重复名称错误。
   - 保存/另存时如已有重复或空名称，逐个弹窗要求重新输入；取消则中止保存。
7. 隐藏新建区域对话框中关于 `node_group` / `polygon` 的底部提示文字。

---

## 2. 子类型扩展

### 2.1 新增子类型枚举

| 区域类型（`type`） | 子类型（`subTypes`） | 含义 |
|--------------------|----------------------|------|
| `GENERIC` | `DEADLOCK_AVOID` | 避让区（死锁解锁搜避让点的兜底停靠区） |
| `WORKSPACE` | `WORKSPACE` | 工作区域（成员为路网节点，车辆可用区域由配置同步下发） |
| `WORKSPACE` | `STAGING` | 暂存区（接驳库位区，可作路径首末段，不可作中途穿越或临时停靠） |

### 2.2 涉及改动

- **新建区域对话框**：选择 `GENERIC` 时，子类型下拉显示“公共区域 / 关联区域 / 避让区”；选择 `WORKSPACE` 时，子类型下拉显示“工作区域 / 暂存区”。保存时分别写入 `subTypes: ["DEADLOCK_AVOID"]`、`["WORKSPACE"]`、`["STAGING"]`。
- **服务层允许列表**：`JsonMapService::createZoneWithNodes` 的 `supportedSubTypes` 新增 `STAGING`、`DEADLOCK_AVOID`。
- **文档校验器**：`json_map_workspace.cpp` 的 `zoneSubTypes` 集合同步新增上述两个值。
- **Schema 与文档**：更新 `新定义/schema_v2/zones.schema.json`、`新定义/schema_v2.1_12_18/schema_v2.1/zones.schema.json` 和 `新定义/schema_v2/README.md`；同时补齐 v2.1 中 `GENERIC`、`KEYPOINT` 和 `ASSOCIATED` 的枚举遗漏。
- **区域站点列表**：子类型显示新增“暂存区”“避让区”，筛选下拉补齐全部子类型，并支持按子类型过滤非 `GENERIC` 区域。

---

## 3. 成员类型自动判定

### 3.1 判定规则

| 选择方式 | 选中节点数 | 创建的成员类型 |
|----------|-----------|----------------|
| Ctrl 拖框选择 | ≥ 3 | `polygon` |
| Ctrl 拖框选择 | < 3 | `node_group` |
| Ctrl 逐点选择（或右键单选） | 任意 | `node_group` |

### 3.2 实现方式

- `JsonEditorWidget` 新增 `selectionFromBox_` 标记：在 `finishBoxSelection()` 中设置，在任何 `setSelectedNodes()` 调用开始时重置。
- 打开右键菜单时记录 `polygonSelection = selectionFromBox_ && selected.size() >= 3`，并传给 `showCreateZoneDialog(nodeIds, polygonSelection)`。
- 对话框确认时按上述规则决定传入的 `memberType`。
- `JsonMapService` 新增重载：
  ```cpp
  createZoneWithNodes(name, type, subTypes, nodeIds, memberType, createdId);
  ```
  同时校验：
  - `memberType` 只能是 `node_group` 或 `polygon`；
  - `polygon` 至少包含 3 个有效节点（去重后）。
- 写入 `polygon` 前，将节点按相对质心的极角排序（同角度按距离、ID 排序），保证多边形边界连线顺序稳定。

---

## 4. 区域站点列表修复

### 4.1 问题

新增框选站点保存为 `polygon` 后，文件已写入但“区域站点”列表只显示已有的前 8 个节点组区域。

### 4.2 原因与修复

`JsonEditorWidget::zoneStationRows()` 在汇总区域成员时只读取 `member.type == "node_group"`，过滤掉了所有 `polygon` 成员。现改为同时接受 `node_group` 和 `polygon`，并更新列表副标题和 README 说明。

### 4.3 文字居中

- 表头通过 `horizontalHeader()->setDefaultAlignment(Qt::AlignCenter)` 居中。
- 每个单元格通过 `QTableWidgetItem::setTextAlignment(Qt::AlignCenter)` 居中。
- 样式表内边距调整为左右相等（`padding: 0 4px`），避免原有 `padding-left` 造成视觉偏移。

---

## 5. 区域名称唯一性

### 5.1 新建区域时

- 名称为空：提示“请输入区域名称。”。
- 名称与现有区域（去除首尾空白后）重复：弹出警告“区域名称‘xxx’已存在，请重新输入。”，焦点回到名称输入框并全选内容。

### 5.2 校验器

`JsonMapValidator::validate` 在解析 `zones.json` 时新增：

- 区域名称不能为空；
- 区域名称不能重复（去除首尾空白比较）。

### 5.3 保存/另存时

- 保存前调用 `ensureUniqueZoneNamesForSave()` 检查当前文档中的区域名称。
- 对空名称或重复名称，逐个弹出输入框要求重新命名。
- 输入为空或仍重复时继续提示，直到输入合法；取消输入对话框则中止本次保存。
- 修改完成后以“修正区域名称”作为一个撤销步骤提交到文档。

### 5.4 关于成员名称

区域成员对象中的 `"name": "关联站点"` 只是成员组的默认备注名，不影响区域名称、类型、子类型或成员节点。可在 JSON 编辑器 `members` 数组中修改；当前创建流程统一写入该默认值，未提供单独 UI 修改入口。

---

## 6. 涉及文件

| 文件 | 变更内容 |
|------|----------|
| `src/ui/json_editor_widget.cpp` | 新建区域子类型选项、polygon/node_group 判定、polygon 排序调用、区域列表读取 polygon、去除成员类型提示、名称重复校验、保存前唯一性修正 |
| `include/forklift_nav_deploy/ui/json_editor_widget.h` | `showCreateZoneDialog` 增加参数、`selectionFromBox_`、`ensureUniqueZoneNamesForSave` 声明 |
| `src/ui/dialogs/zone_station_dialog.cpp` | 新增子类型筛选与标签、表头及单元格居中、更新副标题 |
| `src/json/json_map_service.cpp` | 支持 `STAGING`/`DEADLOCK_AVOID`、新增成员类型重载与 polygon 节点排序、创建时名称唯一检查 |
| `include/forklift_nav_deploy/json/json_map_service.h` | 新增 `createZoneWithNodes` 重载声明 |
| `src/json/json_map_workspace.cpp` | 校验器新增子类型枚举、区域名称非空及唯一性检查 |
| `新定义/schema_v2/zones.schema.json` | `subTypes` 枚举新增 `STAGING`、`DEADLOCK_AVOID` |
| `新定义/schema_v2.1_12_18/schema_v2.1/zones.schema.json` | 补齐区域类型与子类型枚举 |
| `新定义/schema_v2/README.md`、`README.md` | 同步说明子类型与区域站点列表行为 |

---

## 7. 验证情况

- `catkin_make --pkg forklift_nav_deploy` 编译通过。
- 两个版本的 `zones.schema.json` 与示例地图 JSON 解析校验通过。
- 项目未配置可运行的 CTest 用例（`ctest` 输出“No tests were found”）。

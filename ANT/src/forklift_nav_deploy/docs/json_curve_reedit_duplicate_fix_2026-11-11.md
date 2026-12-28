# JSON V2 曲线路线二次编辑重复/清除修复（2026-11-11）

## 1. 现象

JSON schema_v2 编辑页（`src/ui/json_editor_widget.cpp`）：

1. 对已存在的曲线路线再次编辑，调整完曲线后地图上出现两条路线，一条直线、一条曲线；
2. 同端点同时存在“带属性”和“不带属性”两条路线时，调整曲线后其中一条被清除；
3. 同端点存在两条方向不同的单向路线（`a→b` 与 `b→a`）时，编辑为曲线路径只调整了其中一条，
   另一条仍是直线。

本次只处理 JSON schema_v2 编辑页，TXT 旧版“二次编辑曲线路径”不在范围内。

## 2. 根因

### 2.1 编辑器只按当前选点定位目标边

`JsonEditorWidget::showCurveEditor()` 用 `selectedNodeIds_` 解析 `curveEditRow_`；
面板已经打开时直接 `raise()` 返回，不会按新的选择重新定位。
起点/终点下拉框变化时只调用 `updateCurveEditorPreview()`，`curveEditRow_` 仍是旧值，
面板停留在“新建”状态。

### 2.2 预览边被当作新路线提交

新建状态通过 `JsonMapService::previewEdge()` 把预览边**追加**到 service 文档，
而 `commitCurveEditor()` 以 `service_.document()` 作为最终文档，
于是预览边被真正写入，形成第二条同端点路线。

### 2.3 新建分支会删除同端点其它路线

`commitCurveEditor()` 的新建分支对 2 个端点也调用
`collapseNodeSequenceToCurve()`，该函数把同端点**正反两个方向**的边全部删除，
带属性的既有路线因此被静默清除。

### 2.4 属性继承来源不确定

`inheritCurveEdgeProperties()` 遇到多条同端点边时只取第一条遍历到的边，
不保证继承“带属性”的那一条。

## 3. 修复

### 3.1 按最终端点定位目标边

新增 `JsonEditorWidget::resolveCurveTargetRow()`：

- 只匹配 `from/to` 完全相同或完全反向的边；
- 端点楼层必须与当前楼层一致；
- 优先级依次为：正在编辑的边（`activeCurveEdge_`）→ 曲线边 → 属性最完整的边。

新增 `applyCurveEditorTarget()` / `loadCurveEditorControls()`：
一次完成目标边解析、端点回填、控制点/采样间距加载，统一被打开面板和端点下拉框复用。

### 3.2 面板已打开时重新定位

`showCurveEditor()` 不再直接 `raise()` 返回：

- 无新选择（工具栏点击）→ 保留当前编辑目标与控制点；
- 端点相同且解析结果一致 → 保留未确认的控制点调整；
- 端点或选择发生变化 → 重新解析目标边；命中已有边就是“编辑”，否则才是“新建”。

端点下拉框变化同样走 `applyCurveEditorTarget()`。

### 3.3 预览不再污染提交基线

`updateCurveEditorPreview()` 改为：

- 以 `curveEditBase_`（打开面板时的工作区文档快照）复制预览文档；
- 有目标行则替换该行，否则追加；
- 调用 `previewDocument()`，不再向 service 文档追加临时边。

预览文档只包含本次编辑涉及的目标边（正反两条单向路线时为两条），
取消/切换端点都不会留下残留。

### 3.4 提交原地修改

`commitCurveEditor()`：

- 基线改取 `workspace_.document()`（不含预览）；
- 先按正在编辑的边 ID 定位，再按最终端点解析，避免使用过期行号；
- 2 个端点：命中已有边时**原地修改**，只更新 `from/to/curve/sampleDistance`，
  ID、方向、名称、类型、速度、避障、扩展字段全部保留；未命中才新增一条；
- 多节点拟合才调用 `collapseNodeSequenceToCurve()`，保持原有“折线替换为曲线”行为；
- 提交/取消/重置后复位 `curveEditRow_`、`curveEditTemplate_`、`curveEditBase_`；
- 切换楼层时若曲线面板打开则先取消该编辑目标。

### 3.4.1 正反两条单向路径同步成曲线

`a→b`、`b→a` 两条 `ONE` 路线是同一条双向通路的常见表示。
新增 `complementaryReverseEdgeRow()`：定位另一条反向 `ONE` 边。

提交时若存在这样一对路线：

- 两条都写入曲线（只改 `curve`，各自保留原 ID、方向、名称、速度、避障与扩展字段）；
- 目标边按自己保存的方向写入控制点；若下拉框顺序与其相反，先把控制点倒序，
  避免顺带把 `ONE` 方向翻转后与原反向边形成同向重复；
- 反向边使用倒序控制点，几何与正向完全重合；
- 预览同样对两条边一起生成，编辑过程中就能看到两条方向都变成曲线。

没有反向 `ONE` 边时维持原有行为（按下拉框端点写入目标边）。

### 3.5 不再误删其它路线

`src/json/json_curve_fit.cpp`：

- `collapseNodeSequenceToCurve()` 的行为保持不变，但**只会在多节点拟合时被调用**；
  2 个端点的曲线编辑/直线转曲线不再经过折叠，因此不会再删除同端点的其它路线。
- `inheritCurveEdgeProperties()` 在多条同端点边中选择数据最完整的一条
  （曲线优先，其次名称、扩展字段、非默认类型、速度、可选属性）。

## 4. 验证

按要求本次**未启动**编辑器、RViz、roscore 或其它程序，验证方式为：

1. `catkin_make --pkg forklift_nav_deploy` 构建通过（`json_core_lib`、
   `json_ui_lib`、`forklift_nav_editor` 全部重新编译链接成功）。
2. 代码走查确认以下不变量：

| 检查点 | 结果 |
| --- | --- |
| 面板已打开分支不再无条件 `raise()` 返回 | 通过 |
| 端点下拉框变化会重新解析目标边并加载原控制点 | 通过 |
| 预览只生成一条目标边，不再追加到 service 文档 | 通过 |
| 提交基线为 `workspace_.document()`，不含预览边 | 通过 |
| 2 端点命中已有边时原地修改，不新增 | 通过 |
| 仅多节点拟合调用 `collapseNodeSequenceToCurve()` | 通过 |
| 折叠逻辑保持原样，2 端点编辑不再删除同端点其它路线 | 通过 |
| 属性继承优先选择带属性的边 | 通过 |
| 正反两条 ONE 路线一起写入曲线，各自保留方向与属性 | 通过 |
| 反向边控制点倒序，几何与正向重合 | 通过 |
| 提交/取消/重置/切楼层后曲线状态复位 | 通过 |

3. 兼容性：多节点拟合、直线转曲线、取消恢复、控制点拖拽四条既有路径的调用关系保持不变，
   仅目标边解析与提交基线发生变化。

## 5. 说明

- 历史已写入文档的同端点重复边不会自动删除，仍通过现有“重复路径”告警/清理对话框处理，
  避免误删不同属性。
- 曲线 ID 仍由 `nextEdgeId()` 分配；原地编辑时沿用原 ID。

# 点云图转 PNG 与去除多余点：功能需求及实现说明

> **更新提示（2026-12-20）**：当前源码已对 `pcd转png` 等实现作后续更新：保存位置和文件名可选择；转换改用完整 PCD，不再套用 20 万点加载上限或 2000 万像素／8192 单边显示出图上限；输出改为带当前画布底色和点云颜色的**不透明** RGB PNG，并同时内嵌 `ant_ui.world_rect_m` 与 `ant_ui.point_cloud_colors`。因此本文中涉及 `pcd转png` 的部分（含 7.2 节）已过时。最新导入侧契约见 [导入点云图功能需求与实现说明_Ubuntu复用版.md](导入点云图功能需求与实现说明_Ubuntu复用版.md)；其余内容请结合当前源码核对。

| 项目 | 内容 |
| --- | --- |
| 适用范围 | `ant_ui` 部署工具页：`pcd转png`、导入点云自动出图、橡皮擦去点、编辑点云图另存 |
| 文档性质 | 功能需求（第 3 节）＋ 现行实现说明（第 4 节），用于产品评审、研发交接和测试验收 |
| 代码基线 | 当前 ANT 工作区（2026-12-19） |
| 实现状态 | 主链路均已实现；橡皮擦入口默认隐藏，需配置开启，详见 5.1 |

> 阅读约定：本文的“应／必须”是验收口径；“现行实现”描述代码当前行为。自动筛选点与手工擦除点是两个互补能力：前者决定“哪些高度层的点进入点图”，后者决定“已生成的点图里再擦掉哪些像素”。

## 1. 背景与目标

原始 PCD/PLY 点云信息完整但体量大，且包含地面、天花板、高架和离群点，不适合直接作为俯视地图底图，也不便于人工清理。现行方案把点云转成只保留目标高度带内点的俯视点图，并允许在画布上擦掉仍然多余的像素。

目标如下：

1. **可转换**：把一份本机 PCD 稳定地转成 PNG，不依赖是否打开地图；成品放回原数据所在坐标系，可单独再次导入。
2. **可筛选**：导入点云后自动去掉非有限值、地面点和过高点，只保留固定高度带内的点。
3. **可精修**：对已生成的点图用圆形笔刷手工去除多余点像素，支持逐笔撤销，且不损坏源 PCD、原始图片和地图数据。
4. **可回用**：把编辑结果另存为透明 PNG，并同时记录世界坐标，可再次导入继续编辑。

## 2. 范围与产物口径

| 场景 | 入口与触发 | 输入／输出 | 写盘 | 关键边界 |
| --- | --- | --- | --- | --- |
| `pcd转png` | 部署工具页 ›「地图」分组 › `pcd转png` | 本机 `.pcd` → PCD 同目录、同主文件名的 `.png` | 只写 PNG | 不写 JSON、不导入画布、不改相机；世界矩形内嵌在 PNG 中 |
| 导入后自动出图 | 「导入点云」成功加载 PCD/PLY 后 | 当前楼层点云 → 内存中的透明 RGBA 点图图层 | 不写文件 | 使用固定高度带；结果只贴到画布 |
| 橡皮擦去点 | `deployment.show_eraser=true` 后，点击「橡皮擦」并在图上按住左键拖动 | 当前楼层的 RGBA 点图 → 同图层像素变化 | 不写文件 | 只改内存图层；不是修改原始点云点列表 |
| 保存编辑点云图 | 地图保存成功后，当前楼层存在 `userModified` 图层 | 最上层编辑图层 → 用户选择的 PNG ＋ 同名 JSON | 写 PNG 和 JSON | 先保存地图再询问；取消或失败不回滚地图 |
| 「导出点云」（对照项） | 「地图」分组 ›「导出点云」 | 当前画布可见范围及叠加物 → 一张场景 PNG | 写 PNG | 是地图快照，不是点图编辑结果的保存入口，不能替代上一行 |

为避免口径混淆，本文所称的“点云图转 PNG”对应 `pcd转png`；“去除多余点”包含**自动筛选**和**橡皮擦手工去点**两部分。

## 3. 功能需求

需求编号用于验收追踪。除非特别说明，“点像素”均指点图中 `alpha != 0` 的像素。

### 3.1 `pcd转png`：独立把 PCD 转成 PNG

- **FR-CONV-01 独立入口**
  - 部署工具页「地图」分组内，在「导出地图」之后提供 `pcd转png` 按钮；默认文案为 `pcd转png`，可由 `deployment.button_pcd_to_png` 改显示名称，不改变转换规则。
  - 入口不要求先打开地图、也不要求先导入点云；仅在本转换任务进行中禁用，结束后恢复可用。

- **FR-CONV-02 输入、输出与覆盖**
  - 文件选择器只接受本机存在的 `.pcd` 文件；取消选择直接返回，路径不存在或后缀不是 `.pcd` 时不得开始转换，并给出中文提示。
  - 输出固定为源 PCD **同目录、同主文件名**的 `.png`：`<name>.pcd` → `<name>.png`，不提供自定义输出路径。
  - 目标 PNG 已存在时必须先确认覆盖，确认框默认选择“否”。取消后保留原 PNG 原样，不启动转换。
  - 一次转换只写这一张 PNG，**不生成同名 JSON**；源 PCD 不被改写。

- **FR-CONV-03 过滤规则与坐标变换**
  - 在转换副本上读取并应用 PCD 同目录 `map_transforms.yaml` 中与该文件名匹配的显示变换（平移、旋转）；变换只影响输出坐标，不回写 PCD，也不要求地图已打开。
  - 丢弃 XYZ 非有限的点；以固定地面 `Z = 0` 执行过滤：`z <= 0.10 m` 视为地面并剔除，剩余点只保留 `z <= 0.40 m` 的点。最终保留区间为 **`0.10 m < z <= 0.40 m`**，边界值必须是“下界排除、上界包含”。
  - 若过滤后没有任何可画的保留点（例如只有地面、全部过高或没有有效 XYZ），本次转换必须失败并给出原因，不得生成空白 PNG 或用空结果覆盖旧 PNG。

- **FR-CONV-04 点图像素语义与自包含坐标**
  - PNG 像素内容为 RGBA8888：背景完全透明 `(0,0,0,0)`，每个保留点画成 1 个白色不透明像素 `(255,255,255,255)`。落在同一栅格单元内的多个保留点合并为一个点像素，`occupied_pixels` 统计的是不透明像素数，不是原始点数。
  - 世界矩形定义为 `[originX, originY, widthPx × resolution, heightPx × resolution]`，`(originX, originY)` 是图像左下角的世界坐标；图像向右为 `+X`、向上为 `+Y`，像素行向下。
  - 把上述世界矩形写入 PNG 标准 `tEXt` 文本块 `ant_ui.world_rect_m`，值为紧凑 JSON 数组 `[x,y,w,h]`。该文本块必须位于首个 `IDAT` 之前，并在提交文件前读回核对。
  - 只选择这张 PNG 导入时，应能仅凭内嵌 `ant_ui.world_rect_m` 还原到转换时点云所在的世界范围，无需同名 JSON；同目录恰好残留的同名 JSON 不应把该 PNG 带偏。

- **FR-CONV-05 分辨率与尺寸上限**
  - 默认 `0.05 m/px`、四周各留 `1.0 m` 空白；图像像素总数上限 `20,000,000`，单边上限 `8192 px`。
  - 默认参数放不下时，允许把分辨率**调大**（单位米/像素变大、图像变粗）以同时满足两项上限，且向上的分辨率结果按 `0.001 m/px` 粒度取整；不得把分辨率降到默认值以下。世界矩形必须按最终实际采用的分辨率换算。
  - 采用 `maxCells=0` 的旧灰度导出路径不属于本入口，不在本文验收范围内。

- **FR-CONV-06 异步、原子写盘与无副作用**
  - PCD 解析与栅格转换在后台执行，不阻塞 GUI。转换进行中同一入口只允许一个任务，旧任务的迟到回调不得覆盖新结果。
  - PNG 先在内存完成编码、插入并校验内嵌坐标，再通过 `QSaveFile` 原子提交。发生读取失败、过滤后为空、内存不足、编码失败或写盘失败时，不得留下半截文件，也不得覆盖既有 PNG。
  - 成功后在状态栏／日志给出输出路径、像素尺寸、实际分辨率和保留点数；失败给出中文原因。无论成功或失败，都不得改变当前地图、已导入点云或点图图层、相机位置和当前画布内容，也不得自动把结果导入当前地图。

### 3.2 导入后自动出图：自动去除高度带之外的点

- **FR-AUTO-01 固定筛选口径**
  - 导入点云后自动生成当前楼层的点图，使用与 FR-CONV-03 相同的固定高度带：丢弃 XYZ 非有限点，剔除 `z <= 0.10 m`，只保留 `0.10 m < z <= 0.40 m`。该规则为固定业务常量，不提供界面参数，也不受 `pcd转png` 的独立任务影响。
  - 当前图像的外包范围由**所有有效有限 XYZ 点**的 XY 包络决定，而不是只由保留下来的点决定。因此被过滤掉的离群点不会变成可见点像素，但仍可能撑大图像并触发分辨率调大，这是现行实现的明确边界（见 7.1）。

- **FR-AUTO-02 只生成内存图层**
  - 输出为当前楼层的透明背景 RGBA 点图：白点为保留点、其余透明；以 `worldRect` 按世界坐标贴到画布，`userModified=false`，并记录来源名称。
  - 自动出图本身**不写任何 PNG、JSON 或 PCD**；原 PCD、地图 JSON、已有图片均保持不变。导入的点云原始数据仍保留在内存中，供统计、重新生成和后续转换使用。
  - 成功后该楼层在「自动／导入」来源下用点图替代原始点云显示；其他楼层的数据与图不受影响。若已有有效点图且未被编辑，新导入对应楼层会替换该楼层数据并重新生成。

- **FR-AUTO-03 异步、只应用当前有效结果**
  - 每个楼层按队列在后台生成，当前楼层优先。只有同时满足“仍是该楼层最新请求、点云数据仍可用、图层没有被用户编辑”的结果才可以应用到画布；过期结果、已删除楼层的回调和被编辑后的迟到结果必须静默丢弃。
  - 生成失败时保留／回退为原始点云显示，并在状态栏或日志给出中文原因；不得写入任何文件。

- **FR-AUTO-04 保护用户编辑成果**
  - 当前楼层一旦存在 `userModified=true` 的图层，后续自动出图请求必须跳过该楼层，显示变换变化也不得自动覆盖已擦除的图。
  - 用户**显式重新导入 PCD** 属于重新加载，可以按新数据重建该楼层图层；这不算自动覆盖。
  - 橡皮擦的真实擦除（以及擦除后的撤销）应保持 `userModified=true`；“没有擦到任何像素”的点击不改变原状态。

### 3.3 橡皮擦：手工去除多余点

- **FR-ERASE-01 入口、显隐与可用性**
  - 橡皮擦受 `deployment.show_eraser` 控制：**当前默认 `false`，即入口隐藏**；在生效的 `ant_ui.json` 的 `deployment` 段设为 `true` 并重启后，「地图」分组显示「橡皮擦」。按钮文案可用 `deployment.button_eraser` 覆盖，默认 `橡皮擦`。
  - 入口为可勾选的 `MenuButtonPopup`：主区域进入／退出橡皮擦模式，右侧箭头打开笔刷菜单，菜单含小／中／大、撤销上一笔、退出。
  - 只有当前楼层存在有效且带 alpha 的导入点图／自动出点图，并且点云来源处于可显示导入内容的状态（不是隐藏或外部来源）时才能启用；否则按钮禁用，点击主区域给出提示。切换楼层、切换来源、图片失效或被重新生成后，若不再满足条件应自动退出。

- **FR-ERASE-02 笔刷、命中与坐标换算**
  - 笔刷为屏幕半径 `6 / 12 / 24 px` 三档，默认中档 `12 px`；切换后当前笔刷和光标提示同步更新。
  - 在点图范围内按左键开始一笔：从光标下由上层到下层选择第一个满足“有效图层、带 alpha、世界矩形有效、光标位于矩形内”的图层。点在所有点图范围外不得擦除，也不得穿透触发站点选择／框选。
  - 屏幕笔刷半径经 `screenToWorld`、图层 `worldRect` 和图像尺寸换算成图像像素半径。俯视正交下应为精确圆，透视投影下允许近似；笔刷覆盖区域外的像素不得改变。
  - 按住左键拖动期间必须在相邻鼠标位置之间插值补圆，避免快速拖动留下断点；单个圆内 `alpha != 0` 的像素全部清为 `(0,0,0,0)`，不做半透明羽化。

- **FR-ERASE-03 即时预览、提交与状态**
  - 拖动过程中只更新受影响脏矩形的局部纹理，使点立即消失，不要求松开鼠标才可见；操作中工作副本与已提交图层隔离，失败或没有变化时不得留下半擦除状态。
  - 松开左键（或指针离开画布等终止事件）后，有像素变化才提交：整图回写、`userModified=true`、`revision` 递增并刷新画布纹理。擦到点后在状态栏／日志报告擦除的像素数并明确“仅画布内存，PCD／原图未修改”；仍在橡皮擦模式，方便连续擦除。
  - 仅按下、拖动经过透明区等没有改变任何点像素的操作不产生提交，也不得把原本未修改的图层变成已修改，不产生撤销记录。

- **FR-ERASE-04 逐笔撤销**
  - 橡皮擦激活时，菜单「撤销上一笔擦除」或 `Ctrl+Z` 按倒序撤销当前楼层的上一笔，恢复该笔覆盖过的像素（包括被擦掉的点）并整图提交；每笔撤销只回退一笔，不做 redo。
  - 每个楼层最多保留最近 20 笔可撤销记录；更早的自动丢弃。图层被重新生成／删除后，其失效记录不得再被撤销；此时应提示原图层已不存在。
  - 撤销成功后 `userModified` 仍为 `true`（仍视为用户编辑过，继续受 FR-AUTO-04 保护），`revision` 递增。

- **FR-ERASE-05 数据边界**
  - 橡皮擦只改当前楼层的**内存点图像素**：不写 PCD、PNG、JSON，不重新运行 pcd2grid，不修改原始点云、原始 PNG、地图 JSON，也不移动相机或改变 `worldRect`。
  - 去点粒度是栅格像素，不是原始 3D 点：多个原始点落在同一像素时共用一个点像素，擦掉它等于去掉这些点在该像素上的显示证据，不能只擦其中某一个原始点。需要恢复时只能撤销，或重新导入 PCD／原始点图。

- **FR-ERASE-06 输入隔离与退出恢复**
  - 橡皮擦激活时，画布左键按下／移动／松开／双击由擦除逻辑消费，不落到站点选择、框选等工具；滚轮和中／右键保留原行为。
  - 橡皮擦激活期间，工具原有的撤销／取消以及会冲突的编辑快捷键（`W/A/S/D`、数字 `1`–`4`、`P` 等）必须让位；`Ctrl+Z` 改为撤销上一笔，`Esc` 退出橡皮擦。退出或被自动取消后恢复原有快捷键和光标。

### 3.4 保存编辑点云图：把去掉点后的结果落盘

- **FR-SAVE-01 触发时机**
  - 在工具栏「保存」／`Ctrl+S`、「另存为」（`Ctrl+Shift+S`）以及需要写回保存的切换来源分支等地图保存成功后，如果**当前楼层**存在 `userModified=true` 的有效图层，才询问是否另存编辑点云 PNG。
  - 必须在**地图 JSON 已落盘、车体目标（若适用）已写回、保存结果状态已发布之后**才弹出 PNG 另存对话框；不得先弹 PNG 对话框挡住保存结果。地图保存失败不弹此对话框。
  - 未编辑过点图（没有 `userModified` 图层）时不弹；编辑图只在其他楼层时也不弹，只写操作日志提示切回该楼层后再保存。

- **FR-SAVE-02 对象、默认名称与路径**
  - 只导出**当前楼层最上层**满足 `isValid()`、`userModified=true`、图像非空的图层；不合并其他楼层或其他图层，不修改图层本身。
  - 默认目录为程序可执行文件所在目录；默认文件名为 `<地图／压缩包基名>_F<楼层>_edited.png`（无楼层号时楼层标签为「全部楼层」）。用户可在文件对话框改目录和文件名；未写 `.png` 后缀时自动补齐。

- **FR-SAVE-03 输出内容与配套坐标**
  - 把所选图层的 RGBA 图像像素原样写入 PNG：保留透明背景、白点不透明、已擦除像素为全透明；经 `QSaveFile` 原子提交，写盘失败不得留下半截 PNG。
  - 在 PNG 同目录写同主文件名的 `.json` 坐标文件。至少包含 `origin_lower_left_xy_m`、`resolution_m_per_pixel`（= `worldRect.width / image.width`）、`width_px`、`height_px`、`size_m`、`image`、`occupied_pixels`、`schema_version` 等字段。
  - **与 `pcd转png` 的差别**：编辑图另存不向 PNG 内嵌 `ant_ui.world_rect_m`，而依赖同名 JSON 定位；`pcd转png` 则只写内嵌坐标的 PNG、不写 JSON。两条产物的坐标载体不得混用为同一约定。

- **FR-SAVE-04 取消／失败与地图保存互不影响**
  - 取消另存、PNG 写盘失败或坐标为 JSON 写入失败都**不得回滚已经完成的地图保存**，不得重复弹出另存对话框；结果只追加到状态栏／日志，并明确是「已跳过」还是失败原因。
  - PNG 已成功写出但同名 JSON 写入失败时，PNG 保留并告知坐标 JSON 写入失败；不得把 JSON 失败误报为完全成功，也不得删除已写好的 PNG。

- **FR-SAVE-05 可回用与保存边界**
  - 保存出的 PNG＋同名 JSON 必须能通过「导入点云」再次导入，恢复成当前楼层透明 RGBA 点图并继续擦除；PNG、JSON、原 PCD、地图 JSON 均不被回写。
  - 擦除结果在另存前只存在内存中；保存地图压缩包本身不包含编辑点图，不会自动带入新地图。若未另存就关闭程序，编辑结果不保留；再次保存地图时若编辑图层仍在，仍可再次选择另存位置。

## 4. 实现说明

### 4.1 模块分工

| 模块 | 代码位置 | 职责与关键入口 |
| --- | --- | --- |
| 栅格转换核心接口 | [point_cloud_grid_export.h](src/ant_ui/include/ant_ui/view/point_cloud_grid_export.h)、[point_cloud_grid_export.cpp](src/ant_ui/src/view/point_cloud_grid_export.cpp) | `PointCloudGridOptions`、`pointCloudDisplayGridOptions()`、`fitPointCloudGridOptionsToExtent()`、`buildPointCloudGrid()`、`savePointCloudPngWithWorldRect()`、`parsePointCloudPngWorldRect()`、`pointCloudGridWorldRect()` |
| 后台转换线程 | [point_cloud_grid_export_worker.h](src/ant_ui/include/ant_ui/view/point_cloud_grid_export_worker.h)、[point_cloud_grid_export_worker.cpp](src/ant_ui/src/view/point_cloud_grid_export_worker.cpp) | `QThread::run()` 只做 CPU 转换并发出 `exportFinished(ok, error)`；`pcd转png` 和自动出图共用 |
| 上游栅格算法 | [convert.cpp](src/ant_ui/third_party/pcd2grid/src/convert.cpp)、[ground.cpp](src/ant_ui/third_party/pcd2grid/src/ground.cpp)、[raster.cpp](src/ant_ui/third_party/pcd2grid/src/raster.cpp) | 有限值筛选、固定地面／高度上限过滤、XY 栅格化、PNG 元数据的来源；第三方代码不修改 |
| 图层模型 | [map_image_layer.h](src/ant_ui/include/ant_ui/view/map_image_layer.h) | `MapImageLayer`、`id`／`revision` 版本契约、`touch()`、深拷贝 `duplicateMapImageLayer()` |
| 橡皮擦 | [raster_eraser.h](src/ant_ui/include/ant_ui/tool/raster_eraser.h)、[raster_eraser.cpp](src/ant_ui/src/tool/raster_eraser.cpp) | 屏幕到图像坐标换算、圆形像素擦除、拖动插值、局部补丁、每楼层撤销历史 |
| 页面交互与收口 | [json_editor_page.cpp](src/ant_ui/src/tool/json_editor_page.cpp) | `convertPcdToPng()`、`finishPcdToPngConversion()`、`schedulePointCloudImage()`、`startPointCloudImageWorker()`、`finishPointCloudImageWorker()`、`setEraserActive()`、`eventFilter()`、`saveEditedPointCloudImage()`、`finishSaveSuccessAndPromptImage()` |
| 画布图层存取／纹理 | [rviz_embed_widget_compat.cpp](src/ant_ui/shims/tool_shim/rviz_embed_widget_compat.cpp)、[gl_map_view.cpp](src/ant_ui/src/view/gl_map_view.cpp) | 按楼层保存 `QMap<int, QVector<MapImageLayer>>`；`updateImportedPointCloudImage()` 整图提交，`updateImageLayerPatch()` 局部更新纹理，`pointCloudForExport()` 提供导入点云的完整显示副本 |
| 自动化用例 | [point_cloud_grid_export_test.cpp](src/ant_ui/test/unit/point_cloud_grid_export_test.cpp)、[json_editor_page_test.cpp](src/ant_ui/test/gui/json_editor_page_test.cpp)、[point_cloud_grid_export_smoke.cpp](src/ant_ui/test/qmake/point_cloud_grid_export_smoke.cpp) | 转换、过滤、世界矩形、自适应分辨率、橡皮擦、保存另存和冒烟验证 |

### 4.2 关键数据结构与参数

`MapImageLayer` 的字段约定：

```text
id            图层身份，0 无效；像素修改与纹理上传按 id 对应
revision      图像版本；像素改动后 touch() 使其递增，视图据此重传纹理
image         QImage，点图固定为 RGBA8888；白点不透明、背景透明
worldRect     (x=左边界, y=下边界, w=米, h=米)，与点云显示变换解耦
userModified  是否被擦除等人工编辑过；自动出图与另存的判断依据
sourceLabel   来源文件名或“导入点云”，用于日志展示
```

`pointCloudDisplayGridOptions()` 生成的显示／转换参数固定为：

| 参数 | 值 | 含义 |
| --- | --- | --- |
| `resolution` | `0.05 m/px` | 默认分辨率，只可被自适应逻辑调大 |
| `padding` | `1.0 m` | 点云范围四周留白 |
| `maxCells` | `20,000,000` | 最大像素／栅格单元数 |
| `fixedGround` / `groundZ` | `true` / `0.0 m` | 固定地面高度为 Z=0 |
| `groundThreshold` | `0.10 m` | 地面判定高度，`z <= 0.10 m` 被剔除 |
| `hasMaxHeight` / `maxHeight` | `true` / `0.40 m` | 保留点的相对地面高度上限 |
| `transparentPoints` | `true` | 输出透明背景 RGBA 点图而非旧灰度障碍栅格 |

随后调用 `fitPointCloudGridOptionsToExtent(cloud, options, 8192)`，同时校验像素总量和单边上限，最后才进入 `buildPointCloudGrid()`。

### 4.3 转换与过滤流水线

```text
读取 PCD / 导入点云（按需先对转换副本应用 map_transforms.yaml）
  → 丢弃 XYZ 任一非有限的点
  → 固定地面过滤：z <= 0 + groundThreshold(0.10) 判为地面并丢弃
  → 高度上限过滤：对剩余点仅保留 z <= 0 + maxHeight(0.40)
  → XY 栅格化：u = floor((x - originX) / resolution)
                v = height - 1 - floor((y - originY) / resolution)
  → 保留点所在像素置为 (255,255,255,255)；其余像素为 (0,0,0,0)
  → 若 occupiedPixels == 0，转换失败；否则产出 QImage、summary、metadataJson
```

要点：

- 分数高度带由两个过滤条件叠加得到：`0.10 m` 属于地面，`0.40 m` 仍属于保留上限，实际效果是 `0.10 m < z <= 0.40 m`。
- `removeGround()` 的栅格范围点仍传入全部有限点 `valid`（不是只传 `obstacles`），所以图像范围由过滤前的 XY 包络决定；离群点仍可能影响尺寸与自适应分辨率。
- 栅格化完成后，点图模式强制 `minPoints=1`，即每个保留点单元至少画 1 个点像素；多个保留点在同一栅格单元合并成一个白点，`summary.projectedPoints` 是保留点数，`summary.occupiedPixels` 是不透明像素数。
- `pcd转png` 写入路径为 `savePointCloudPngWithWorldRect()`：先 `QImage` 编码为 PNG 字节，在首个 `IDAT` 前插入 `tEXt` 块并读回核对，最后 `QSaveFile` 提交；它不走 `savePointCloudGrid()`（后者才会顺带写 JSON）。
- 自动出图通过 `PointCloudForExport()` 取导入点云（若没有抽稀副本则取原始副本）并应用显示变换，结果作为 `MapImageLayer` 经 `setImportedPointCloudImage()` 放入楼层；不调用任何文件写入函数。

### 4.4 橡皮擦内部流程

1. **开始一笔**：`RasterEraser::begin()` 从 `importedPointCloudImages(floor)` 从后往前选最上层可用 RGBA 图层，复制为 `working_`；按 `id` 暂存并调用 `updateImportedPointCloudImage()` 锁定 `userModified=true`。同时在 `view_->screenToWorld()` 与 `worldRect` 间换算：

   ```text
   fx = (world.x - rect.x) / rect.width
   fy = (rect.y + rect.height - world.y) / rect.height
   imagePos = (fx * image.width, fy * image.height)
   ```

2. **擦除与预览**：`eraseCircle()` 检查像素中心到圆心的距离 `dx² + dy² <= r²`，命中即写 `(0,0,0,0)`；`eraseSegment()` 以 `max(1, r * 0.5)` 为步长在前后鼠标位置间插值补圆，对脏矩形记录擦除前图像，并调用 `IMapView::updateImageLayerPatch(id, after, topLeft)` 做局部纹理更新。
3. **提交**：`finish()` 确认目标图层仍在后，把 `working_` 写回、`userModified=true`、`touch()`（`revision++`），再 `updateImportedPointCloudImage()` 整图上传；若 `changed_` 为假且原本未修改，则恢复 `userModified=false` 且不入撤销栈。
4. **撤销**：每笔按脏矩形保存擦除前的 RGBA 像素到 `undoByFloor_[floor]`，后进先出，最多 20 条；`undoLast()` 逐块把 `before` 写回并同样 `touch()`＋整图提交。单笔补丁数上限 `2048`，单块脏区面积上限 `4,194,304 px`，超出时该笔仍擦除但不进入撤销记录；图层不存在的历史会被 `pruneUndoHistory()` 丢弃。

屏幕笔刷半径换算由 `imageRadiusForScreen()` 完成：在光标处分别取横向／纵向 `radiusPx` 偏移得到两个世界距离，换算为图像像素后取均值并限制在有效范围内。

### 4.5 保存链路的实际收口

```text
地图保存成功
  → finishSaveSuccessAndPromptImage(baseStatus)
      1) status(baseStatus)                       // 先发布保存结果
      2) saveEditedPointCloudImage(&detail)       // 再询问并另存编辑点图
           → 当前楼层找最上层有效且 userModified 的图层
           → 无则返回（若其他楼层有，只写日志）
           → 选择路径（默认 exe 目录/<base>_F<floor>_edited.png）
           → QSaveFile + QImageWriter 写 PNG
           → 同目录同主名 .json：QSaveFile 写坐标元数据
      3) 把 detail 追加回状态文案
```

PNG 写入使用图层的 `image` 原始像素，不做重新过滤、不重跑 pcd2grid；JSON 的 `origin_lower_left_xy_m` 取自 `layer.worldRect`，分辨率取 `worldRect.width / image.width`，因此另存图即使之前已擦除部分像素，世界定位仍与图层原来放置位置一致。

## 5. 配置、默认值与固定限制

### 5.1 用户可配置项

以下键位于实际生效的 `ant_ui.json` 的 `deployment` 段（示例文件：[ant_ui.json](src/ant_ui/ant_ui.json)）；标注“重启生效”的键修改后需重启程序。

| 配置键 | 默认值 | 作用 |
| --- | --- | --- |
| `show_eraser` | `false` | 是否显示「地图」分组里的橡皮擦入口。默认隐藏（功能、菜单、撤销代码保留）；设为 `true` 才显示。改完重启生效 |
| `pointcloud_image_import_format` | `1` | 点云图导入格式：`1`（默认）= 只接收由 `pcd转png` 生成的 PNG（必须同时内嵌 `ant_ui.world_rect_m` 与 `ant_ui.point_cloud_colors`），PCD/PLY、JSON、其他图片格式与普通 PNG+JSON 均拒绝；`0` = 现有逻辑。非法值告警回退 `1`，改完重启生效。详见 [导入点云图功能需求与实现说明_Ubuntu复用版.md](导入点云图功能需求与实现说明_Ubuntu复用版.md) 顶部说明 |
| `button_pcd_to_png` | `pcd转png` | `pcd转png` 按钮文案；空串／缺键回退默认值，只改名称，不改转换规则和输出位置 |
| `button_eraser` | `橡皮擦` | 橡皮擦按钮文案；空串／缺键回退默认值 |

`display.pointcloud_decimation`（默认 `5`）只影响**实时点云在画布上的显示抽稀**，不是点图高度带参数，也不被 `pcd转png` 独立转换或橡皮擦读取。自动出图优先取导入时保留的未按该参数抽稀的副本。

### 5.2 代码中的固定值

| 项目 | 当前值 | 说明 |
| --- | --- | --- |
| 固定地面 Z | `0.0 m` | `kPointCloudDisplayGroundZ`，不可在界面调整 |
| 去地面阈值 | `0.10 m` | `kPointCloudDisplayMinHeightM`，`z <= 0.10` 排除 |
| 高度上限 | `0.40 m` | `kPointCloudDisplayMaxHeightM`，`z <= 0.40` 保留 |
| 默认分辨率／留白 | `0.05 m/px`／`1.0 m` | 仅允许按上限调大分辨率 |
| 自动出图与 `pcd转png` 上限 | `20,000,000 px`／单边 `8192 px` | 超出时由 `fitPointCloudGridOptionsToExtent()` 自适应 |
| 橡皮擦笔刷半径 | `6 / 12 / 24` 屏幕 px | 默认 `12` |
| 每楼层擦除撤销 | 最近 20 笔 | 无 redo |
| 单笔撤销保护上限 | 2048 个补丁／单块 4,194,304 px | 超过后该笔只擦除、不记录撤销 |

## 6. 验收场景与自动化覆盖

### 6.1 建议的核心验收场景

| 编号 | 场景与输入 | 通过标准 |
| --- | --- | --- |
| AC-01 | 构造同时含 `z=0、0.05、0.10、0.11、0.20、0.40、0.41 m` 点的 PCD，并让两个保留点落入同一栅格；运行 `pcd转png` | 仅 `0.10 m < z <= 0.40 m` 的点产生像素（`0.10` 剔除、`0.40` 保留）；`z <= 0.10 m` 的地面点和 `z > 0.40 m` 的过高点均不出现；同格两点只计 1 个点像素；PNG 背景 alpha=0、点为白色不透明 |
| AC-02 | PCD 同目录有平移＋旋转的 `map_transforms.yaml`，且当前未打开地图；执行 `pcd转png` | 输出到同目录同名 PNG，无同名 JSON；`ant_ui.world_rect_m` 与变换后的点云包围范围一致；PNG 单独导入后落位正确；画布相机、已导入图层与当前地图未变化 |
| AC-03 | 目标 PNG 已存在；分别取消覆盖、使源文件无法解析、使过滤后无保留点 | 取消时旧 PNG 字节不变且不启动转换；失败不产生半截文件、不覆盖旧 PNG，按钮恢复可用并给出中文原因 |
| AC-04 | 导入含地面／高架／空值的点云；再切换显示变换；最后显式重导 PCD | 自动生成透明内存点图且不写文件；过滤效果同 AC-01；失败时回退显示点云；未编辑图层在变换后可重建；显式重导可替换当前楼层 |
| AC-05 | 启用橡皮擦，选不同笔刷按住左键拖过点图，再按 `Ctrl+Z`；重复无效点击；切换楼层至无图楼层 | 拖动中像素即时消失，一笔内无断点；松开后 `userModified=true`、`revision` 递增并报擦除像素数；撤销完整恢复该笔；无效点击不产生提交；无可用图层时退出并禁用，快捷键与光标恢复 |
| AC-06 | 对自动出图的点图擦除后保存地图；在另存对话框选自定义路径；随后仅用保存出的 PNG＋JSON 再次导入 | 地图状态先发布、随后才弹另存；PNG 保留透明底且与图层像素一致；JSON 与 PNG 同目录同主名且能恢复 `worldRect`；重新导入后可继续擦除 |
| AC-07 | 擦除后保存地图但在 PNG 另存对话框点取消；再制造 PNG 写盘失败；另测只编辑其他楼层后保存当前楼层 | 取消／失败不回滚已保存地图、不重复弹窗并给出明确提示；当前楼层无编辑图层、仅其他楼层有编辑图层时不弹另存，后者只在日志提示 |

### 6.2 现有自动化用例（代码中已具备）

| 测试程序／文件 | 相关用例（GTest 名或冒烟断言） | 覆盖重点 |
| --- | --- | --- |
| `ant_ui_point_cloud_grid_test` / [point_cloud_grid_export_test.cpp](src/ant_ui/test/unit/point_cloud_grid_export_test.cpp) | `PointCloudGridExport.TransparentPointImageDrawsOnlyRetainedPoints`、`DisplayBandKeepsOnlyPointsInsideTenToFortyCm`、`DisplayOptionsUseFixedGroundBand`、`FitsOptionsToExtentAndLimits`、`ConvertsSummaryToWorldRect` | 固定高度带、透明点像素、白点与透明底、世界矩形、自适应分辨率及上限 |
| `ant_ui_json_page_test` / [json_editor_page_test.cpp](src/ant_ui/test/gui/json_editor_page_test.cpp) | `JsonEditorPage.PcdToPngRoundTripsPlacementWithoutChangingCanvas` | `pcd转png` 只写 PNG、无 JSON、内嵌坐标、单独导入原位落位、取消覆盖、画布不变 |
| 同上 | `JsonEditorPage.EraserActionBrushMenuAndAvailability`、`JsonEditorPage.EraserDragErasesAndUndoRestores`、`JsonEditorPage.EraserAndExportImageVisibilityFollowConfig` | 橡皮擦入口显隐、可用性、笔刷菜单、拖动擦除、撤销、`userModified`／`revision`、快捷键让位、配置默认值 |
| 同上 | `JsonEditorPage.SaveAlsoWritesEditedPointCloudImage`、`JsonEditorPage.SaveEditedPngWritesSidecarForReimport`、`JsonEditorPage.SaveAsPromptsEditedPointCloudImage`、`JsonEditorPage.FileScopeSwitchPromptsEditedPointCloudImage`、`JsonEditorPage.SaveDoesNotPromptWithoutEditedPointCloudImage` | 先地图状态后另存对话框、默认文件名和目录、透明像素、同名 JSON 与回导、保存路径覆盖、无编辑不弹窗 |
| `point_cloud_grid_export_smoke` / [point_cloud_grid_export_smoke.cpp](src/ant_ui/test/qmake/point_cloud_grid_export_smoke.cpp) | 无 GTest 的合成点云断言；可选传入 PCD | 转换核心、世界矩形、图层拷贝、上限与点图冒烟 |

> 上表是现有测试代码中的用例清单，不代表本次仅编写本文档时重新执行测试的结果；发布验收应复跑对应测试程序并留存记录。

## 7. 边界、非目标与待确认口径

### 7.1 已知边界（现行实现）

1. **自动筛选后图像范围不收缩**：栅格范围取全部有限 XYZ 点的 XY 包络，离群点虽然不会成为白点，仍可撑大 PNG 并触发分辨率调大。若业务要求“去掉离群点后输出范围也随之缩小”，需另行改动并补回归测试。
2. **去点是栅格级的**：橡皮擦清除的是像素 alpha，不是原始点云的点索引；同像素多点不可单独擦除，且另存后的 PNG 不能恢复原始 3D Z 信息。
3. **橡皮擦入口默认隐藏**：`deployment.show_eraser` 默认 `false`，验收手工去点前必须先在生效的 `ant_ui.json` 中改为 `true` 并重启。
4. **无 redo，无图层整体移动／复制的界面入口**：数据模型的 `duplicateMapImageLayer()`、`worldRect` 与 `id/revision` 已预留，当前可用的编辑是擦除、逐笔撤销及另存。
5. **编辑图不进地图压缩包**：保存地图不会把点图嵌入地图 JSON／zip；点图只在内存中，必须通过“保存后的编辑点云 PNG 另存”得到独立 PNG＋JSON。当前楼层多图层时只另存最上层的一个。
6. **两条 PNG 的坐标载体不同**：`pcd转png` 仅写内嵌 `ant_ui.world_rect_m`，不写 JSON；编辑另存仅写同名 `.json`，不写内嵌坐标。后续若改成统一格式，应同步修改导入优先级和验收用例。

### 7.2 需产品确认的一处实现口径：`pcd转png` 的 20 万点加载上限

README 对 `pcd转png` 的表述为使用“完整点云（不抽稀）”，但现行调用链是 `JsonEditorPage::convertPcdToPng()` → `PointCloudWorker::loadFile(..., "pcd")` → `loadPointCloudData(data, "pcd")`，而 `loadPointCloudData()` 的默认参数是 `maxPoints = 200000`；超过 20 万点的 PCD 会先做体素降采样（`+voxel`），再进入固定高度带转换。也就是说：

- 对不超过 20 万点的输入，转换使用文件中的全部点；
- 对超过 20 万点的输入，现行代码不是逐点全量参与，而是先降采样再出图；这也不等同画布显示用的 `display.pointcloud_decimation` 等步长抽稀。

若“完整点云、不抽稀”是硬性验收条件，应把该入口改成不受 20 万点默认上限影响的读取路径（例如直接加载文件而不经带默认上限的 `loadPointCloudData`），并增加 **超过 20 万点** 的回归用例；在该口径确认或修正前，不建议把“任意点数均逐点全量参与”写成已满足的验收项。

## 8. 延伸阅读

- [点云栅格图层与后续编辑扩展.md](src/ant_ui/docs/点云栅格图层与后续编辑扩展.md)：图层模型、橡皮擦、保存另存编辑 PNG、PNG+JSON 导入的详细契约。
- [ant_ui README.md](src/ant_ui/README.md)：点云导入、`pcd转png`、导出点云、橡皮擦、配置项的完整说明。
- [pcd2grid README.md](src/ant_ui/third_party/pcd2grid/README.md)：地面过滤、栅格化和坐标公式的上游说明（以本仓实际调用参数为准，本文已写明显示转换固定值）。

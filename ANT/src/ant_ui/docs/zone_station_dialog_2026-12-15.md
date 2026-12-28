# 区域站点：半透明圆形闪烁与筛选窗口（2026-12-15 修订）

> **2026-12-22 增强**：列表同时展示 `node_group` 与 `polygon` 成员（不再排除
> `polygon`）；表头与单元格文字统一居中；子类型筛选补齐全部子类型并支持过滤
> 非 `GENERIC` 区域；新建区域支持 `GENERIC` 的避让区与 `WORKSPACE` 的工作区域/
> 暂存区；区域成员类型按选择方式自动判定（Ctrl 拖框选中 ≥ 3 个站点为
> `polygon`，其余为 `node_group`）。下文 §4 中“polygon 轮廓点不进入列表”等
> 描述为 2026-12-16 的历史行为。

> **2026-12-16 当前行为**：窗口改为按区域合并的三列列表（区域名称 / 区域类型 /
> 子类型），不再显示站点名称列，但搜索仍覆盖隐藏的站点 ID 与名称；子类型下拉除
> 「全部子类型」外仅保留「通用区域」（zone.type=GENERIC）和「关联区域」
> （subTypes 含 ZONE_RESTRICTED）；移除「高亮显示」开关，点击区域行即高亮该区域
> 全部站点，重新打开窗口不默认高亮；侧栏「区域站点」按钮直接打开窗口，不再有
> 「关联区域亮起 / 公共区域亮起 / 区域管理」快捷菜单。下文 §1–§4.1 为历史记录。

## 1. 需求

1. 「区域站点」高亮由放大红球改为**以站点为圆心的圆形区域**：默认半透明黑色、闪烁，
   颜色可调，写入 `ant_ui.json` 的 `display` 段。
2. 点击侧栏「区域站点」按钮后打开列表窗口：
   - 支持搜索；
   - 按**区域类型**与**子类型**（含通用区域的公共区域、关联区域等）筛选；
   - 下方四列展示区域名称、站点名称、区域类型、子类型；
   - 底部「高亮显示」开关：打开时让当前搜索/筛选结果在画布上闪烁；
   - 无搜索/筛选时默认全部区域站点闪烁，重新打开窗口恢复该默认状态。

界面绘制参考 `D:\ui\04\ANT\11\QtAntWidgets` 的 `AntScrollArea`、`AntBaseListView`、
`AntToggleButton`；本地不依赖参考工程源码、DesignSystem 或 QtSvg。

## 2. 客户端配置（`ant_ui.json` → `display`）

| 键 | 默认 | 说明 |
| --- | --- | --- |
| `zone_highlight_color` | `#000000` | 圆形区域颜色，支持 `#RRGGBB` / `#AARRGGBB` / 颜色名 |
| `zone_highlight_alpha` | `0.4` | 亮态不透明度（0.05–1.0）；暗态自动取亮态的 1/4，形成半透明闪烁 |
| `zone_highlight_scale` | `3.2` | 圆直径 = `zone_highlight_scale × station_size` |
| `zone_flash_period_ms` | `800` | 亮/暗态切换间隔（200–5000 ms） |

配置由 `ConfigStore` 读取；`ConfigStore` 缺键时同样回退以上默认值。修改配置文件后需重启
程序；设置窗口不暴露这些键。

> 现场备注（2026-12-15）：仓库里的 `ant_ui.json` 已被现场改为
> `zone_highlight_color=#FF0000`、`zone_highlight_scale=5`，本轮及打包均保留该值；
> 上表是源码内置默认值（缺键回退）。

## 3. 画布渲染

- 宿主 `JsonEditorPage::refreshZoneHighlight()` 用 `MarkerShape::TriangleList` 生成 64 段
  三角扇圆盘，圆心为站点 XY、圆面平行地面，略抬高 0.01 m 避免与地面共面闪烁；不再使用
  `Sphere` 高亮球。
- 圆盘写入独立的 `MarkerLayer::Highlight`，不触碰工具 Overlay/Preview/Base；
  颜色按 `zone_highlight_color`，透明度按相位在亮/暗态间切换。
- 渲染顺序在点云与区域填充之后、站点球/路线实例之前，所以站点球始终显示在圆心上方。
- 只有列表窗口可见且开关打开、搜索/筛选结果非空时定时器才运行；窗口关闭、页面隐藏、
  切图/切楼层后数据为空都会停表并清层。

## 4. 列表窗口

- 文件：`include/ant_ui/ui/zone_station_dialog.h`、`src/ui/zone_station_dialog.cpp`。
- 非模态 `Qt::Tool` 窗口，无遮罩；由 `JsonEditorPage::openZoneStationDialog()` 创建并复用，
  默认靠宿主右侧摆放，并按屏幕可用区域夹取位置。
- 数据源：`JsonEditorWidget::zoneStationRows(floor)`，遍历 `zones[].members[]` 中
  `type == "node_group"` 或 `type == "polygon"` 的节点（2026-12-22 起两者都进入列表）。同一站点属于多个区域时
  列表按区域各成一行，高亮 ID 去重。
- 搜索：对区域 ID/名称、类型代码/中文标签、子类型代码/中文标签、站点 ID/名称做
  大小写不敏感的子串匹配；空格分隔的多个词按 AND 组合。
- 筛选：两个下拉分别过滤 `zone.type` 与 `subtypes` 包含关系。
- 表格：四列「区域名称 / 站点名称 / 区域类型 / 子类型」，表头与行代理共用列宽权重；
  站点名称为空时显示节点 ID，节点有名称时显示「名称(ID)」。
- 开关：`AntToggleButton`，默认打开；`highlightChanged(enabled, stationIds)` 交给宿主。
  窗口隐藏时发 `enabled=false` 和空集合；每次 `showEvent` 复位搜索/筛选并把开关置为打开。

### 4.1 侧栏「区域站点」菜单（同日第二轮修订）

- 侧栏「区域站点」按钮不再是直接打开窗口，而是挂 `QMenu`（`InstantPopup`），点击后在
  按钮旁弹出三项：`关联区域亮起`、`公共区域亮起`、`区域管理`。
- `关联区域亮起` 对应子类型 `ZONE_RESTRICTED` 的区域成员站点；`公共区域亮起` 对应
  `PUBLIC_RESTRICTED`。点击后该项文案变为 `关闭` 并开始闪烁对应站点，再点 `关闭`
  还原文案并停止；两个快捷开关彼此独立，可同时打开（高亮取节点 ID 并集）。
- 快捷项不会打开区域管理窗口；只有 `区域管理` 会打开/前置原列表窗口。
- 区域管理窗口可见时由其独占高亮（窗口内的「高亮显示」关闭即无高亮，不回落快捷集合）；
  点击快捷亮起项时若管理窗口开着，会先收起管理窗口，让快捷子集立即生效。管理窗口关闭后，
  仍处于打开状态的快捷亮起会恢复生效。
- 切层/换图后快捷亮起按当前楼层与区域子类型重新取站点；无匹配站点时对应菜单项仍可开/关，
  但画布无圆盘、闪烁定时器不启动。
- 该轮同时修复了 Highlight 层的残留：`setMarkers()` 按 key 增量合并，切换搜索/筛选/
  快捷集合变小后旧圆盘不会自动消失，现在每次写入前先 `clearMarkerLayer(Highlight)`。

## 5. 涉及改动

| 文件 | 改动 |
| --- | --- |
| `include/forklift_nav_deploy/ui/json_editor_widget.h`（工具）<br>`src/ui/json_editor_widget.cpp` | 新增 `ZoneStation` / `zoneStationRows(floor)`；原 `zoneHighlightStations` 复用其去重结果 |
| `include/ant_ui/tool/json_editor_page.h`<br>`src/tool/json_editor_page.cpp` | 侧栏按钮挂三项菜单（两个快捷亮起 + 区域管理）；接入窗口信号；快捷/管理高亮已修复旧图元残留；三角扇圆盘渲染、配置读取与屏幕夹取 |
| `include/ant_ui/ui/zone_station_dialog.h` / `src/ui/zone_station_dialog.cpp` | 新增窗口、四列列表/代理、搜索/筛选/开关/空态 |
| `include/ant_ui/ui/ant_toggle_button.h` / `src/ui/ant_toggle_button.cpp` | 新增本地 AntToggleButton |
| `src/storage/config_store.cpp`、`ant_ui.json` | 新颜色/透明度/尺寸默认值与注释 |
| `ant_ui.pro`、`CMakeLists.txt` | 新源文件加入主目标与 `ant_ui_json_page_test` |
| `test/qmake/zone_station_dialog_smoke.*` | 独立冒烟（不依赖 GTest） |

## 6. 验证

```powershell
# 逻辑检查（无显示器环境）
$env:QT_QPA_PLATFORM = 'offscreen'
.\release\zone_station_dialog_smoke.exe

# 外观截图（Windows 平台）
Remove-Item Env:QT_QPA_PLATFORM -ErrorAction SilentlyContinue
.\release\zone_station_dialog_smoke.exe 区域站点窗口.png
```

冒烟覆盖：初始全量、四列内容、搜索/类型/子类型/组合筛选、高亮 ID 去重、开关切换、
无匹配空态、放大镜按钮、隐藏停闪、重新打开复位默认、截图输出。

主程序另用 `--open-map` 打开含 `node_group` 的测试地图，确认窗口位于屏幕内、四列对齐、
默认全部区域站点显示；画布上站点周围出现半透明圆盘，并随 `zone_flash_period_ms` 交替
明暗。实际截图见构建目录的 `zone_station_dialog.png` 与 `desktop_final.png`。

第二轮菜单交互用复用当前构建目标文件的页面级测试程序验证（offscreen，42 项全部通过）：
读取真实 `QAction::text()` 断言三项初始文案、`关闭↔还原` 切换；在侧栏按钮上断言
`InstantPopup`；在 `GlMapView` 上断言 `MarkerLayer::Highlight` 的图元数依次为
0→3（关联区域）→0→1（公共区域）→4（并集），以及区域管理打开时为 9（全部去重站点）、
窗口内开关关闭清 0、点击快捷项收起管理窗口后按快捷集合恢复、关闭管理窗口后恢复快捷并集；
同时断言快捷项不会创建区域管理窗口。菜单深色外观截图见 `build\zone_highlight_menu.png`。

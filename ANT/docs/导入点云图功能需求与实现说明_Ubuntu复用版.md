# 导入点云图功能需求与实现说明（Ubuntu 项目复用版）

| 项目 | 内容 |
| --- | --- |
| 文档目的 | 以当前 `ant_ui` 的“导入点云图”实现为基线，给出可复刻的功能需求、数据契约、实现流程和 Ubuntu 项目复用建议 |
| 代码基线 | 当前 ANT 工作区源码（2026-12-20） |
| 参照入口 | 部署工具页 ›「地图」分组 ›「导入点云」按钮的图片/JSON 分支；车体菜单「车体文件 → 导入 → 点云图…」 |
| 适用对象 | 准备在 Ubuntu 上的其他 C++/Qt 项目（也可按本文用其他语言重写）复用点云图导入功能的研发与测试 |
| 阅读口径 | 第 3 节是功能需求，第 4 节对照当前代码，第 5 节是 Ubuntu 落地建议；三项内容分开看，避免把 `ant_ui` 的宿主耦合一并搬走 |

> **按钮名称说明**：当前 `ant_ui` 地图组的主按钮默认文案是「导入点云」（配置键 `deployment.button_import_pcd`），并非「导入点云图」；用户选择图片/JSON 后，进度窗、失败框和日志使用「导入点云图」这一名称。「车体文件 → 导入 → 点云图…」是车体侧的独立入口。本文把这条图片/JSON 导入分支简称“导入点云图”。Ubuntu 项目如果只做图片导入，按钮可直接命名为「导入点云图」。

> **2026-12-22 新增配置（当前源码已实现）**：`ant_ui.json` 的 `deployment.pointcloud_image_import_format` **默认 `1`**——所有点云图导入入口（本机/车体「导入点云」、「车体文件 → 导入 → 点云图…」、车体自动加载与批量接口）只接收本程序 `pcd转png` 生成的 PNG，必须同时内嵌 `ant_ui.world_rect_m` 与 `ant_ui.point_cloud_colors`；PCD/PLY、坐标 JSON、其他图片格式、普通 PNG+JSON、编辑点云另存 PNG、导出点云 PNG 一律拒绝并保留原图层。设为 `0` 恢复本文描述的现有逻辑。完整行为见 `src/ant_ui/README.md` 的「点云图导入格式开关」与 `src/ant_ui/ant_ui.json` 注释。

## 1. 给 Ubuntu 复用者的结论

1. **功能本质**：读取一张或多张带世界坐标的光栅图片，把它转成应用内部的透明 RGBA 点掩码图层，并按 `worldRect` 放到当前楼层的世界坐标系中；不修改原图，不生成原始点云数据。
2. **可独立抽取**：核心逻辑只有“选择与配对 → 读 JSON/PNG 元数据 → 解码图片 → 校验 → 生成 RGBA 掩码 → 提交图层”。这一段只依赖 Qt 的 Core/Gui（文件对话框和界面需要 Widgets），**不调用 pcd2grid、ROS、HP-Socket，也不依赖 Windows API**。
3. **不要整页照搬**：当前实现分散在 `JsonEditorPage`（一万余行）里的文件对话框、车体文件服务、楼层状态、主题和日志中。Ubuntu 项目应抽出独立导入模块，按第 5.2 节划分边界，再接入自己的画布和按钮。
4. **最容易做错的四点**：坐标优先级；`worldRect` 左下角/图片上方对应 `+Y`；“有 alpha 通道”和“透明点掩码”的区别；批量导入必须全部校验通过后再一次性替换旧图层。
5. **Ubuntu 专属注意**：原实现有按 Windows 习惯写成的大小写不敏感路径比较，直接搬到 Ubuntu 会误合并仅大小写不同的文件；文件对话框默认目录、PNG 文本块写入、Qt 图片插件和线程模型也应按第 5.3 节调整。

## 2. 术语、范围与产物类型

### 2.1 术语

- **点云图 / 点图**：按世界坐标放置的二维光栅点图，不是 PCD/PLY 原始三维点云。它没有逐点 Z 值，只有像素点和世界平面位置。
- **点掩码**：导入后内部使用的 `QImage::Format_RGBA8888` 图像，RGB 统一为白色 `(255,255,255)`，alpha 表示该像素是否为点。画布再按主题为点着色。
- **`worldRect`**：轴对齐世界矩形 `(x, y, w, h)`，单位米；`(x,y)` 是**左下角**，不是左上角。宽 = 图像宽度 × 分辨率，高 = 图像高度 × 分辨率。
- **坐标 JSON / sidecar**：与图片同目录的 pcd2grid 风格元数据，决定图像放在哪里。文件名默认是“去掉图片最后一个扩展名 + `.json`”。
- **自包含 PNG**：PNG 内嵌 `tEXt` 元数据，只选图片也能定位；当前由 `pcd转png` 生成。

### 2.2 功能范围

**纳入本文**：

- 本机多选图片/JSON 的批量导入；图片与 JSON 可在同一批选择，但不能与 PCD/PLY 混批。
- 车体侧一次一张图片/JSON 的导入（可选复用；Ubuntu 项目若只有本机文件，可不实现）。
- JSON 定位、PNG 内嵌定位、点掩码归一化、校验与整批提交、导入后的显示与橡皮擦可用状态。

**不纳入本文**：

- PCD/PLY 点云解析、导入后的自动过滤出图、`pcd转png` 转换本体、橡皮擦算法、编辑图另存、地图保存/车体回传。这些属于同一按钮的其他分支或后续处理。
- 地图本身的可视化实现；本文只给图层契约和渲染注意点。

### 2.3 当前支持的四种点图产物

| 产物 | 图像像素形态 | 位置来源 | 点掩码恢复方式 |
| --- | --- | --- | --- |
| 当前 `pcd转png` 生成的自包含 PNG | **不透明 RGB**：画布底色 + 点云颜色；每点 1 px，无抗锯齿 | PNG 内嵌 `ant_ui.world_rect_m` 与 `ant_ui.point_cloud_colors`；没有 JSON | 按内嵌颜色精确匹配：等于“点色叠在底色上”的 RGB 才是不透明点 |
| 透明 RGBA 点图 + 同名 JSON（如编辑点云另存的结果） | 透明背景、白色不透明点 | 同名 JSON | 直接取像素 alpha |
| pcd2grid 风格灰度/彩色图 + 同名 JSON | 常见为白底黑障碍，或黑底亮障碍 | 同名 JSON，`colors` 提示异常配色约定 | 无 alpha 时按亮度映射成 alpha；颜色提示可反转明暗约定 |
| 其他支持的光栅图 + 同名 JSON | JPEG、BMP、GIF 首帧、WebP、TIFF 等 | 同名 JSON；只有 PNG 支持内嵌元数据 | 有 alpha 用 alpha；无 alpha 用亮度映射 |

> 关键变化：当前代码的 `pcd转png` 产物已经**不是**透明 RGBA 白点图，而是带画布底色的不透明 RGB PNG，并额外内嵌 `ant_ui.point_cloud_colors` 用来精确还原掩码。旧版“透明 PNG + 仅 `world_rect_m`”的说明只适用于历史产物或编辑图另存产物，不能用于判断当前 `pcd转png` 的输出。

## 3. 功能需求

需求编号用于验收追踪。以下描述“当前按钮应达到的可观察行为”；标注“Ubuntu 建议”的是新项目可采用的改进，不冒充 `ant_ui` 现状。

### 3.1 入口与文件选择

- **FR-IMP-01 导入入口**
  - 部署工具页「地图」分组提供「导入点云」按钮（默认文案；`deployment.button_import_pcd` 可改名）；点击后先选择文件位置：车体文件或本机文件，默认选中上次选择，首次为车体。未连接车体时不得继续读取车体文件，应弹出连接提示/状态说明。
  - 若选择本机，打开多选文件对话框，支持选择 `.pcd/.ply`、常见光栅图片和 `.json`。若选择车体，打开车体文件选择器，一次只能选择一张图片/JSON；车体未连接、文件服务不可用、下载失败或缓存写入失败都要报错，不改变当前画布。
  - 另有一条独立入口「车体文件 → 导入 → 点云图…」：它直接走车体侧读取，成功/失败通过回调更新宿主状态。它的文件类型与解析核心和第 3.2–3.5 节的规则一致，但一次只能选一个车体文件。
  - **Ubuntu 建议**：若新项目没有车体文件服务，不要复制“车体/本机”二选一弹窗，点击后直接打开本机多选对话框；这不改变图片导入的后续契约。

- **FR-IMP-02 文件类型与批次划分**
  - 可识别的光栅图片后缀（大小写不敏感）：`png、jpg、jpeg、bmp、gif、webp、tif、tiff`。是否真的可解码由 `QImageReader` 按文件内容判断，而不是只信扩展名；GIF 取首帧，TIFF 取首帧/默认页。SVG 等矢量格式不在支持范围内。
  - 元数据文件后缀为 `.json`。取消文件选择不导入、不修改画布。
  - **本机同一批内，图片/JSON 可以与图片/JSON 混合选择；PCD/PLY 不能与图片/JSON 混选。** 一旦同时选到两类，弹出警告并整批放弃，不得先导入其中一部分。没有图片/JSON 的批次走 PCD/PLY 分支，不属于本文范围。
  - 同一批中的重复图片按同一个源文件去重；图层顺序按批处理输入列表首次出现的位置。当前本机按钮构造批处理列表时先把所有选中的图片放在前、把 JSON 放在后，因此同时选图片与 JSON 时，先由已选图片建层，再由 JSON 解析出的图片按 JSON 的先后排在后面；只选图片或只选 JSON 时保持各自文件顺序。批量接口直接调用时则以传入列表的顺序为准。
  - 输入图片、JSON、坐标数据和原图字节均不得被修改。导入成功后也不写回任何文件。

### 3.2 坐标定位与文件配对

- **FR-IMP-03 定位优先级**
  对每一张候选图片，位置元数据按以下优先级确定，**高优先级内容存在但无效时必须报错，不能静默降级到低优先级**：

  1. **显式选择/由所选 JSON 解析出的坐标 JSON**（最高优先级）。用户同时选图与 JSON，或只选了 JSON 时，都使用 JSON 里的坐标；即使 PNG 还带有内嵌坐标，也以显式 JSON 为准。
  2. **PNG 内嵌坐标 `ant_ui.world_rect_m`**。只选图片且 PNG 有内嵌世界矩形时，直接使用内嵌坐标，并且**忽略**同目录自动发现的同名 JSON（避免被残留旧 JSON 带偏）。
  3. **自动发现的同名 JSON**。只选图片、PNG 没有内嵌坐标时，读取同目录“去掉图片最后一个扩展名 + `.json`”的文件。
  4. 以上都没有 → 拒绝导入，提示缺少坐标；不得用当前视口中心或 `(0,0)` 猜测位置。

  颜色元数据的优先级独立于定位：只要 PNG 中有合法 `ant_ui.point_cloud_colors`，即使定位用了显式 JSON，掩码恢复仍使用该内嵌颜色；若该内嵌配色存在但格式非法，则报错失败。

- **FR-IMP-04 JSON 查找规则**
  - **只选 JSON**：读取 JSON；若有非空 `image` 字段，只在 JSON 所在目录取该字段的**文件名部分**查找图片（路径分隔符和目录部分被去掉，不跨目录）。没有 `image` 字段时，用 JSON 的完整主名依次尝试 `png、jpg、jpeg、bmp、gif、webp、tif、tiff`，使用第一个存在的文件；找不到则报“找不到对应的图片”。
  - **只选图片**：按 FR-IMP-03 的内嵌坐标优先、然后同名 JSON 的规则。
  - **同时选择图片和 JSON（当前本机按钮的批量算法）**：先把每个被选 JSON 解析成它指向的图片路径，再按“解析后的图片路径”归并。多个引用归并到同一张图片时，JSON 作为该图片的显式元数据；同一张图片被两个不同 JSON 指向时，必须报“多个不同的坐标 JSON，无法确定使用哪一个”，整批失败。配对不要求两个被选文件名恰好相同：JSON 的 `image` 指向所选的图即可。
  - 说明：单图辅助函数 `importPngPointCloudFiles` 比上述批量入口更严格，会要求图片与显式 JSON 的完整主名相同；当前本机按钮实际走批量入口 `importPngPointCloudSelectionBatch`。Ubuntu 新实现建议采用上一段的“按解析出的图片路径配对”统一规则，不必复制两套差异。

### 3.3 坐标 JSON 契约

- **FR-IMP-05 JSON 结构与校验**
  - 文件必须是 UTF-8 JSON 对象；语法错误或根不是对象时失败。未知字段忽略。
  - 重要字段、校验与回退如下：

    | 字段 | 是否必需 | 当前校验与用途 |
    | --- | --- | --- |
    | `origin_lower_left_xy_m` | 推荐提供；缺失时可回退 | 长度至少 2 的数组，前两项必须是有限数值，表示世界左下角 X/Y（米）。缺失或非有限时尝试用 `bounds_world_xy_m.min` 回退 |
    | `resolution_m_per_pixel` | 推荐提供；缺失时可回退 | 有限且 `> 0`，米/像素。缺失或无效时可由 `(bounds.max.x - bounds.min.x) / imageWidth` 回退推算 |
    | `width_px`、`height_px` | 可选 | 若出现，必须为正且等于解码后图片的实际宽/高；不相等立即失败 |
    | `image` | 可选 | 非空时只取文件名部分，必须与所导入图片的实际文件名一致（当前 `ant_ui` 用不区分大小写比较）。同时用于“只选 JSON”时查找图片 |
    | `colors.obstacle`、`colors.background` | 可选 | 位于 `colors` 对象内，取 0–255 数值。只影响“无内嵌配色且原图无 alpha”时的明暗映射方向，不用于 RGB 原色保留 |
    | `occupied_pixels` | 可选 | 数字时与计算出的可见像素数比较。单图路径不一致只追加警告，不拒绝；当前本机批量路径不使用该值 |
    | `bounds_world_xy_m` | 可选，仅兼容回退 | 对象内 `min`、`max` 各为至少两个有限数，且 `max.x > min.x`、`max.y > min.y`。只在缺少 origin 或 resolution 时参与回退 |
    | `projection`、`scale_pixels_per_meter`、`size_m`、`schema_version`、`generator` | 可选/信息性 | 当前导入端不依赖这些字段做定位；生成端会写入，可保留 |

  - 回退细节（当前代码）：`origin_lower_left_xy_m` 缺失或无效 → 尝试使用 `bounds_world_xy_m.min`；`resolution_m_per_pixel` 缺失或非正 → 尝试用 `(bounds.max.x - bounds.min.x) / 图片宽度`。两项回退都要求 `bounds` 的 min/max 合法且 max 大于 min。**实现不校验 `bounds` 高度与按 X 推算分辨率后的高度是否一致。** Ubuntu 新实现建议新文件强制要求 origin＋resolution，仅把 `bounds` 回退作为可选兼容项，避免不自洽的 bounds 造成隐式拉伸。
  - 若两种来源都无法得到有限且正的 origin、resolution，或换算出的世界矩形宽高非正/非有限，则失败。
  - 世界矩形始终为：

    ```text
    worldRect.x       = originX
    worldRect.y       = originY（下边界）
    worldRect.width   = widthPx  × resolution_m_per_pixel
    worldRect.height  = heightPx × resolution_m_per_pixel
    resolution        = resolution_m_per_pixel
    ```

  - 以下是推荐格式的完整示例（该例中 645 × 0.05 = 32.25 m，1033 × 0.05 = 51.65 m）：

    ```json
    {
      "schema_version": 1,
      "projection": "XY; +X right, +Y up; Z is height; input unit assumed meters",
      "width_px": 645,
      "height_px": 1033,
      "resolution_m_per_pixel": 0.05,
      "origin_lower_left_xy_m": [-8.5, -225.2],
      "bounds_world_xy_m": {
        "min": [-8.5, -225.2],
        "max": [23.75, -173.55]
      },
      "image": "66.png",
      "colors": { "obstacle": 0, "background": 255 },
      "occupied_pixels": 1234
    }
    ```

- **FR-IMP-06 坐标系与像素索引**
  - 单位按米处理。图片向右 = 世界 `+X`，图片向上 = 世界 `+Y`；`worldRect.y` 是下边界，图片第 0 行在**上边界** `y + height`。这是与 `pcd2grid` 兼容的坐标约定。
  - 对于 0 起始的列 `u`（向右）、行 `v`（向下）：

    ```text
    u = floor((worldX - originX) / resolution)
    v = heightPx - 1 - floor((worldY - originY) / resolution)

    像素中心世界坐标：
    worldX = originX + (u + 0.5) × resolution
    worldY = originY + (heightPx - 0.5 - v) × resolution
    ```

  - 当前仅支持轴对齐、等比缩放的矩形贴图：不支持旋转、倾斜、非均匀缩放或投影变换。`worldRect` 可以彼此重叠；批量导入时后出现的图层在上方。

### 3.4 PNG 内嵌元数据与配色

- **FR-IMP-07 PNG 自包含元数据**
  - 当前自包含 PNG 可内嵌两个标准 `tEXt` 文本块（键为 Latin-1，值为 ASCII JSON）：

    | 文本块键 | 值格式 | 用途 |
    | --- | --- | --- |
    | `ant_ui.world_rect_m` | 紧凑 JSON 数组 `[x,y,w,h]`，4 个有限数且 `w,h > 0` | 世界左下角与宽高（米）；分辨率由 `w / 图片实际宽度` 算出 |
    | `ant_ui.point_cloud_colors` | 紧凑 JSON 对象 `{"background":[r,g,b,a],"point":[r,g,b,a]}`；两个键均为 4 元整数数组，每项 0–255 | 记录生成时最终画布底色与点色（含 alpha），用于从“不透明展示图”精确还原掩码 |

  - 文本块必须放在首个 `IDAT` **之前**；Qt 5.12 的 PNG 读取器只在 `IDAT` 前读取文本元数据。生成端在当前实现里先编码 PNG 字节，再手工插入两个 `tEXt` 并读回校验，最后用 `QSaveFile` 原子提交；不要依赖 `QImageWriter::setText()`（Qt 5.12 不落盘）。
  - 读取端必须在调用 `QImageReader::read()` **之前**读取 `reader.text(key)`；解码后再取 text 可能为空。
  - 若 `ant_ui.point_cloud_colors` 文本存在但 JSON 结构、数组长度或数值范围非法，当前实现直接判定导入失败。只有 PNG 能携带上述内嵌元数据；JPG/JPEG/BMP/GIF/WebP/TIFF 没有内嵌坐标时仍需配套 JSON。

### 3.5 图像解码、掩码恢复与校验

- **FR-IMP-08 统一输出像素格式**
  - 解码器通过 `QImageReader` 打开文件，调用 `setDecideFormatFromContent(true)` 按内容判格式；读取前先拿尺寸和内嵌文本，再 `read()` 完整解码。解码失败、尺寸非正都报中文原因并拒绝该批次。
  - 输出统一为 `QImage::Format_RGBA8888`；RGB 三个字节一律写 255，alpha 按以下三种模式计算。原图的彩色信息不保留（只可能用于判断该像素是不是点）。
  - 写入图层前统计 `alpha > 0` 的可见像素数；等于 0 时必须失败，提示“图片没有可见像素（全白或全透明）”。`alpha > 0` 的像素都计为可见，不做再次阈值过滤。

- **FR-IMP-09 掩码恢复优先级**
  1. **有合法内嵌 `ant_ui.point_cloud_colors`**：按元数据里的背景色（取 RGB）和点色（取 RGB 与自身 alpha）计算最终点色叠底后的 RGB。`pcd转png` 写入的点掩码 alpha 均为 255，因此公式中的有效点色 alpha 就是 `point.a`：

     ```text
     pointA = point.a
     style.C = (point.C × pointA + background.C × (255 - pointA) + 127) / 255
     // C 分别取 R/G/B；除法为整数除法，+127 实现四舍五入
     ```

     解码像素 RGB **逐通道完全等于** `style` 时，结果 alpha=255；否则结果 alpha=0。该模式下不使用原始 alpha，也不做亮度推断。它专门用于精确还原 `pcd转png` 的“不透明底色 + 点色”展示图。
  2. **无内嵌配色，且解码图有 alpha 通道**：结果 alpha = 源像素 alpha；RGB 仍置白。注意判断依据是图像是否带 alpha 通道，而不是 alpha 是否真的含透明值：一张 RGBA 但 alpha 全为 255 的图会被判为“全部可见”。
  3. **无内嵌配色，且解码图无 alpha 通道**：按亮度计算 alpha：

     ```text
     luma = (299 × R + 587 × G + 114 × B) / 1000   // 整数除法
     ```

     默认 `darkIsObstacle = true`，即黑/暗为点：`alpha = 255 - luma`。若 JSON 的 `colors` 存在且 `obstacle >= 128 && background < 128`，则判为亮色障碍：`darkIsObstacle = false`，`alpha = luma`；若 `colors.obstacle < 128`，则保持/切回暗色为障碍。没有阈值二值化，低灰度也会得到较小 alpha。
  - **当前实现的三条容易踩坑处**：
    - 有 alpha 通道的普通 RGBA 白底黑点图不会走亮度推断，而是整幅当作可见点；这类图要么改存无 alpha 的灰度/索引图，要么先转成透明背景白点图。
    - 无 alpha 的灰度图或 JPEG 压缩图会按亮度产生连续 alpha，噪声/压缩纹理会成为可见像素；若要求严格二值点掩码，应使用透明 RGBA 或内嵌配色 PNG。
    - 当 `point` 与 `background` 颜色相同或点色 alpha=0 时，内嵌配色无法区分点与背景；生成端应保证点色与底色有可区分差异。

### 3.6 原子性与导入后的状态

- **FR-IMP-10 先校验、后一次性替换**
  - 本机批量导入必须先完成全部候选文件的配对、解码、尺寸校验、可见像素判断和掩码归一化，再触碰画布。任一张失败时整批不提交，旧图层及其 `id`、`worldRect`、`userModified` 不变，并返回逐文件错误。
  - 校验成功后，用这一批图层**替换当前楼层**原先的导入原始点云和导入点图：先清掉当前楼层导入内容，再设置新图层；其他楼层不受影响。
  - 每个新图层：新分配 `id`；`revision=0`；`image=归一化后的 RGBA8888 点掩码`；`worldRect` 来自本条 FR-IMP-05；`userModified=false`；`sourceLabel=源图片文件名`。执行顺序按 FR-IMP-02 的首次出现顺序；后出现的图层在上。每个图层独立保留自己的世界矩形，不能把多张图拼成一张再统一定位。
  - 所有图片都归到**当前楼层**；图片导入不读取 `map_transforms.yaml` 的楼层或平移/旋转偏移，也不读取 JSON 中可能存在的其他楼层字段。
  - 成功后把点云来源切到「导入」，刷新界面状态，并将相机对准本批图层的世界矩形并集；若只选单张，就是该图的世界矩形。图片图层没有原始点云点数，但必须算作“导入的可视图层”：应可显示、可被橡皮擦编辑、保存后仍可再次按 PNG+JSON 导入；不要触发 PCD 的点云自动出图。

- **FR-IMP-11 反馈与诊断**
  - 本机选择图片/JSON 后，显示「导入点云图」进度窗（阶段文案“正在读取点云图…”，详情为所选路径）；本机批量路径当前在界面线程同步解码，期间用 `processEvents(QEventLoop::ExcludeUserInputEvents)` 维持重绘。
  - 成功时状态栏文案应包含：导入张数、图片文件名、楼层标签、可见点像素总数。日志至少记录每张图的尺寸、`m/px`、世界矩形、坐标元数据来源（JSON 路径或“PNG 内嵌元数据”）。单图入口还会在状态文案中附带元数据来源。
  - 失败时弹出「导入点云图失败」警告，内容为逐文件错误列表；若列表为空才回退到“点云图导入失败”。错误必须说明具体文件与原因。
  - 非阻断诊断：单图路径若 `occupied_pixels` 与实际可见像素不同，状态文案后追加 `⚠ JSON occupied_pixels=… 与可见像素 … 不一致`；若 `worldRect` 与当前楼层站点范围不吻合，可提示“图像范围距本层 F<楼层> 地图约 N 米”等，但**仍允许导入**，不猜测移动。当前本机批量路径不计算该坐标一致性提示。

## 4. 现行实现说明

### 4.1 调用链

```text
地图组「导入点云」按钮
  └─ JsonEditorPage::importPointCloudByScope()
       ├─ chooseFileLocation() 选车体 / 本机
       ├─ 本机文件：多选 → 按后缀分成 imageFiles / jsonFiles / cloudFiles
       │    ├─ 图片或 JSON 非空，且没有 PCD/PLY：
       │    │    └─ importPngPointCloudSelectionBatch(imageSelection)
       │    │         ├─ resolvePngPathForSelectedJson()
       │    │         ├─ resolvePngBatchInput()
       │    │         ├─ loadPngPointCloudData()
       │    │         │    ├─ parsePngSidecarJson()
       │    │         │    ├─ parsePointCloudPngWorldRect()
       │    │         │    ├─ parsePointCloudPngColors()
       │    │         │    └─ normalizePngAlphaImage()
       │    │         └─ 全部成功后提交 MapImageLayer 列表
       │    └─ 只有 cloudFiles → PCD/PLY 分支（本文不展开）
       └─ 车体文件：
            importVehiclePointCloud()
              └─ 后缀为图片/JSON → importVehiclePngPointCloud()
                   └─ RemoteVehicleFs::readAsync → cacheVehicleFileContent()
                        → importPngPointCloudData() → loadPngPointCloudData()

车体菜单「车体文件 → 导入 → 点云图…」
  └─ importVehiclePointCloudAsync() → importVehiclePointCloud()（同上）
```

### 4.2 模块与函数对照

| 位置 | 责任 / 要点 |
| --- | --- |
| [json_editor_page.h](src/ant_ui/include/ant_ui/tool/json_editor_page.h) | 公开入口 `importPointCloudFile()`（单图/单点云程序化入口）、`importPointCloudFilesByFloor()`（PCD/PLY）、`importPngPointCloudSelectionBatch()`（本机图片批量）、`importVehiclePointCloudAsync()`（车体入口）的声明与契约注释 |
| [json_editor_page.cpp](src/ant_ui/src/tool/json_editor_page.cpp) — `importPointCloudByScope()` | 「导入点云」按钮分支：检查车体切换/上传状态、选文件位置、本机多选分类、混批拦截、进度窗、成功/失败提示 |
| 同上 — `importPngPointCloudSelectionBatch()` | 本机图片批量唯一提交口径：构造去重输入、解析配对、全部解码校验、整批失败不修改、创建多图层、清旧导入、选来源、取景、更新橡皮擦、统计日志 |
| 同上 — `importPngPointCloudData()` / `importPngPointCloudFiles()` | 单张提交/单图辅助入口。`importPngPointCloudData` 先归一化，成功后按 `targetFloor` 替换并取景、可附带坐标框架和 `occupied_pixels` 提示 |
| 同上 — `loadPngPointCloudData()` | 解码单图：`QImageReader` 内容判格式、读尺寸、在 `read()` 前读两个内嵌文本块、解码；若传入显式 JSON 字节则用 JSON，否则要求内嵌世界矩形；检查 `image` 文件名；解析内嵌配色，最后归一化掩码 |
| 同上 — `parsePngSidecarJson()` | 解析坐标 JSON、尺寸校验、origin/res 及 bounds 回退、计算 `worldRect`、读取 `colors` 与 `occupied_pixels` 提示 |
| 同上 — `normalizePngAlphaImage()` | 实现 FR-IMP-09 的三种掩码恢复模式，输出白 RGB + 计算 alpha 的 RGBA8888，并统计可见像素；全透明/全白拒绝 |
| 同上 — `resolvePngPathForSelectedJson()`、`pngImageNameFromJson()`、`pngSidecarPath()`、`pngBatchPathKey()`、`resolvePngBatchInput()` | 只选 JSON 找图；提取 `image` 的安全文件名；同目录同名 JSON；批量路径去重键（canonical path，经 `toCaseFolded()`）；按优先级读取显式/内嵌/同名 JSON |
| 同上 — `importVehiclePngPointCloud()` | 车体侧异步读 JSON 找图、或读图片后探测同名 JSON、写入本地缓存、单图调用 `importPngPointCloudData()`；楼层在发起时锁定 |
| [point_cloud_grid_export.cpp](src/ant_ui/src/view/point_cloud_grid_export.cpp) / [point_cloud_grid_export.h](src/ant_ui/include/ant_ui/view/point_cloud_grid_export.h) | 图片导入复用的纯函数：`pointCloudRasterImageSuffixes()` 返回后缀集合；`parsePointCloudPngWorldRect()`、`parsePointCloudPngColors()` 解析 PNG 文本块；`stylePointCloudPointImage()` 和 `savePointCloudPngWithWorldRect()` 是生成端配对实现 |
| [map_image_layer.h](src/ant_ui/include/ant_ui/view/map_image_layer.h) | 图层模型 `MapImageLayer{id,revision,image,worldRect,userModified,sourceLabel}` 与 `touch()`、新 id 分配；纯图片点图用 `QImage::Format_RGBA8888` |
| [rviz_embed_widget_compat.cpp](src/ant_ui/shims/tool_shim/rviz_embed_widget_compat.cpp) | 画布按楼层存 `QVector<MapImageLayer>`，提供 `setImportedPointCloudImages()`、`clearImportedPointCloud()`、`importedVisualAvailableForFloor()`、`importedPointCloudAvailableForFloor()`；页面提交后调用 `mapView()->focusOnRegion(...)` 取景 |
| [json_editor_page_test.cpp](src/ant_ui/test/gui/json_editor_page_test.cpp) | 现有导入用例：单图、批量原子性、车体、错误配对、自包含配色 PNG 回导等 |

> 上表提到的解析/归一化辅助函数目前是 `json_editor_page.cpp` 匿名命名空间内的文件内函数，并不是可直接链接的导出 API；Ubuntu 新项目应把相同逻辑重构为独立模块，而不是链接整个页面。

### 4.3 本机批量算法的具体步骤

1. **构造输入表**。遍历 `imageOrJsonPaths`，先 `trim()`；空路径跳过。对 `.json` 文件检查存在性，调用 `resolvePngPathForSelectedJson()` 解析对应图片，以图片的 canonical path 的 case-folded 字符串为键；对图片检查存在性，以自身 canonical path 为键。键的顺序 `keyOrder` 保留首次出现顺序；同一路径重复只保留一次。
2. **处理配对冲突**。同一图片键已有 JSON，又出现一个不同的 JSON → 记为 ambiguous 并报错；同一个 JSON 重复选中不算冲突。遇到未知的批量后缀直接报错。
3. **逐项准备坐标来源**。`resolvePngBatchInput()` 中：有显式 JSON 就读其字节；否则先用 `QImageReader` 探测内嵌 `ant_ui.world_rect_m`；有内嵌就不读同名 JSON，没有内嵌且同名 JSON 存在才读它。此步与 `loadPngPointCloudData()` 共用“显式 JSON > 内嵌 worldRect > 同名 JSON”的口径。
4. **全部解码/归一化**。逐项调用 `loadPngPointCloudData(..., QFileInfo(imagePath).fileName(), ...)` 生成 `PngPointCloudData`；若有任一项错误或数量不齐，将错误追加到输出列表并立即 `return false`，**此时画布尚未改动**。这是原子性的实现保证。
5. **创建图层**。取得 `canvas` 和当前 `floor`，对每个结果新建 `MapImageLayer`：`id=nextMapImageLayerId()`、`revision=0`、`image=data.image`、`worldRect=data.worldRect`、`userModified=false`、`sourceLabel=data.sourceLabel`；同时 `unionRect = unionRect.united(data.worldRect)` 并累加可见像素、记录元数据来源日志。
6. **一次提交**。`canvas->clearImportedPointCloud(floor)` 清掉当前楼层旧导入点云与旧点图，随后 `setImportedPointCloudImages(floor, layers)` 写入全部新图层；若 `selectImportedSource=true` 则把隐藏的来源下拉状态设为 `imported` 并 `applyPointCloudMode()`。再 `refreshPointCloudFrameStatus(false)`、`updateEraserActionState()`，最后 `mapView()->focusOnRegion(unionRect...)` 取景。
7. **发布状态**。状态栏写“已导入 N 张点云图：文件名… · 楼层 · 点 M 像素”；日志按每张图写尺寸、分辨率、楼层、世界矩形、元数据来源。函数返回 `true`。

`importPngPointCloudSelectionBatch()` 对 `QImage` 解码和逐像素处理都在界面线程同步完成；`PointCloudTransferProgressDialog` 只是窗模进度窗。`QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents)` 用于刷新进度/重绘，不提供真正的后台并行能力。

### 4.4 单图/车体入口的差异

- `importPngPointCloudData(localPngPath, jsonBytes, jsonSource, selectImportedSource, error, sourcePngName, targetFloor)` 是单张提交函数：先 `loadPngPointCloudData`，成功后按 `targetFloor >= 0 ? targetFloor : currentFloor()` 清旧导入并 `setImportedPointCloudImage`；之后取景、更新状态与橡皮擦，计算可选坐标框架提示并汇总 `occupied_pixels` 警告。失败保留旧图层。
- `importPngPointCloudFiles(pngPath, jsonPath, ...)` 供程序化/部分测试使用，若 PNG 和 JSON 都给出，额外要求二者 `completeBaseName` 不区分大小写相等；它最终调用 `importPngPointCloudData`。当前本机按钮的批量路径**不**走这个附加同名限制。
- 车体 `importVehiclePngPointCloud()`：
  - 选 `.json`：先读 JSON；有 `image` 则在同目录读取该文件名；没有 `image` 则按后缀顺序异步尝试同名图片。读到图片后把 JSON 作为显式元数据，走单图导入。
  - 选图片：先异步尝试同目录同名 `.json`，记为“自动发现 JSON”；读取图片后若探测到内嵌 `ant_ui.world_rect_m`，清空自动发现的 JSON，让内嵌坐标优先；否则使用自动 JSON。随后写入本地缓存，再 `importPngPointCloudData(..., sourcePngName=远端文件名, targetFloor=发起时楼层)`。
  - 车体一次只处理一个文件，不做多图批量；失败通过 `callback(false, message)` 通知宿主并写入状态。
- 当前 `loadPngPointCloudData()` 对显式 JSON 与仅有内嵌元数据两种情况都会在 `read()` 前读取 `ant_ui.point_cloud_colors`；显式 JSON 只替换定位/颜色提示等数据，不会屏蔽 PNG 里合法的内嵌配色。

### 4.5 当前实现与旧摘要/旧文档的差别

以下均以当前源码为准，便于复用者不被历史摘要误导：

1. `pcd转png` 现在可选任意保存目录和文件名，默认为源 PCD 同目录同名 `.png`；不再限制 20 万点，也不再套显示出图的 2000 万像素/8192 单边上限；结果是**不透明 RGB**并同时写 `ant_ui.world_rect_m` 与 `ant_ui.point_cloud_colors`，仍不写 JSON。
2. `pcd转png` 与自动出图共用固定高度带（`z=0` 地面，保留 `0.10 m < z <= 0.40 m`），但 `pcd转png` 调用 `pointCloudPngConversionGridOptions()`（`maxCells=0`，不调用 `fitPointCloudGridOptionsToExtent()`）；不能把显示出图的自适应分辨率上限写进它的验收。
3. 坐标 JSON 的兼容回退实际支持 `bounds_world_xy_m`（见 FR-IMP-05），旧摘要“必须给 origin 和 resolution”只描述推荐格式，不是当前全部实现。
4. 本机图片/JSON 可以一次多选、批量校验后一次性替换当前楼层；车体一次一张。旧摘要的“一次只能导入一张”已过时。

## 5. Ubuntu 项目复用与落地建议

### 5.1 依赖与可移植边界

- **参考工程基线**：`ant_ui` 使用 C++17、Qt 5.12+，仓库的 Linux 构建文档标注支持 Ubuntu 20.04/22.04 x86_64（已在 Ubuntu 20.04.6 + Qt 5.12.8 + CMake 3.16 验证整个程序，不代表当前源码所有测试本次重跑）。见 [安装编译使用-Ubuntu笔记本.md](src/ant_ui/docs/安装编译使用-Ubuntu笔记本.md)。
- **图片导入核心需要的依赖**：`Qt5::Core`（`QFile/QFileInfo/QDir`、`QJsonDocument`、容器）与 `Qt5::Gui`（`QImageReader/QImage/QColor`）；文件选择界面需要 `Qt5::Widgets`；地图显示需要你项目自己的 OpenGL/渲染实现。整个 `ant_ui` 的 `Qt5::Network`、`Qt5::OpenGL`、HP-Socket、ROS、yaml-cpp 依赖对图片导入分支本身不是必需的。
- **不需要 pcd2grid**：`parsePointCloudPngWorldRect()`、`parsePointCloudPngColors()` 所在文件虽然与 pcd2grid 转换代码同文件，但这两个解析函数自身不调用 pcd2grid；图片导入也不执行高度过滤、栅格化或自动出图。复制代码时请只抽所需函数，避免把 pcd2grid（GPL-2.0-only）一并带入新项目，除非你的许可证策略允许。
- **图片格式插件**：PNG/BMP 等通常由 Qt 基础插件提供；JPEG/GIF/TIFF/WebP 可能来自额外 imageformats 插件包（Ubuntu 上常见包名为 `qt5-image-formats-plugins`，以你的发行版为准）。启动时可用 `QImageReader::supportedImageFormats()` 自检；缺少插件时应报“无法读取/解码”，不能崩溃。也可以用 Qt 之外的解码器（OpenCV/Pillow 等），但必须保持第 3.4–3.6 节的字节与坐标语义。
- **无 Windows 专用依赖**：图片导入不调用 Windows API、注册表或盘符；路径均通过 Qt 的 `QString/QFileInfo/QDir` 处理。`QDir::toNativeSeparators()` 在 Linux 上基本原样返回，保留它只影响日志展示。

### 5.2 推荐的模块边界与接口

Ubuntu 新项目建议只实现下面四层，核心前两层不依赖 UI：

| 层 | 建议职责 | 输入 → 输出 |
| --- | --- | --- |
| 选择计划层 | 把多选路径解析为按图片去重的 `ImportPlanItem{imagePath, explicitJsonPath?, order}`；处理 JSON-only、显式配对、缺失/歧义；不触碰画布 | `QStringList 选择路径` → `计划项列表 + 错误列表` |
| 解码与元数据层 | 实现第 3.3–3.5 节：读 JSON/tEXt、解码、校验尺寸与名称、计算 `worldRect`、还原 alpha 掩码 | `(imagePath, explicitJsonBytes?, embedded metadata?)` → `PendingLayer` |
| 提交控制层 | 在全部成功后一次性把 `PendingLayer` 列表交给你的楼层文档模型；分配 id/顺序、清旧图层、通知画布纹理刷新；失败不改文档 | `当前楼层 + PendingLayer[]` → 成功或保留现状 |
| UI/平台适配层 | 文件对话框、进度窗、车体或 HTTP 文件读取、默认目录、`QSettings`；可显示坐标框架警告或像素数警告 | 按钮触发、状态文本、回调 |

建议的纯数据结果（示意，不是当前已导出的 API）：

```cpp
struct PendingPointImageLayer {
  QImage mask;              // Format_RGBA8888，RGB=255，alpha 即点掩码
  QRectF worldRect;         // x=左, y=下, w/h=米
  double resolution;        // m/px（由定位来源计算）
  qint64 visiblePixels;     // alpha > 0 的像素数
  QString sourceName;       // 仅图片文件名，用于 sourceLabel
  QString metadataSource;   // 如 "PNG 内嵌元数据" / JSON 路径 / 枚举
};

struct PointImageImportResult {
  bool ok;
  QVector<PendingPointImageLayer> layers;  // 顺序即绘制顺序
  QStringList errors;                      // 逐文件、可本地化
};
```

**抽取建议**：

1. 把 `parsePngSidecarJson`、`parsePngEmbeddedWorldRect`、`normalizePngAlphaImage`、`loadPngPointCloudData`、`resolvePngPathForSelectedJson`、`resolvePngBatchInput` 等从 `json_editor_page.cpp` 移到独立 `point_cloud_image_import.{h,cpp}`；只依赖 Qt，不引用 `JsonEditorPage`、`RvizEmbedWidget`、`ConfigStore`。
2. 对外只暴露“计划/加载/结果”接口；把“清旧点云、set 图层、取景、更新橡皮擦按钮”留给新项目的画布适配器，不要复制 `JsonEditorPage` 的 UI。
3. 用稳定的错误码（如 `FileMissing`、`UnsupportedType`、`MixedSelection`、`JsonInvalid`、`MetadataMissing`、`ImageDecodeFailed`、`ImageSizeMismatch`、`ImageNameMismatch`、`NoVisiblePixels`、`AmbiguousSidecar`）承载逻辑，UI 再映射成中文/英文消息；当前代码是直接返回中文字符串。
4. 建议对每条 `PendingPointImageLayer` 捕获来源绝对路径和元数据来源，便于日志与重试；不要把绝对路径写回 JSON 的 `image` 字段，`image` 只放独立文件名。

### 5.3 Ubuntu/Linux 平台差异与修改建议

| 主题 | 当前 `ant_ui` 代码做法 | Ubuntu 新项目建议 |
| --- | --- | --- |
| 路径大小写 | `pngBatchPathKey()` 对 canonical path 做 `toCaseFolded()`；`image` 文件名与匹配用 `Qt::CaseInsensitive` | Ubuntu 文件系统通常大小写敏感：`A.png`/`a.png` 是两个文件。批量去重键应直接用 canonical/real path 原样比较；文件名先精确匹配，只有精确失败且能唯一确定时才考虑大小写不敏感回退，避免误配 |
| JSON `image` 的目录/分隔符 | `QFileInfo(image).fileName()` 取文件名；在 Windows 同时识别 `\` 和 `/`，Linux 上 `\` 不是分隔符 | 生成端只写文件名；读取端先把 `\` 规范成 `/` 再取 basename；拒绝绝对路径并限制在 JSON 同目录，防止路径穿越或误配 |
| 文件对话框初始目录 | `applicationDialogDirectory()` 返回可执行文件目录（极端回退 home） | 不要把 `/usr/bin` 当用户目录：用 `QStandardPaths::PicturesLocation` / `HomeLocation` 或上次成功导入目录（`QSettings`/`QStandardPaths::AppConfigLocation`）；导入本身只读，源目录不需要写权限 |
| 设置持久化 | `QSettings` 默认组织/应用设置，记录上次目录等 | 在 `main()` 设置 `QCoreApplication::setOrganizationName()`、`setApplicationName()`；Linux 上会写入 `~/.config/<Org>/<App>.conf` 等位置，不要假设注册表 |
| PNG 文本元数据 | Qt 5.12 下 `QImageWriter::setText()` 不落盘；当前生成端先编码字节、首个 IDAT 前插 `tEXt`、读回核对后 `QSaveFile`；读取端在 `read()` 前取 `text()` | 继续用“先解码/读取 text”的顺序。写 PNG 可用 libpng/Pillow 等库写入标准文本块，并像当前实现一样读回验证；或沿用当前插入方法。外部工具重存 PNG 可能丢文本块，不能只依赖内嵌；必要时同时保留 sidecar 或显式记录坐标源 |
| 图片格式插件 | 由 Qt 图片插件按内容识别；支持后缀固定为 `png/jpg/jpeg/bmp/gif/webp/tif/tiff` | Ubuntu 安装对应 imageformats 插件，启动时自检 `supportedImageFormats()`；对解码失败给出具体插件/格式提示。只用核心解析时至少保证 PNG 可用 |
| 线程与进度 | 本机批量在 GUI 线程同步加载并弹窗、`processEvents(ExcludeUserInputEvents)`；车体路径异步读文件 | 新项目把文件读取/解码/逐像素归一化放 worker（`QThreadPool`/`QtConcurrent`），GUI 线程只做最终一次性提交；在点击时锁定目标楼层和文档版本，结果到达时校验仍有效。批量解码期间禁止用户改楼层，或丢弃过期结果 |
| 坐标与纹理方向 | `QImage` 第 0 行在上；`worldRect.y` 是下边界；画布将图片上传纹理并按世界矩形绘制 | 上传纹理/计算 UV 时要明确 Y 翻转；保持最近邻采样，不启用线性过滤，否则 1 px 白点会被放大成糊块。`worldRect` 仅做轴对齐比例缩放，不要做 `QImage` 顶部原点与左下世界原点的混淆 |
| 字节格式 | 归一化显式转 `QImage::Format_RGBA8888`；读取 `scanLine` 按 R,G,B,A 顺序改四字节 | 不要改成 `Format_ARGB32` 或预乘 alpha；跨平台字节序处理不要依赖 `QRgb` 结构体布局。若上传 GL，确认使用非预乘 RGBA 纹理并用 alpha 作点遮罩 |
| 文件路径编码 | 全部 Qt Unicode 路径 API，中文/空格路径可用；日志用 `toNativeSeparators` | Ubuntu 默认 UTF-8，继续用 Qt 路径 API；测试含空格、中文及重音字符的文件名；JSON 保存为 UTF-8 无 BOM。不要用 `toLocal8Bit()` 拼系统命令 |

### 5.4 推荐的新实现算法（与语言无关）

```text
输入：selectedPaths[]，目标楼层 floor（在开始时锁定）

1. 分类：
   images = 后缀在图片集合的路径
   jsons  = 后缀为 .json 的路径
   若同时出现 PCD/PLY 与 images/jsons → 整批报错“不能混选”，结束。
2. 为每个 JSON 找目标图片：
   image 字段非空 → 只取文件名，拼到 JSON 同目录；
   否则按后缀顺序尝试 <json 主干>.<ext>；
   不存在 → 记录错误。
3. 以目标图片的规范绝对路径（Linux 区分大小写）建计划项并保持首次出现顺序；
   同一图片有多个不同 JSON → 记录歧义错误；同一路径重复只保留一次。
4. 对每个计划项：
   a. 若显式 JSON 存在 → 读其字节作为元数据；失败就记错，不退回内嵌。
      b. 否则若图片是 PNG 且 QImageReader.text("ant_ui.world_rect_m") 非空 → 用内嵌矩形；不读同名 JSON。
      c. 否则若 <image 主干>.json 存在 → 读它作为元数据。
      d. 否则记错“缺少世界坐标”。
   e. 在 QImageReader.read() 之前取 text；随后解码完整图片。
   f. 解析 JSON 或内嵌矩形，校验宽高、文件名，算 worldRect。
   g. 读合法内嵌颜色 → 按配色精确匹配；否则有 alpha 通道 → 用 alpha；否则 → 亮度映射；RGB 统一置白。
   h. 统计 alpha>0；为 0 → 记错。得到 PendingLayer。
5. 若错误列表非空 → 显示全部错误，文档/图层完全不变，结束。
6. 全成功 → 给每层分配新 id，按计划顺序一次性替换目标楼层的旧导入内容；
   把来源切到导入图层，刷新纹理与编辑状态，按 unionRect 取景，发布成功状态。
```

### 5.5 给新项目的最小验收建议

- 先用单元测试固定“元数据解析 + 归一化”的纯函数，再接 UI；不要只靠人工点按钮验收。
- 对每张成功导入的图层断言：格式 `RGBA8888`、可见像素数、`worldRect`、`resolution`、`sourceName`、顺序；对失败批次断言旧图层 `id` 和矩形完全不变。
- 在 Ubuntu 上至少覆盖：大小写仅不同但内容不同的文件名、含空格/中文的路径、PNG 及至少一种额外格式（如 JPEG 或 WebP，确认插件已安装）、显式 JSON 覆盖内嵌、无坐标图片被拒绝。
- 若需要与 `ant_ui` 的 `pcd转png` 产物互通，增加一个真实自包含 PNG 的回归：不透明 RGB、双 `tEXt` 块、只选该 PNG 导入时得到与转换端一致的可见像素数和 `worldRect`。

## 6. 验收场景与现有自动化覆盖

### 6.1 核心验收场景

| 编号 | 场景 | 通过标准 |
| --- | --- | --- |
| AC-IMP-01 | 4×4 无 alpha 灰度图，白底黑点两处，配 `origin=(-1,-2)`、`resolution=0.5` 的 JSON；只选 PNG 或只选 JSON | `worldRect=(-1,-2,2,2)`；输出 RGBA8888 白点、背景透明，可见点像素=2；来源切到导入，可显示、橡皮擦可用；`sourceLabel` 对应图片文件名 |
| AC-IMP-02 | 4×4 透明背景白色 RGBA 点图（两点 alpha=255），带同名 JSON；另测 RGBA 但 alpha 全 255 的白底图 | 前者 alpha 直接保留，可见像素=2；后者因为“存在 alpha 通道”会被判为全部可见（明确记录这一边界，不误以为会按亮度找黑点） |
| AC-IMP-03 | `pcd转png` 生成自包含不透明 RGB PNG，同时故意放一份改变位置/分辨率的同名旧 JSON；只选 PNG；再显式选该旧 JSON | 只选 PNG：使用内嵌 `ant_ui.world_rect_m`，旧 JSON 不得带偏；显式 JSON：位置使用 JSON，但合法内嵌配色仍可恢复原掩码；显式 JSON 无效时直接失败，不降级到内嵌 |
| AC-IMP-04 | 一次选择两张不同世界矩形的图片（或两个 JSON）导入 | 生成 2 个独立图层，按批处理输入中首次出现的顺序排列，各有自己的 `worldRect`；后一张在上；两者都归当前楼层；相机按两者并集取景 |
| AC-IMP-05 | 两张图中第一张合法、第二张 dims/名称不符、JSON 无法解析或全白/全透明；然后修正第二张重试 | 第一次返回失败、有逐文件中文错误，旧图层的 id/矩形/像素完全不变；修正后重试成功整批替换 |
| AC-IMP-06 | 同一图片同时被两个不同 JSON 指向；本地多选一批同时包含 PCD 与 PNG/JSON；取消文件选择 | 前两种整批报错且画布不变；取消不产生任何状态/图层变更 |
| AC-IMP-07 | 只用 JSON 导入，`image` 指向同名图片；去掉 `image` 字段、把图片改为 `jpg`；换用仅有 `bounds_world_xy_m` 的兼容 JSON | 有 `image` 按它找同目录图片；无字段按后缀顺序找到同名图片；兼容 JSON 按回退规则算 `worldRect`；缺坐标/缺图片时有明确错误 |
| AC-IMP-08 | 重复导入当前楼层：先导入一批两张，再导入一张；切换其他楼层再操作 | 当前楼层的旧导入点云/旧点图被新一批整体替换，不追加；其他楼层数据不变 |
| AC-IMP-09 | Ubuntu 上使用 `/` 路径，含空格/中文的文件名，仅大小写不同的两个图片名同批或相邻；验证 JPEG/WebP 插件 | 路径与文件名正确定位；大小写不同的文件按 Linux 语义独立处理，不误去重；已安装插件的格式能导入，缺失插件时有可理解的解码错误，不崩溃 |

### 6.2 现有自动化用例（当前源码中已存在）

| 测试程序 / 文件 | 用例 | 覆盖重点 |
| --- | --- | --- |
| `ant_ui_json_page_test` / [json_editor_page_test.cpp](src/ant_ui/test/gui/json_editor_page_test.cpp) | `JsonEditorPage.ImportPngJsonAsPointCloudImage` | 普通 PNG+JSON：白底黑点→透明底白点、`worldRect`、无原始点数据但可显示/橡皮擦可用、来源 `imported`；只选 JSON 按 `image` 找图 |
| 同上 | `JsonEditorPage.ImportBitmapWithSidecarAndRejectUnpositionedImage` | BMP+同名 JSON 可导入；无坐标 BMP 被拒并保留旧图层 |
| 同上 | `JsonEditorPage.PngBatchImportsMultipleLayersAndIsAtomicOnFailure` | 多张独立图层、选择顺序、各自矩形；任一张无可见像素整批失败且旧层 id/矩形不变；多个 JSON 批量 |
| 同上 | `JsonEditorPage.ImportPngFromVehicleJson` | 车体 PNG、JSON 两种选择路径，写入缓存后导入一个图层并可切换来源 |
| 同上 | `JsonEditorPage.ImportPngRejectsInvalidPairing` | 宽高不符拒绝、全白无可见像素拒绝、缺图 JSON 拒绝，失败保留旧图层 |
| 同上 | `JsonEditorPage.PcdToPngRoundTripsPlacementWithoutChangingCanvas` | 当前自包含 PNG：自定义保存位置、不写 JSON、不透明 RGB、双内嵌文本、自定义配色恢复精确掩码、旧同名 JSON 不带偏、取消覆盖保护 |
| 同上 | `JsonEditorPage.SaveEditedPngWritesSidecarForReimport` | 编辑后的透明点图另存 PNG+JSON 可再次导入 |

> 上表来自当前测试代码，本次仅编写文档，未重新编译或执行这些用例；发布验收请复跑并将实际结果另存。

## 7. 边界、已知实现细节与未覆盖事项

1. **不是原始点云**：图片导入不会产生 PCD 点数据、点云点数、真实 Z 值或高度带过滤结果；`pcd转png` 的像素已经滤掉了高度带外的点，导入时无法恢复。它适合做二维障碍点图层，不适合做三维测量。
2. **不是彩色底图转换器**：归一化会把所有可见像素 RGB 置白、仅保留 alpha 掩码；原图颜色不用于画布（只有内嵌配色/`colors`/亮度用于判断哪些像素是点）。如果要保留影像原色，应另设图层类型，不要复用该接口。
3. **位置只支持轴对齐矩形**：没有旋转、仿射/透视、瓦片金字塔、投影坐标转换或自动配准。坐标系由生产端保证，单位按米。
4. **当前 import 端不校验点图与地图是否真的匹配**：单图路径仅提示，批量路径没有该提示；不会自动平移、缩放或旋转图片，也不会因为距离远而拒绝导入。
5. **图片导入归当前楼层**：忽略 `map_transforms.yaml` 的 `floor` 和显示变换；多楼层地图需要用户先切到目标楼层，或由你的新项目自行增加楼层选择适配。
6. **当前本机批量在 GUI 线程解码**：没有工作线程，无显式像素数上限，只受 Qt/QImage 分配与内存约束；异常大图、恶意尺寸图片可能造成阻塞/内存压力。Ubuntu 新项目建议在 worker 中解码并加像素上限/超时与取消。
7. **保留历史兼容分支**：`bounds_world_xy_m` 回退、亮度推断和 `colors` 255 提示都是兼容旧 pcd2grid/外部图的能力，不是新文件格式最可靠的方式。新格式推荐明确写 `origin_lower_left_xy_m`、`resolution_m_per_pixel`、尺寸和 `image`；能控制生成端时优先用透明 RGBA 掩码 PNG 或带 `ant_ui.point_cloud_colors` 的 PNG。
8. **旧文档会过时**：第 4.5 节所列的 `pcd转png` 变化、批量图片和 `ant_ui.point_cloud_colors` 是当前源码新增/变化的内容。仓库内旧摘要与上一份根目录文档《点云图转PNG与去除多余点功能需求及实现说明.md》按 2026-12-19 的旧版本编写，涉及 `pcd转png` 的细节请用本文件或当前代码重新核对。
9. **推荐新项目新增的保护**：不接受无坐标图片；拒绝超限尺寸；每条错误携带文件与错误码；导入前复制/锁定文档状态，成功后一次提交；不做跨目录 `image` 查找。以上是建议，不是当前 `ant_ui` 已实现的行为。

## 8. 参考资料与源码索引

- [ant_ui README.md](src/ant_ui/README.md)：功能总览；其中图片导入、`pcd转png`、车体导入与配置键说明可作为人工核对入口。
- [点云栅格图层与后续编辑扩展.md](src/ant_ui/docs/点云栅格图层与后续编辑扩展.md)：图层模型、橡皮擦、保存编辑 PNG 的完整契约；其中 4.5 节对 PNG+JSON 的口径部分已被后续源码更新，具体以本文第 4.5 节和当前源码为准。
- [安装编译使用-Ubuntu笔记本.md](src/ant_ui/docs/安装编译使用-Ubuntu笔记本.md)：Ubuntu 20.04/22.04、Qt 5.12+ 的参考构建环境。
- [JSON 解析与导入实现](src/ant_ui/src/tool/json_editor_page.cpp)：`parsePngSidecarJson`、`normalizePngAlphaImage`、`loadPngPointCloudData`、`importPngPointCloudSelectionBatch`、`importPngPointCloudData`、`importVehiclePngPointCloud`。
- [PNG 元数据与配色实现](src/ant_ui/src/view/point_cloud_grid_export.cpp)：`parsePointCloudPngWorldRect`、`parsePointCloudPngColors`、`stylePointCloudPointImage`、`savePointCloudPngWithWorldRect`。
- [图层模型](src/ant_ui/include/ant_ui/view/map_image_layer.h) 与 [现有导入测试](src/ant_ui/test/gui/json_editor_page_test.cpp)。
- [点云图转PNG与去除多余点功能需求及实现说明.md](点云图转PNG与去除多余点功能需求及实现说明.md)：上一份文档，基线较早；其 `pcd转png` 的“透明输出、固定同目录、20 万点加载上限”等表述已被后来的源码更新，本文第 4.5 节列出差异，不可两份互相矛盾地直接交付。

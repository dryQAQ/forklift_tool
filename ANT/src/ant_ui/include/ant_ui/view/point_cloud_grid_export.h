/**
 * @file point_cloud_grid_export.h
 * @brief 点云 → XY 俯视障碍栅格（PNG + 坐标/参数 JSON）
 *
 * 复用 third_party/pcd2grid（C++14，无 PCL/OpenCV/Boost）：
 *   - PMF 或固定地面高度去地面；
 *   - maxHeight / maxZ 高度过滤；
 *   - 按分辨率做 XY 栅格化（黑色=障碍，白色=背景）；
 *   - 输出 pcd2grid 同 schema 的 metadata JSON。
 *
 * 本模块只做数据转换与文件写盘，不碰 Qt 控件，可在后台线程构建、GUI 线程保存。
 * 坐标约定与 pcd2grid 一致：图片右方 +X、上方 +Y；像素 u 向右、v 向下。
 */
#ifndef ANT_UI_VIEW_POINT_CLOUD_GRID_EXPORT_H
#define ANT_UI_VIEW_POINT_CLOUD_GRID_EXPORT_H

#include <QColor>
#include <QImage>
#include <QRectF>
#include <QString>
#include <QStringList>

#include <cstdint>

#include "ant_ui/view/point_cloud.h"

namespace ant_ui
{
namespace view
{

/** @brief 点云栅格导出的参数；与导出对话框一一对应。 */
struct PointCloudGridOptions
{
  /** @brief 米/像素；0.05 = 20 px/m。 */
  double resolution{0.05};
  /** @brief 图片四周留白（米）。 */
  double padding{1.0};
  /** @brief 每个像素至少多少点才判为障碍。 */
  int minPoints{1};

  /** @brief true = 固定地面高度；false = PMF（渐进形态学滤波）。 */
  bool fixedGround{false};
  /** @brief 固定模式下的地面 Z（米）。 */
  double groundZ{0.0};
  /** @brief 地面上方此高度内视为地面（米）。 */
  double groundThreshold{0.3};
  /** @brief PMF 格网边长（米）。 */
  double groundGrid{0.5};
  /** @brief PMF 最大窗口（奇数，>=3）。 */
  int groundWindow{33};
  /** @brief PMF 坡度容忍参数。 */
  double groundSlope{0.15};

  /** @brief 是否启用相对局部地面的高度上限。 */
  bool hasMaxHeight{true};
  /** @brief 相对局部地面的高度上限（米）；默认 2 m 可过滤天花板/高架。 */
  double maxHeight{2.0};
  /** @brief 是否启用绝对 Z 上限。 */
  bool hasMaxZ{false};
  /** @brief 绝对 Z 上限（米）。 */
  double maxZ{0.0};

  /**
   * @brief 图像/PMF 格网的最大单元数；**0 = 不限制像素数**（只受内存限制）。
   *
   * 默认 2000 万用于「导入点云后自动出图」：画布纹理没必要跟着离群点一起膨胀。
   * 「导出图片」对话框会显式置 0，让用户选的 m/px 真正生效，不再按像素数拦截。
   */
  std::uint64_t maxCells{20000000};

  /**
   * @brief true = 输出**透明背景的 RGBA 点图**（每个去地面/限高后的保留点画 1 px，
   *        背景 alpha=0）；false = 兼容旧行为的 8 位灰度障碍栅格（0=障碍，255=背景）。
   *
   * 点图用于画布显示：白色点 + 透明背景，画布着色器再按主题给点上色；
   * 隐藏的旧「导出图片」保持 false，仍输出灰度障碍 PNG。
   */
  bool transparentPoints{false};
};

/**
 * @brief 导入点云后画布自动出图使用的高度参数（固定 Z=0 绝对高度）。
 *
 * 需求 2：以 Z=0 为地面，剔除 z ≤ 0.10 m，只保留 0.10 m < z ≤ 0.40 m 的点。
 * 手动「导出图片」仍使用导出对话框里的用户参数，不受这三个常量影响。
 */
constexpr double kPointCloudDisplayGroundZ = 0.0;
constexpr double kPointCloudDisplayMinHeightM = 0.10;
constexpr double kPointCloudDisplayMaxHeightM = 0.40;

/**
 * @brief 可作为点云图导入的常见光栅图片后缀（小写、不含点）。
 *
 * 是否真的可解码仍由 QImageReader 按文件内容确认；SVG 等矢量图和动图的多帧
 * 不作为独立图层导入（动图只取首帧）。
 */
QStringList pointCloudRasterImageSuffixes();
bool isPointCloudRasterImageSuffix(const QString& suffix);
/** @brief 本机/车体文件选择框共用的图片通配符（如 `*.png`）。 */
QStringList pointCloudRasterImagePatterns();

/**
 * @brief 画布自动出图（导入点云后生成透明 RGBA 点图）的默认参数。
 *
 * 固定地面 Z=0、地面阈值 0.10 m、相对地面高度上限 0.40 m、透明点图模式；
 * 分辨率/留白/像素上限沿用 PointCloudGridOptions 默认值。
 */
PointCloudGridOptions pointCloudDisplayGridOptions();

/**
 * @brief 「pcd转png」按钮使用的出图参数。
 *
 * 过滤与自动出图相同，但显式关闭像素总量限制：不自动调大分辨率，也不按
 * 单边像素截断。最终只受进程内存/QImage 尺寸上限约束。
 */
PointCloudGridOptions pointCloudPngConversionGridOptions();

/** @brief 一次转换的统计信息，用于成功提示与日志。 */
struct PointCloudGridSummary
{
  int widthPx{0};
  int heightPx{0};
  double resolution{0.0};
  double originX{0.0};
  double originY{0.0};
  std::uint64_t inputPoints{0};
  std::uint64_t validPoints{0};
  std::uint64_t groundPoints{0};
  std::uint64_t projectedPoints{0};
  /** @brief 占用像素数：灰度模式=障碍像素；透明点图模式=有保留点的像素。 */
  std::uint64_t occupiedPixels{0};
};

/** @brief 转换结果：灰度图 + metadata JSON 文本 + 统计。 */
struct PointCloudGridResult
{
  QImage image;
  QString metadataJson;
  PointCloudGridSummary summary;
};

/**
 * @brief 把栅格统计换算成画布世界矩形（左、下、宽、高，单位米）。
 *
 * 坐标约定与 pcd2grid 一致：`originX/originY` 是图片左下角外边界，
 * 宽 = `widthPx * resolution`，高 = `heightPx * resolution`。
 * 尺寸/分辨率无效或非有限时返回空 QRectF。
 */
QRectF pointCloudGridWorldRect(const PointCloudGridSummary& summary);

/**
 * @brief 按点云范围和上限自动调大分辨率（只增不减）。
 *
 * 目的：导入后自动出图时没有导出对话框可让用户改参数，必须保证不会因为
 * 离群点或超长地图把图片撑到几十万像素。默认参数（0.05 m/px、留白 1 m、
 * maxCells=2000 万）能放下的点云原样返回；否则把 resolution 提高到同时满足：
 *   - `ceil(宽/res)+2` × `ceil(高/res)+2` ≤ maxCells（maxCells>0 时；0 = 不限制）；
 *   - 单边像素 ≤ maxDimension（maxDimension>0 时）。
 *
 * 空点云、无有效 XYZ、参数无效时返回原 options。
 */
PointCloudGridOptions fitPointCloudGridOptionsToExtent(const PointCloud& cloud,
                                                       PointCloudGridOptions options,
                                                       int maxDimension = 8192);

/**
 * @brief 在内存中生成图像与 metadata JSON（不写文件，可放在工作线程）。
 *
 * `options.transparentPoints=true` 时输出透明背景 RGBA 点图（最终保留点各 1 px）；
 * false 时输出旧的 8 位灰度障碍栅格。两种模式都共用 pcd2grid 的去地面/限高算法。
 * `options.maxCells=0` 表示不限制像素数：按分辨率与点云范围出图，仅在内存/QImage
 * 分配失败时返回中文错误（导出图片走这条路径）。
 *
 * @param cloud          输入点云（画布显示坐标，已应用显示变换）
 * @param options        转换参数
 * @param outputFileName 输出 PNG 文件名（只写入 metadata.image；可为空）
 * @param result         成功时填充
 * @param error          失败时写入中文错误说明
 * @return 是否成功；失败时不写任何文件（本函数不写文件）
 */
bool buildPointCloudGrid(const PointCloud& cloud,
                         const PointCloudGridOptions& options,
                         const QString& outputFileName,
                         PointCloudGridResult* result,
                         QString* error = nullptr);

/**
 * @brief 把转换结果写成 `<name>.png` + `<name>.json`（在 GUI 线程调用）。
 *
 * PNG 用 QSaveFile 原子写；JSON 与 PNG 同目录、同主文件名。
 * PNG 写成功但 JSON 失败时保留 PNG，并返回 false + 明确错误。
 */
bool savePointCloudGrid(const PointCloudGridResult& result,
                        const QString& pngPath,
                        QString* error = nullptr);

/**
 * @brief 保存带世界坐标和画布配色的 PNG（不写同名 JSON）。
 *
 * 世界矩形以 PNG 标准 tEXt 文本块 `ant_ui.world_rect_m` 写入，文本为
 * `[x, y, width, height]`（米，左下角及图像宽高）；颜色另写入
 * `ant_ui.point_cloud_colors`。写盘使用 QSaveFile 原子提交；
 * 编码、坐标校验或写盘失败时不替换旧文件。Qt 5.12 的 PNG 写入器不会保存
 * setText，因此先编码，再在首个 IDAT 前插入文本块并重新读取核对（Qt 5.12
 * 只在 IDAT 前读取 PNG 文本）。
 */
bool savePointCloudPngWithWorldRect(const QImage& image,
                                    const QRectF& worldRect,
                                    const QColor& background,
                                    const QColor& pointColor,
                                    const QString& pngPath,
                                    QString* error = nullptr);

/**
 * @brief 解析 PNG 内嵌的 `ant_ui.world_rect_m` 世界矩形。
 *
 * 世界矩形按图片实际宽度给出 resolution（width / imageWidth）。格式非法、
 * 世界矩形无效时返回 false 并写中文错误。
 */
bool parsePointCloudPngWorldRect(const QString& text,
                                 const QSize& imageSize,
                                 QRectF* worldRect,
                                 double* resolution,
                                 QString* error = nullptr);

/**
 * @brief 把透明点掩码绘成“当前画布底色 + 当前点云颜色”的不透明 PNG。
 *
 * 掩码 alpha>0 的像素用点云颜色（含 alpha 时与底色混合），其余像素用画布
 * 底色。输出为 Format_RGB32，不抗锯齿、不扩张点，每个保留点仍是 1 px。
 */
QImage stylePointCloudPointImage(const QImage& alphaMask,
                                 const QColor& background,
                                 const QColor& pointColor);

/**
 * @brief 解析 PNG 内嵌的颜色元数据 `ant_ui.point_cloud_colors`。
 *
 * 文本为 JSON：`{"background":[r,g,b,a],"point":[r,g,b,a]}`。导入端据此从
 * 最终配色 PNG 精确恢复点掩码，不依赖明暗阈值或颜色对比度。
 */
bool parsePointCloudPngColors(const QString& text,
                              QColor* background,
                              QColor* pointColor,
                              QString* error = nullptr);

/**
 * @brief 是否是本程序「pcd转png」生成的 PNG 图片。
 *
 * 判定条件：路径以 .png 结尾、内容可被 Qt 识别为 PNG，并且同时内嵌
 * `ant_ui.world_rect_m`（世界矩形）和 `ant_ui.point_cloud_colors`（画布配色）
 * 两个合法文本块。当前只有 pcd转png 会写入这两个块；普通 PNG+JSON、
 * 编辑点云另存 PNG、导出点云 PNG 以及 JPEG/BMP 等其他格式都会返回 false。
 *
 * @param error 可选：失败时写入中文原因（含文件名与缺少的元数据）。
 */
bool isPointCloudPngConversionImage(const QString& path, QString* error = nullptr);

}  // namespace view
}  // namespace ant_ui

#endif  // ANT_UI_VIEW_POINT_CLOUD_GRID_EXPORT_H

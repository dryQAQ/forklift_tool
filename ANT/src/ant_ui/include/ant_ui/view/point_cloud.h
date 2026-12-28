/**
 * @file point_cloud.h
 * @brief 点云：文件解析、抽稀、体素降采样（不依赖 PCL / OpenCV）
 *
 * 只覆盖部署工具实际用到的能力：
 *   - 读 PCD（ascii / binary）与 PLY（ascii / binary_little_endian）
 *   - 按固定间隔抽稀（工具 `downsamplePointCloud` 的做法）
 *   - 按网格保留代表点（工具 `removeFloorByGrid` 的思路）
 *   - 画布上的点云着色（默认单色 #55aaff；可选单色/高度渐变/跟随画布）
 *
 * 刻意不实现 `binary_compressed`（需要 LZF 解压）：
 * 遇到时明确报错，而不是给出半份数据。
 */
#ifndef ANT_UI_VIEW_POINT_CLOUD_H
#define ANT_UI_VIEW_POINT_CLOUD_H

#include <QColor>
#include <QJsonArray>
#include <QList>
#include <QMap>
#include <QString>
#include <QVector3D>

#include <cstddef>
#include <vector>

namespace ant_ui
{
namespace view
{

struct Point3f
{
  float x{0.0f};
  float y{0.0f};
  float z{0.0f};
  float intensity{0.0f};
};

struct PointCloud
{
  std::vector<Point3f> points;

  bool isEmpty() const { return points.empty(); }
  std::size_t size() const { return points.size(); }
  void clear() { points.clear(); }

  /** @brief 包围盒；空点云返回全 0。 */
  void bounds(QVector3D* minCorner, QVector3D* maxCorner) const;
};

struct PointCloudLoadResult
{
  bool ok{false};
  PointCloud cloud;
  QString error;
  QString format;  // "pcd-ascii" / "pcd-binary" / "pcd-binary-compressed" / "ply-ascii" / "ply-binary"
  std::size_t skippedPoints{0};
};

/**
 * @brief 地图/点云共用的 XY 包围盒（不含 z）。
 *
 * 坐标系一致性只看平面：JSON v2 多楼层地图的各层 z 都在同一范围（约 -2.4 ~ -0.9），
 * 楼层之间差在 x/y；用 z 判断会把"同一层"误判成不同层。
 */
struct XyBounds
{
  bool valid{false};
  double minX{0.0};
  double minY{0.0};
  double maxX{0.0};
  double maxY{0.0};

  double width() const { return maxX - minX; }
  double height() const { return maxY - minY; }
  double centerX() const { return (minX + maxX) * 0.5; }
  double centerY() const { return (minY + maxY) * 0.5; }
};

/** @brief 点云的 XY 包围盒；空点云返回 valid=false。 */
XyBounds pointCloudXyBounds(const PointCloud& cloud);

/**
 * @brief 两个 XY 包围盒的最近距离（米）。
 *
 * 相交/包含 = 0；任一无效 = 正无穷（表示"无法比较"）。
 */
double xyGapMeters(const XyBounds& first, const XyBounds& second);

/**
 * @brief 导入点云的**显示变换**（只改内存显示坐标，不写回 PCD/地图）。
 *
 * 语义与 `map_transforms.yaml` 一致：绕坐标原点旋转 yaw，再平移 (dx, dy, dz)：
 *   x' = cos·x − sin·y + dx
 *   y' = sin·x + cos·y + dy
 *   z' = z + dz
 * 仅支持平面旋转（yaw）；文件里若有 roll/pitch 会被忽略并记录警告。
 */
struct PointCloudDisplayTransform
{
  bool enabled{false};
  double dx{0.0};
  double dy{0.0};
  double dz{0.0};
  double yawRad{0.0};
};

/**
 * @brief 让点云包围盒中心（按给定 yaw 绕原点旋转后）落到目标包围盒中心。
 *
 * 任一包围盒无效、且平移/旋转都小于阈值时返回 disabled。
 */
PointCloudDisplayTransform alignPointCloudToBounds(const XyBounds& cloud,
                                                   const XyBounds& target,
                                                   double yawRad = 0.0);

/**
 * @brief 应用显示变换：绕坐标原点旋转 yaw + 平移 (dx, dy, dz)。
 *
 * z 会加 dz（高度着色随之变化）；intensity 原样保留。未启用返回原样副本；
 * 空点云返回空点云。
 */
PointCloud applyPointCloudDisplayTransform(const PointCloud& cloud,
                                           const PointCloudDisplayTransform& transform);

/**
 * @brief 对 XY 包围盒应用显示变换（旋转四角后取 AABB）。
 *
 * 用完整点云的包围盒做边界，避免显示抽稀把最大/最小坐标采丢；未启用变换时
 * 返回原包围盒。
 */
XyBounds transformPointCloudBounds(const XyBounds& bounds,
                                   const PointCloudDisplayTransform& transform);

/** @brief 按扩展名自动识别 PCD / PLY。 */
PointCloudLoadResult loadPointCloudFile(const QString& path);

/**
 * @brief 直接解析内存中的点云数据（协议 `op:"pointcloud"` 用）。
 *
 * @param format "pcd" / "ply"（扩展名或 content 里的 format 字段）；
 *               为空时按 PCD/PLY 文件头自动判断。
 * @param maxPoints 点数上限：超过时按体素降采样，而不是拒绝（车体一帧 5 万点
 *                  是常态，超过上限说明该降采样了）。
 */
PointCloudLoadResult loadPointCloudData(const QByteArray& data, const QString& format,
                                        std::size_t maxPoints = 200000);

/** @brief 从 `[[x,y,z],...]` 数组构造点云（协议 `content.mode:"data"` 用）。 */
PointCloud loadPointCloudFromXyzArray(const QJsonArray& points, int* skipped = nullptr);

/** @brief 按固定间隔保留一个点（factor=1 表示不抽稀）。 */
PointCloud decimate(const PointCloud& source, int factor);

/** @brief 体素降采样：每个 leaf^3 格子保留一个代表点。 */
PointCloud voxelDownsample(const PointCloud& source, double leafSize);

/**
 * @brief 只保留 z 在 [minZ, maxZ] 范围内的点（用于"去地面"类操作）。
 */
PointCloud filterByHeight(const PointCloud& source, double minZ, double maxZ);

// ------------------------------------------------------------ 画布着色 --
// 纯函数集：不读配置、不碰 GL，设置窗口预览与 GlMapView 共用同一份实现。

/** @brief 画布点云着色方式；Single 是默认值（未配置时点云为 #55aaff 浅蓝）。 */
enum class PointCloudColorMode
{
  /** @brief 单色，默认 #55aaff。 */
  Single,
  /** @brief 自定义低处/高处两色，按点 z 线性插值。 */
  Gradient,
  /** @brief 跟随画布底色自动取对比色（深底亮蓝→亮黄，浅底深蓝→深橙）。 */
  Auto,
};

/** @brief 解析模式字符串；空串/未知值返回 fallback（默认 Single）。 */
inline PointCloudColorMode pointCloudColorModeFromKey(
    const QString& key, PointCloudColorMode fallback = PointCloudColorMode::Single)
{
  const QString normalized = key.trimmed().toLower();
  if (normalized == QStringLiteral("single"))
  {
    return PointCloudColorMode::Single;
  }
  if (normalized == QStringLiteral("gradient"))
  {
    return PointCloudColorMode::Gradient;
  }
  if (normalized == QStringLiteral("auto"))
  {
    return PointCloudColorMode::Auto;
  }
  return fallback;
}

/** @brief 模式的稳定字符串（写 QSettings / 比较用）：single / gradient / auto。 */
inline QString pointCloudColorModeKey(PointCloudColorMode mode)
{
  switch (mode)
  {
    case PointCloudColorMode::Gradient:
      return QStringLiteral("gradient");
    case PointCloudColorMode::Auto:
      return QStringLiteral("auto");
    case PointCloudColorMode::Single:
      break;
  }
  return QStringLiteral("single");
}

/** @brief 解析后的点云绘制颜色；image 是导入点云出图（栅格）后的颜色。 */
struct PointCloudDisplayColors
{
  QColor low;
  QColor high;
  QColor image;
};

/** @brief 默认单色点云颜色（#55aaff）：配置/本机覆盖都没有时使用。 */
inline QColor defaultPointCloudColor()
{
  return QColor(0x55, 0xAA, 0xFF);
}

/**
 * @brief 计算画布上的点云绘制颜色。
 *
 * 规则：
 *   - Single（默认）：使用 single；无效时 #55aaff；三色一致。
 *   - Gradient：low/high 都有效时使用，image=high；任一无效则整体回退默认单色。
 *   - Auto：按底色明暗取对比色，image=high；底色无效按深底。
 */
inline PointCloudDisplayColors resolvePointCloudDisplayColors(
    const QColor& background, PointCloudColorMode mode, const QColor& single,
    const QColor& low, const QColor& high)
{
  if (mode == PointCloudColorMode::Auto)
  {
    const bool dark = !background.isValid() || background.lightnessF() < 0.5;
    PointCloudDisplayColors colors;
    colors.low = dark ? QColor(74, 127, 224) : QColor(31, 79, 184);
    colors.high = dark ? QColor(255, 210, 77) : QColor(209, 84, 26);
    colors.image = colors.high;
    return colors;
  }

  if (mode == PointCloudColorMode::Gradient && low.isValid() && high.isValid())
  {
    PointCloudDisplayColors colors;
    colors.low = low;
    colors.high = high;
    colors.image = high;
    return colors;
  }

  const QColor chosen = single.isValid() ? single : defaultPointCloudColor();
  return PointCloudDisplayColors{chosen, chosen, chosen};
}

/**
 * @brief 规范化后的点云颜色覆盖值（写 QSettings 用）。
 *
 * 默认单色 #55aaff 表示为 `mode="single"`、`single="#55aaff"`；不在此结构里判断
 * “是否默认”（是否写/删本机覆盖键由 MainWindow 按“颜色是否真的改动”决定）。
 */
struct PointCloudColorOverrides
{
  QString mode;    // single / gradient / auto
  QString single;  // #rrggbb；仅 single 非空
  QString low;     // #rrggbb；仅 gradient 非空
  QString high;    // #rrggbb；仅 gradient 非空
};

/**
 * @brief 把设置窗口的原始输入规范化为可落盘的覆盖值。
 *
 * gradient 必须两色都有效，否则整体回退默认单色；未知模式回退 Single。
 */
inline PointCloudColorOverrides makePointCloudColorOverrides(
    const QString& modeKey, const QColor& single, const QColor& low, const QColor& high)
{
  PointCloudColorOverrides overrides;
  const PointCloudColorMode mode = pointCloudColorModeFromKey(modeKey);
  if (mode == PointCloudColorMode::Auto)
  {
    overrides.mode = pointCloudColorModeKey(mode);
    return overrides;
  }
  if (mode == PointCloudColorMode::Gradient)
  {
    if (low.isValid() && high.isValid())
    {
      overrides.mode = pointCloudColorModeKey(mode);
      overrides.low = low.name();
      overrides.high = high.name();
      return overrides;
    }
    // 渐变缺色：整体回退默认单色，不落半套配置。
    overrides.mode = pointCloudColorModeKey(PointCloudColorMode::Single);
    overrides.single = defaultPointCloudColor().name();
    return overrides;
  }
  overrides.mode = pointCloudColorModeKey(PointCloudColorMode::Single);
  overrides.single = (single.isValid() ? single : defaultPointCloudColor()).name();
  return overrides;
}

/**
 * @brief 「不区分楼层」的点云键值。
 *
 * 与工具 `forklift_nav_deploy/point_cloud/point_cloud_manager.h` 的
 * `PointCloudManager::kAllFloors` 取同一个值（0），便于两边语义对齐。
 * 地图楼层号从 1 开始（`meta.json` / 站点 `floor`），0 不会与真实楼层相撞。
 */
constexpr int kPointCloudAllFloors = 0;

/**
 * @brief 某个楼层可见的点云来源（只给指针，不拷贝数据）。
 *
 * 规则：
 *   - 导入点云按楼层存：优先取**本层**那一份；
 *   - 本层没有时回退到 `kPointCloudAllFloors` 那一份（导入时未指定楼层的情况）；
 *   - 外部实时点云不分楼层，任何楼层都可见。
 */
struct PointCloudFloorSelection
{
  const PointCloud* imported{nullptr};
  const PointCloud* external{nullptr};
};

/**
 * @brief 按当前楼层挑选可见的点云来源。
 *
 * 纯函数：不碰 Qt 控件、不碰 GL，便于单测与在无显示器环境运行。
 *
 * @param importedByFloor 每楼层一份导入点云（键见 kPointCloudAllFloors）
 * @param external        外部实时点云；nullptr 表示没有
 * @param floor           当前楼层
 */
PointCloudFloorSelection selectPointCloudsForFloor(
    const QMap<int, PointCloud>& importedByFloor, const PointCloud* external, int floor);

/**
 * @brief 把两份点云拼成一份（"同时"模式叠加显示用）。
 *
 * 先 first 后 second，顺序稳定；每次切楼层合并一次，不参与逐帧渲染。
 */
PointCloud mergePointClouds(const PointCloud& first, const PointCloud& second);

/**
 * @brief 点云与各楼层地图的坐标系匹配结果。
 *
 * 背景：JSON v2 地图一个文件可包含多个楼层，各楼层使用**各自独立的坐标帧**
 * （样例 `load` 图三层分别位于 y≈+300 / y≈0 / y≈-197，整个文件 42.5 m × 502 m）。
 * 导入点云沿用 PCD 原始坐标，因此"同一楼层"不等于"同一坐标系"。
 */
struct FloorFrameMatch
{
  bool hasCloud{false};
  bool hasCurrentFloor{false};
  bool sameAsCurrent{false};

  XyBounds cloud;
  XyBounds currentFloor;
  XyBounds bestFloor;

  double currentGapMeters{0.0};
  double bestGapMeters{0.0};

  int bestFloorNumber{0};
  /** @brief 置信：最近楼层不是当前楼层，且最近层在容差内、当前层超出容差。 */
  bool bestIsOther{false};
  /** @brief 与点云相距不超过容差的楼层（按楼层号升序；含当前楼层）。 */
  QList<int> matchingFloors;
};

/**
 * @brief 计算点云与各楼层地图的坐标系匹配。
 *
 * 纯函数：不碰 Qt 控件、不碰 GL，便于单测与在无显示器环境运行。
 *
 * @param cloud         点云 XY 包围盒（invalid 时直接返回空结果）
 * @param floorBounds   楼层号 → 该层地图（站点）XY 包围盒；没有站点的层可不出现
 * @param currentFloor  当前编辑楼层
 * @param toleranceMeters 判定"同一坐标系"的容差（站点包围盒天生稀疏，
 *                        现场取 5 m ≈ 一个车长；本次实测差异 ~172 m，阈值不敏感）
 */
FloorFrameMatch matchPointCloudFloor(const XyBounds& cloud,
                                     const QMap<int, XyBounds>& floorBounds,
                                     int currentFloor, double toleranceMeters);

}  // namespace view
}  // namespace ant_ui

#endif  // ANT_UI_VIEW_POINT_CLOUD_H

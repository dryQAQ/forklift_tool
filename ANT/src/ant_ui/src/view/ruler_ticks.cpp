#include "ant_ui/view/ruler_ticks.h"

#include "ant_ui/view/camera.h"

#include <QPointF>
#include <QSizeF>

#include <algorithm>
#include <cmath>
#include <limits>

namespace ant_ui
{
namespace view
{
namespace
{

constexpr double kPi = 3.14159265358979323846;
constexpr double kDegToRad = kPi / 180.0;

constexpr int kMinorPerMajor = 5;
/** @brief 极端参数下的兜底上限，避免一次生成过多刻度拖慢画面。 */
constexpr long long kMaxTicks = 4000;
/** @brief 比例尺回退时的刻度数量上限。 */
constexpr int kMaxScaleBarTicks = 800;
/** @brief 透视边缘单调性检查的采样段数。 */
constexpr int kEdgeSegments = 16;
constexpr int kBisectionIterations = 16;

/** @brief 画布边缘（顶边/左边）上归一化位置对应的屏幕点。 */
QPointF edgeScreenPoint(const Camera& camera, Qt::Orientation orientation, double normalized)
{
  const QSizeF viewport = camera.viewport();
  if (orientation == Qt::Horizontal)
  {
    return QPointF(normalized * std::max(0.0, viewport.width() - 1.0), 0.0);
  }
  return QPointF(0.0, normalized * std::max(0.0, viewport.height() - 1.0));
}

/** @brief 画布边缘上归一化位置处的世界坐标（水平取 X，垂直取 Y）。 */
double edgeWorldValue(const Camera& camera, Qt::Orientation orientation, double normalized)
{
  const QPointF world = camera.screenToWorld(edgeScreenPoint(camera, orientation, normalized));
  return orientation == Qt::Horizontal ? world.x() : world.y();
}

bool cameraParamsFinite(const Camera& camera)
{
  const QSizeF viewport = camera.viewport();
  const QPointF center = camera.center();
  return std::isfinite(viewport.width()) && std::isfinite(viewport.height()) &&
         viewport.width() > 1.0 && viewport.height() > 1.0 && std::isfinite(center.x()) &&
         std::isfinite(center.y());
}

/**
 * @brief 俯视正交（含平面旋转）下由世界值反解屏幕像素。
 *
 * 设 c=cosθ、s=sinθ：
 *   顶边（sy=0）：x = cx + u·c + v·s，u=(sx-W/2)/scale，v=H/(2·scale)
 *   左边（sx=0）：y = cy - u·s + v·c，u=-W/(2·scale)，v=(H/2-sy)/scale
 * 世界轴与标尺几乎平行（|c|→0）时无法线性映射，返回 false。
 */
bool orthoPixelFromWorld(const Camera& camera, Qt::Orientation orientation, double world,
                         double* screenPixel)
{
  const double scale = camera.scale();
  if (!(scale > 0.0) || !std::isfinite(scale) || !std::isfinite(world))
  {
    return false;
  }
  const QSizeF viewport = camera.viewport();
  const QPointF center = camera.center();
  const double theta = camera.planeRotationDegrees() * kDegToRad;
  const double c = std::cos(theta);
  const double s = std::sin(theta);
  if (std::abs(c) < 1e-12)
  {
    return false;
  }

  if (orientation == Qt::Horizontal)
  {
    const double v = viewport.height() / (2.0 * scale);
    const double u = ((world - center.x()) - v * s) / c;
    *screenPixel = viewport.width() / 2.0 + u * scale;
  }
  else
  {
    const double u = -viewport.width() / (2.0 * scale);
    const double v = ((world - center.y()) + u * s) / c;
    *screenPixel = viewport.height() / 2.0 - v * scale;
  }
  return std::isfinite(*screenPixel);
}

/** @brief 边缘是否退化为"世界轴与标尺几乎平行"，以及像素/世界单位的局部比例。 */
struct EdgeProfile
{
  double startWorld{0.0};
  double endWorld{0.0};
  double pixelsPerWorld{0.0};
  bool degenerate{false};
};

EdgeProfile profileEdge(const Camera& camera, Qt::Orientation orientation)
{
  EdgeProfile profile;
  if (camera.mode() == ViewMode::TopDownOrtho)
  {
    profile.startWorld = edgeWorldValue(camera, orientation, 0.0);
    profile.endWorld = edgeWorldValue(camera, orientation, 1.0);
    const double theta = camera.planeRotationDegrees() * kDegToRad;
    const double c = std::abs(std::cos(theta));
    const double scale = camera.scale();
    if (!std::isfinite(profile.startWorld) || !std::isfinite(profile.endWorld) ||
        c < 1e-9 || !(scale > 0.0) || !std::isfinite(scale))
    {
      profile.degenerate = true;
      return profile;
    }
    profile.pixelsPerWorld = scale / c;
    if (!(profile.pixelsPerWorld > 0.0) || !std::isfinite(profile.pixelsPerWorld))
    {
      profile.degenerate = true;
    }
    return profile;
  }

  // 透视：沿边缘采样，跨过地平线时世界坐标会跳变，直接判退化。
  QVector<double> samples;
  samples.reserve(kEdgeSegments + 1);
  for (int i = 0; i <= kEdgeSegments; ++i)
  {
    const double world =
        edgeWorldValue(camera, orientation, static_cast<double>(i) / kEdgeSegments);
    if (!std::isfinite(world))
    {
      profile.degenerate = true;
      return profile;
    }
    samples.append(world);
  }
  const bool increasing = samples.last() >= samples.first();
  for (int i = 1; i < samples.size(); ++i)
  {
    if ((samples.at(i) >= samples.at(i - 1)) != increasing)
    {
      profile.degenerate = true;
      return profile;
    }
  }

  const double extent = orientation == Qt::Horizontal ? camera.viewport().width()
                                                      : camera.viewport().height();
  const double spanPixels = 0.04 * (extent - 1.0);
  const double left = edgeWorldValue(camera, orientation, 0.48);
  const double right = edgeWorldValue(camera, orientation, 0.52);
  const double worldSpan = std::abs(right - left);
  if (!(worldSpan > 0.0) || !std::isfinite(worldSpan))
  {
    profile.degenerate = true;
    return profile;
  }
  profile.startWorld = samples.first();
  profile.endWorld = samples.last();
  profile.pixelsPerWorld = spanPixels / worldSpan;
  if (!(profile.pixelsPerWorld > 0.0) || !std::isfinite(profile.pixelsPerWorld))
  {
    profile.degenerate = true;
  }
  return profile;
}

QString scaleBarLabel(double meters)
{
  int decimals = 0;
  if (meters < 0.01)
  {
    decimals = 3;
  }
  else if (meters < 0.1)
  {
    decimals = 2;
  }
  else if (meters < 1.0)
  {
    decimals = 1;
  }
  return QStringLiteral("%1 m").arg(QString::number(meters, 'f', decimals));
}

/** @brief 坐标刻度退化时的兜底：等间距米制比例尺（主刻度标签形如 "10 m"）。 */
RulerTicks buildScaleBarTicks(const Camera& camera, Qt::Orientation orientation,
                              int lengthPixels)
{
  RulerTicks out;
  out.scaleBar = true;

  double pixelsPerMeter = 0.0;
  if (camera.mode() == ViewMode::TopDownOrtho)
  {
    pixelsPerMeter = camera.scale();
  }
  else
  {
    const double candidates[] = {0.5, 0.3, 0.7, 0.15, 0.85};
    for (double position : candidates)
    {
      const QPointF world = camera.screenToWorld(edgeScreenPoint(camera, orientation, position));
      if (!std::isfinite(world.x()) || !std::isfinite(world.y()))
      {
        continue;
      }
      const QPointF origin = camera.worldToScreen(world);
      const QPointF alongX = camera.worldToScreen(world + QPointF(1.0, 0.0));
      const QPointF alongY = camera.worldToScreen(world + QPointF(0.0, 1.0));
      const double stepX = std::hypot(alongX.x() - origin.x(), alongX.y() - origin.y());
      const double stepY = std::hypot(alongY.x() - origin.x(), alongY.y() - origin.y());
      const double candidate = std::max(stepX, stepY);
      if (std::isfinite(candidate) && candidate > 1e-6)
      {
        pixelsPerMeter = candidate;
        break;
      }
    }
  }

  if (!(pixelsPerMeter > 1e-6) || !std::isfinite(pixelsPerMeter))
  {
    out.scaleBar = false;
    out.hint = QStringLiteral("标尺不可用（视图无效）");
    return out;
  }

  const double meterStep = niceRulerStep(kRulerTargetMajorSpacingPx / pixelsPerMeter);
  const double majorPixels = std::clamp(meterStep * pixelsPerMeter, 40.0, 200.0);
  const int minorPixels =
      std::max(3, static_cast<int>(std::lround(majorPixels / kMinorPerMajor)));

  QVector<RulerTick> ticks;
  int index = 0;
  for (int pixel = 0; pixel <= lengthPixels - 1 && ticks.size() < kMaxScaleBarTicks;
       pixel += minorPixels, ++index)
  {
    RulerTick tick;
    tick.pixel = pixel;
    tick.world = static_cast<double>(index) * (meterStep / kMinorPerMajor);
    tick.major = (index % kMinorPerMajor) == 0;
    ticks.append(tick);
  }
  if (ticks.isEmpty())
  {
    out.scaleBar = false;
    out.hint = QStringLiteral("标尺不可用（视图无效）");
    return out;
  }

  // 只标一个"每格多少米"，放在最靠近标尺中点的主刻度上，避免误导成坐标值。
  int labelIndex = -1;
  int bestDistance = std::numeric_limits<int>::max();
  for (int i = 0; i < ticks.size(); ++i)
  {
    if (!ticks.at(i).major)
    {
      continue;
    }
    const int distance = std::abs(ticks.at(i).pixel - lengthPixels / 2);
    if (distance < bestDistance)
    {
      bestDistance = distance;
      labelIndex = i;
    }
  }
  if (labelIndex >= 0)
  {
    ticks[labelIndex].label = scaleBarLabel(meterStep);
  }

  out.ticks = ticks;
  return out;
}

}  // namespace

double niceRulerStep(double rawStep)
{
  if (!(rawStep > 0.0) || !std::isfinite(rawStep))
  {
    return 1.0;
  }

  const double magnitude = std::pow(10.0, std::floor(std::log10(rawStep)));
  const double normalized = rawStep / magnitude;

  double nice = 1.0;
  if (normalized <= 1.0 + 1e-9)
  {
    nice = 1.0;
  }
  else if (normalized <= 2.0 + 1e-9)
  {
    nice = 2.0;
  }
  else if (normalized <= 5.0 + 1e-9)
  {
    nice = 5.0;
  }
  else
  {
    nice = 10.0;
  }
  return nice * magnitude;
}

QString formatRulerTick(double world, double majorStep)
{
  if (!std::isfinite(world) || !(majorStep > 0.0) || !std::isfinite(majorStep))
  {
    return QString();
  }
  if (std::abs(world) < majorStep * 1e-6)
  {
    return QStringLiteral("0");
  }

  int decimals = 0;
  if (majorStep < 0.01)
  {
    decimals = 3;
  }
  else if (majorStep < 0.1)
  {
    decimals = 2;
  }
  else if (majorStep < 1.0)
  {
    decimals = 1;
  }

  // 先按目标精度判零：避免 QString::number 某些路径输出 "-0" / "-0.0"。
  const double roundingUnit = std::pow(10.0, -decimals) * 0.5;
  if (std::abs(world) < roundingUnit)
  {
    return QStringLiteral("0");
  }
  return QString::number(world, 'f', decimals);
}

bool rulerPixelForWorld(const Camera& camera, Qt::Orientation orientation, int lengthPixels,
                        double world, int* pixel)
{
  if (pixel == nullptr || lengthPixels <= 1 || !std::isfinite(world) ||
      !cameraParamsFinite(camera))
  {
    return false;
  }

  const double extent = orientation == Qt::Horizontal ? camera.viewport().width()
                                                      : camera.viewport().height();
  if (!(extent > 1.0))
  {
    return false;
  }

  double screenPixel = 0.0;
  if (camera.mode() == ViewMode::TopDownOrtho)
  {
    if (!orthoPixelFromWorld(camera, orientation, world, &screenPixel))
    {
      return false;
    }
  }
  else
  {
    const double start = edgeWorldValue(camera, orientation, 0.0);
    const double end = edgeWorldValue(camera, orientation, 1.0);
    if (!std::isfinite(start) || !std::isfinite(end))
    {
      return false;
    }
    const double low = std::min(start, end);
    const double high = std::max(start, end);
    const double margin = std::abs(high - low) * 1e-9;
    if (world < low - margin || world > high + margin)
    {
      return false;
    }
    const bool increasing = end >= start;
    double left = 0.0;
    double right = 1.0;
    for (int i = 0; i < kBisectionIterations; ++i)
    {
      const double mid = 0.5 * (left + right);
      const double midWorld = edgeWorldValue(camera, orientation, mid);
      if (!std::isfinite(midWorld))
      {
        return false;
      }
      if ((midWorld < world) == increasing)
      {
        left = mid;
      }
      else
      {
        right = mid;
      }
    }
    screenPixel = 0.5 * (left + right) * (extent - 1.0);
  }

  if (!std::isfinite(screenPixel))
  {
    return false;
  }
  const double normalized = screenPixel / (extent - 1.0);
  if (normalized < -1e-9 || normalized > 1.0 + 1e-9)
  {
    return false;
  }
  const int mapped = static_cast<int>(
      std::lround(std::clamp(normalized, 0.0, 1.0) * static_cast<double>(lengthPixels - 1)));
  *pixel = std::clamp(mapped, 0, lengthPixels - 1);
  return true;
}

RulerTicks buildRulerTicks(const Camera& camera, Qt::Orientation orientation,
                           int lengthPixels)
{
  RulerTicks result;
  if (lengthPixels <= 1)
  {
    result.hint = QStringLiteral("标尺不可用");
    return result;
  }
  if (!cameraParamsFinite(camera))
  {
    result.hint = QStringLiteral("标尺不可用（视图无效）");
    return result;
  }

  const EdgeProfile profile = profileEdge(camera, orientation);
  if (!profile.degenerate && profile.pixelsPerWorld > 0.0)
  {
    const double majorStep = niceRulerStep(kRulerTargetMajorSpacingPx / profile.pixelsPerWorld);
    const double minorStep = majorStep / kMinorPerMajor;
    if (minorStep > 0.0 && std::isfinite(minorStep))
    {
      const double low = std::min(profile.startWorld, profile.endWorld);
      const double high = std::max(profile.startWorld, profile.endWorld);
      const long long firstIndex =
          static_cast<long long>(std::ceil(low / minorStep - 1e-9));
      const long long lastIndex =
          static_cast<long long>(std::floor(high / minorStep + 1e-9));
      if (lastIndex >= firstIndex && lastIndex - firstIndex + 1 <= kMaxTicks)
      {
        QVector<RulerTick> generated;
        generated.reserve(static_cast<int>(lastIndex - firstIndex + 1));
        for (long long index = firstIndex; index <= lastIndex; ++index)
        {
          double world = static_cast<double>(index) * minorStep;
          if (std::abs(world) < minorStep * 1e-6)
          {
            world = 0.0;
          }

          int pixel = 0;
          if (!rulerPixelForWorld(camera, orientation, lengthPixels, world, &pixel))
          {
            continue;
          }

          long long mod = index % kMinorPerMajor;
          if (mod < 0)
          {
            mod += kMinorPerMajor;
          }

          RulerTick tick;
          tick.world = world;
          tick.pixel = pixel;
          tick.major = (mod == 0);
          if (tick.major)
          {
            tick.label = formatRulerTick(world, majorStep);
          }
          generated.append(tick);
        }

        // 旋转超过 90° 时世界值递增而像素递减：统一按像素升序，绘制端不用再判方向。
        std::sort(generated.begin(), generated.end(),
                  [](const RulerTick& left, const RulerTick& right) {
                    return left.pixel < right.pixel;
                  });
        QVector<RulerTick> deduped;
        deduped.reserve(generated.size());
        for (const RulerTick& tick : generated)
        {
          if (!deduped.isEmpty() && deduped.last().pixel == tick.pixel)
          {
            continue;
          }
          deduped.append(tick);
        }
        if (deduped.size() >= 3)
        {
          result.ticks = deduped;
          return result;
        }
      }
    }
  }

  return buildScaleBarTicks(camera, orientation, lengthPixels);
}

}  // namespace view
}  // namespace ant_ui

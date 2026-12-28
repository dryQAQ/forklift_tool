#include "ant_ui/view/viewport_export_plan.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace ant_ui
{
namespace view
{

QSize viewportExportPixelSize(const ViewportExportInput& input)
{
  if (input.viewportSize.width() <= 0 || input.viewportSize.height() <= 0)
  {
    return QSize();
  }

  const double width = static_cast<double>(input.viewportSize.width());
  const double height = static_cast<double>(input.viewportSize.height());
  const double dpr =
      (input.devicePixelRatio > 0.0 && std::isfinite(input.devicePixelRatio))
          ? input.devicePixelRatio
          : 1.0;

  double scale = std::max(1.0, kViewportExportPhysicalScale * dpr);
  const double longEdge = std::max(width, height);
  if (longEdge > 0.0)
  {
    scale = std::max(scale, static_cast<double>(kViewportExportMinimumLongEdge) / longEdge);
  }

  if (input.orthographic && input.screenPixelsPerMeter > 0.0 &&
      input.nativePointCloudPixelsPerMeter > 0.0)
  {
    // 输出里点云图的 1 个源像素最多放大到 2 个输出像素，避免把生成的点图
    // 再次降采样；同时保持标签/站点矢量重绘的清晰度下限。
    const double cloudScale =
        2.0 * input.nativePointCloudPixelsPerMeter / input.screenPixelsPerMeter;
    if (std::isfinite(cloudScale) && cloudScale > 0.0)
    {
      scale = std::max(scale, cloudScale);
    }
  }

  if (!(scale > 0.0) || !std::isfinite(scale))
  {
    return QSize();
  }

  const double outputWidth = std::round(width * scale);
  const double outputHeight = std::round(height * scale);
  const double maxInt = static_cast<double>(std::numeric_limits<int>::max());
  if (!(outputWidth >= 1.0) || !(outputHeight >= 1.0) || outputWidth > maxInt ||
      outputHeight > maxInt)
  {
    return QSize();
  }
  return QSize(static_cast<int>(outputWidth), static_cast<int>(outputHeight));
}

QSize pointCloudExportPixelSize(const QSizeF& visibleMeters)
{
  const double width = visibleMeters.width();
  const double height = visibleMeters.height();
  if (!(width > 0.0) || !(height > 0.0) || !std::isfinite(width) || !std::isfinite(height))
  {
    return QSize();
  }

  const double outputWidth = std::round(width * kPointCloudExportPixelsPerMeter);
  const double outputHeight = std::round(height * kPointCloudExportPixelsPerMeter);
  const double maxInt = static_cast<double>(std::numeric_limits<int>::max());
  if (!(outputWidth >= 1.0) || !(outputHeight >= 1.0) || outputWidth > maxInt ||
      outputHeight > maxInt)
  {
    return QSize();
  }
  return QSize(static_cast<int>(outputWidth), static_cast<int>(outputHeight));
}

bool standardPointCloudExportCamera(const Camera& sourceView, const QSize& outputSize,
                                    Camera* exportCamera)
{
  if (exportCamera == nullptr || sourceView.mode() != ViewMode::TopDownOrtho ||
      outputSize.width() <= 0 || outputSize.height() <= 0)
  {
    return false;
  }
  const QPointF center = sourceView.center();
  if (!std::isfinite(center.x()) || !std::isfinite(center.y()) ||
      !std::isfinite(sourceView.planeRotationDegrees()))
  {
    return false;
  }

  Camera target;
  target.setMode(ViewMode::TopDownOrtho);
  target.setViewport(QSizeF(outputSize));
  target.setCenter(center.x(), center.y());
  target.setPlaneRotation(sourceView.planeRotationDegrees());
  target.setScale(kPointCloudExportPixelsPerMeter);
  *exportCamera = target;
  return true;
}

}  // namespace view
}  // namespace ant_ui

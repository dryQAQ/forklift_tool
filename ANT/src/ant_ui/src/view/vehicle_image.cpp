#include "ant_ui/view/vehicle_image.h"

#include <QCoreApplication>
#include <QDir>
#include <QStringList>

#include <cmath>

namespace ant_ui
{
namespace view
{
namespace
{

constexpr double kPi = 3.14159265358979323846;

bool finiteNumber(double value)
{
  return std::isfinite(value);
}

bool isBuiltInVehicleImagePath(const QString& path)
{
  const QString normalized = path.trimmed();
  return normalized == QStringLiteral(":/agv-6.png") ||
         normalized == QStringLiteral("qrc:/agv-6.png");
}

}  // namespace

QString vehicleDisplayModeConfigKey()
{
  return QStringLiteral("vehicle_display_mode");
}

QString vehicleImageConfigKey()
{
  return QStringLiteral("vehicle_image");
}

QString vehicleImageLengthConfigKey()
{
  return QStringLiteral("vehicle_image_length_m");
}

QString vehicleCenterDotSizeConfigKey()
{
  return QStringLiteral("vehicle_center_dot_size");
}

QPointF vehicleImageDefaultAnchorNormalized(const QString& path)
{
  // 内置图（显示前已做 180° 方向修正）两叉臂黑色标记的中点：
  // 源图黑色块中心约在 x=0.20、y 关于中线对称；翻转后显示图锚点为 (0.80, 0.50)。
  if (isBuiltInVehicleImagePath(path))
  {
    return QPointF(0.8, 0.5);
  }
  // 自定义图片没有可靠的“两个黑点”约定：保持图片中心，避免破坏旧标定。
  return QPointF(0.5, 0.5);
}

VehicleDisplayMode parseVehicleDisplayMode(const QString& text)
{
  // 默认 png：空串/未知值都按图片显示，旧配置没有该键也能直接看到图片。
  return text.trimmed().compare(QStringLiteral("stl"), Qt::CaseInsensitive) == 0
             ? VehicleDisplayMode::Stl
             : VehicleDisplayMode::Png;
}

VehicleImageConfig makeVehicleImageConfig(const QString& modeText, const QString& imagePath,
                                          const QString& lengthText, QString* warning)
{
  QStringList warnings;
  VehicleImageConfig config;

  const QString mode = modeText.trimmed();
  config.mode = parseVehicleDisplayMode(mode);
  if (!mode.isEmpty() && mode.compare(QStringLiteral("stl"), Qt::CaseInsensitive) != 0 &&
      mode.compare(QStringLiteral("png"), Qt::CaseInsensitive) != 0)
  {
    warnings << QStringLiteral("display.vehicle_display_mode 不认识“%1”，按 png 处理").arg(mode);
  }

  config.imagePath = imagePath.trimmed();
  if (config.imagePath.isEmpty())
  {
    config.imagePath = QStringLiteral(":/agv-6.png");
  }

  // 空 = 默认值，不算错误；写了但非法/越界才告警。
  const QString length = lengthText.trimmed();
  if (length.isEmpty())
  {
    config.lengthMeters = kVehicleImageDefaultLengthMeters;
  }
  else
  {
    bool ok = false;
    const double parsed = length.toDouble(&ok);
    if (!ok || !finiteNumber(parsed) || parsed < kVehicleImageMinLengthMeters ||
        parsed > kVehicleImageMaxLengthMeters)
    {
      warnings << QStringLiteral("display.vehicle_image_length_m 无效（%1，允许 %2–%3），按 %4 处理")
                      .arg(length)
                      .arg(kVehicleImageMinLengthMeters)
                      .arg(kVehicleImageMaxLengthMeters)
                      .arg(kVehicleImageDefaultLengthMeters);
      config.lengthMeters = kVehicleImageDefaultLengthMeters;
    }
    else
    {
      config.lengthMeters = parsed;
    }
  }

  if (warning != nullptr)
  {
    *warning = warnings.join(QStringLiteral("；"));
  }
  return config;
}

VehicleCenterDotConfig makeVehicleCenterDotConfig(const QString& sizeText, QString* warning)
{
  if (warning != nullptr)
  {
    warning->clear();
  }

  VehicleCenterDotConfig config;
  const QString size = sizeText.trimmed();
  if (size.isEmpty())
  {
    return config;
  }

  bool ok = false;
  const int parsed = size.toInt(&ok);
  if (!ok || parsed < 0 || parsed > kVehicleCenterDotMaxDiameterPx)
  {
    if (warning != nullptr)
    {
      *warning =
          QStringLiteral("display.vehicle_center_dot_size 无效（%1，允许 0–%2 的整数，"
                         "0 = 不显示），按 %3 处理")
              .arg(size)
              .arg(kVehicleCenterDotMaxDiameterPx)
              .arg(kVehicleCenterDotDefaultDiameterPx);
    }
    return config;
  }
  config.diameterPx = parsed;
  return config;
}

QImage orientVehicleImageForDisplay(const QImage& image, const QString& path)
{
  if (image.isNull())
  {
    return {};
  }
  // 内置图叉子在图片左侧；画布约定图片 +X 朝车头，显示前转 180°。
  return isBuiltInVehicleImagePath(path) ? image.mirrored(true, true) : image;
}

QImage loadVehicleImage(const QString& path, QString* error)
{
  if (error != nullptr)
  {
    error->clear();
  }

  const QString trimmed = path.trimmed();
  if (trimmed.isEmpty())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("车体图片路径为空");
    }
    return {};
  }

  QImage image(trimmed);
  // 相对路径优先按「当前目录」原样找；找不到再按程序目录找（发布包里配图片
  // 不用改工作目录，也不必写绝对路径）。
  if (image.isNull() && QDir::isRelativePath(trimmed) &&
      !trimmed.startsWith(QStringLiteral(":/")) &&
      !trimmed.startsWith(QStringLiteral("qrc:")))
  {
    const QString appDir = QCoreApplication::applicationDirPath();
    if (!appDir.isEmpty())
    {
      image = QImage(QDir(appDir).filePath(trimmed));
    }
  }

  if (image.isNull())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("无法读取车体图片：%1（支持 :/ 资源、绝对路径或相对程序目录的路径）")
                   .arg(trimmed);
    }
    return {};
  }
  return image;
}

bool vehicleImageScreenTransform(const Camera& camera, const QSize& imageSize, double poseX,
                                 double poseY, double yawRadians, double lengthMeters,
                                 QTransform* transform)
{
  return vehicleImageScreenTransform(camera, imageSize, poseX, poseY, yawRadians, lengthMeters,
                                     QPointF(0.5, 0.5), VehicleImageAdjust(), transform);
}

bool vehicleImageScreenTransform(const Camera& camera, const QSize& imageSize, double poseX,
                                 double poseY, double yawRadians, double lengthMeters,
                                 const QPointF& anchorNormalized,
                                 const VehicleImageAdjust& adjust, QTransform* transform)
{
  if (transform == nullptr || imageSize.isEmpty() || imageSize.width() <= 0 ||
      imageSize.height() <= 0)
  {
    return false;
  }
  if (!finiteNumber(lengthMeters) || lengthMeters <= 0.0 || !finiteNumber(poseX) ||
      !finiteNumber(poseY) || !finiteNumber(yawRadians) ||
      !finiteNumber(anchorNormalized.x()) || !finiteNumber(anchorNormalized.y()) ||
      !finiteNumber(adjust.rotationDeg) || !finiteNumber(adjust.offsetForwardMeters) ||
      !finiteNumber(adjust.offsetLeftMeters))
  {
    return false;
  }

  // 图片像素 → 米：图片 X 轴映射为 lengthMeters，Y 轴按宽高比等比。
  const double scale = lengthMeters / static_cast<double>(imageSize.width());

  // 显示微调：base_link 保持不动，图标锚点沿车体坐标系偏移；图片额外旋转只围绕
  // 锚点进行，这样调整后的图标随车体转向时不会漂移。
  const double cosYaw = std::cos(yawRadians);
  const double sinYaw = std::sin(yawRadians);
  const double anchorWorldX = poseX + cosYaw * adjust.offsetForwardMeters -
                              sinYaw * adjust.offsetLeftMeters;
  const double anchorWorldY = poseY + sinYaw * adjust.offsetForwardMeters +
                              cosYaw * adjust.offsetLeftMeters;

  // 图片已由 orientVehicleImageForDisplay 做显示方向修正（内置 agv-6.png 预旋 180°）；
  // 这里图片 +X 对应车头方向，并叠加显示微调旋转。世界角度正方向是逆时针，
  // 而界面上的“顺时针/逆时针”以屏幕为准（tolerance 正值=顺时针），故减去微调角。
  // 图片 Y 轴仍对应角度-90°，保证纯旋转、不镜像。
  const double imageAxisAngle =
      yawRadians - adjust.rotationDeg * kPi / 180.0;
  const QPointF origin = camera.worldToScreen(QPointF(anchorWorldX, anchorWorldY));
  const QPointF axisXTip = camera.worldToScreen(
      QPointF(anchorWorldX + std::cos(imageAxisAngle),
              anchorWorldY + std::sin(imageAxisAngle)));
  const QPointF axisYTip = camera.worldToScreen(
      QPointF(anchorWorldX + std::cos(imageAxisAngle - kPi / 2.0),
              anchorWorldY + std::sin(imageAxisAngle - kPi / 2.0)));
  const QPointF axisX = axisXTip - origin;
  const QPointF axisY = axisYTip - origin;

  if (!finiteNumber(origin.x()) || !finiteNumber(origin.y()) || !finiteNumber(axisX.x()) ||
      !finiteNumber(axisX.y()) || !finiteNumber(axisY.x()) || !finiteNumber(axisY.y()))
  {
    return false;
  }

  // 图片像素 → 屏幕：x' = m11*x + m21*y + dx，y' = m12*x + m22*y + dy。
  // 直接按「图片锚点落在车体位姿屏幕点」解出 dx/dy，避免 QTransform 组合顺序歧义。
  const double m11 = axisX.x() * scale;
  const double m12 = axisX.y() * scale;
  const double m21 = axisY.x() * scale;
  const double m22 = axisY.y() * scale;
  const double anchorPixelX = imageSize.width() * anchorNormalized.x();
  const double anchorPixelY = imageSize.height() * anchorNormalized.y();
  const QTransform place(
      m11, m12, m21, m22, origin.x() - (m11 * anchorPixelX + m21 * anchorPixelY),
      origin.y() - (m12 * anchorPixelX + m22 * anchorPixelY));
  if (!place.isInvertible())
  {
    return false;
  }

  *transform = place;
  return true;
}

std::optional<QPointF> vehicleCenterDotScreenPos(const Camera& camera, double poseX, double poseY)
{
  if (!finiteNumber(poseX) || !finiteNumber(poseY))
  {
    return std::nullopt;
  }
  const QPointF center = camera.worldToScreen(QPointF(poseX, poseY));
  if (!finiteNumber(center.x()) || !finiteNumber(center.y()))
  {
    return std::nullopt;
  }
  return center;
}

}  // namespace view
}  // namespace ant_ui

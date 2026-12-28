#include "ant_ui/view/camera.h"

#include <QLineF>

#include <algorithm>
#include <cmath>

namespace ant_ui
{
namespace view
{
namespace
{

constexpr double kPi = 3.14159265358979323846;

double clampDouble(double value, double low, double high)
{
  return value < low ? low : (value > high ? high : value);
}

/** @brief 角度归一化到 [0, 360)，避免旋转累加后出现负数或 720°。 */
double normalizeDegrees(double degrees)
{
  if (!std::isfinite(degrees))
  {
    return 0.0;
  }
  double value = std::fmod(degrees, 360.0);
  if (value < 0.0)
  {
    value += 360.0;
  }
  return value;
}

constexpr double kDegToRad = kPi / 180.0;

/** 正交相机的"高度"：只要高于所有可见几何即可，避免近裁剪面切掉内容。 */
constexpr float kOrthoEyeHeight = 1000.0f;
constexpr double kMinScale = 0.05;    // 0.05 px/m ≈ 20 m/px
constexpr double kMaxScale = 5000.0;  // 5000 px/m ≈ 0.2 mm/px
constexpr double kMinDistance = 2.0;
constexpr double kMaxDistance = 5000.0;
constexpr double kMinPitch = 5.0;
constexpr double kMaxPitch = 89.0;

}  // namespace

void Camera::setMode(ViewMode mode)
{
  mode_ = mode;
}

QString Camera::viewTypeString() const
{
  return mode_ == ViewMode::Perspective ? QStringLiteral("rviz/XYOrbit")
                                        : QStringLiteral("rviz/TopDownOrtho");
}

bool Camera::setViewTypeString(const QString& type)
{
  if (type.contains(QStringLiteral("XYOrbit"), Qt::CaseInsensitive) ||
      type.contains(QStringLiteral("Orbit"), Qt::CaseInsensitive))
  {
    mode_ = ViewMode::Perspective;
    return true;
  }
  if (type.contains(QStringLiteral("TopDownOrtho"), Qt::CaseInsensitive) ||
      type.contains(QStringLiteral("Ortho"), Qt::CaseInsensitive))
  {
    mode_ = ViewMode::TopDownOrtho;
    return true;
  }
  return false;
}

void Camera::setViewport(const QSizeF& logicalSize)
{
  viewport_.setWidth(std::max(1.0, logicalSize.width()));
  viewport_.setHeight(std::max(1.0, logicalSize.height()));
}

void Camera::setCenter(double x, double y)
{
  center_.setX(x);
  center_.setY(y);
}

void Camera::setScale(double pixelsPerMeter)
{
  scale_ = clampDouble(pixelsPerMeter, kMinScale, kMaxScale);
}

void Camera::zoomBy(double factor)
{
  if (factor <= 0.0)
  {
    return;
  }
  setScale(scale_ * factor);
}

void Camera::panByPixels(double dx, double dy)
{
  // 屏幕右移 = 视野左移；屏幕下移 = 视野上移（世界 Y 向上）。
  // 平面旋转后屏幕轴不再与世界轴平行：位移要先反旋转到世界方向，
  // 否则「抓住地图拖动」在旋转过的画布上会斜着走。
  const double theta = mode_ == ViewMode::TopDownOrtho ? planeRotationDeg_ * kDegToRad : 0.0;
  const double c = std::cos(theta);
  const double s = std::sin(theta);
  const double u = dx / scale_;
  const double v = -dy / scale_;
  center_.setX(center_.x() - (u * c + v * s));
  center_.setY(center_.y() - (-u * s + v * c));
}

void Camera::setPerspectiveDistance(double meters)
{
  distance_ = clampDouble(meters, kMinDistance, kMaxDistance);
}

void Camera::rotateBy(double deltaYaw, double deltaPitch)
{
  yawDeg_ = std::fmod(yawDeg_ + deltaYaw, 360.0);
  if (yawDeg_ < 0.0)
  {
    yawDeg_ += 360.0;
  }
  pitchDeg_ = clampDouble(pitchDeg_ + deltaPitch, kMinPitch, kMaxPitch);
}

void Camera::setRotation(double yawDeg, double pitchDeg)
{
  yawDeg_ = std::fmod(yawDeg, 360.0);
  if (yawDeg_ < 0.0)
  {
    yawDeg_ += 360.0;
  }
  pitchDeg_ = clampDouble(pitchDeg, kMinPitch, kMaxPitch);
}

bool Camera::hasPlaneRotation() const
{
  return std::abs(planeRotationDeg_) > 1e-9;
}

void Camera::setPlaneRotation(double degrees)
{
  planeRotationDeg_ = normalizeDegrees(degrees);
}

void Camera::rotateInPlaneBy(double deltaDegrees)
{
  setPlaneRotation(planeRotationDeg_ + deltaDegrees);
}

QVector3D Camera::eyePosition() const
{
  if (mode_ == ViewMode::TopDownOrtho)
  {
    return QVector3D(static_cast<float>(center_.x()), static_cast<float>(center_.y()),
                     kOrthoEyeHeight);
  }

  const double yaw = yawDeg_ * kPi / 180.0;
  const double pitch = pitchDeg_ * kPi / 180.0;
  const double horizontal = distance_ * std::cos(pitch);
  return QVector3D(static_cast<float>(center_.x() + horizontal * std::sin(yaw)),
                   static_cast<float>(center_.y() - horizontal * std::cos(yaw)),
                   static_cast<float>(distance_ * std::sin(pitch)));
}

QMatrix4x4 Camera::viewMatrix() const
{
  QMatrix4x4 view;
  view.setToIdentity();

  const QVector3D eye = eyePosition();
  const QVector3D target(static_cast<float>(center_.x()), static_cast<float>(center_.y()), 0.0f);

  if (mode_ == ViewMode::TopDownOrtho)
  {
    // 俯视：绕视图中心在屏幕平面内旋转，再平移到相机坐标系。
    // Z 平移取 -eyeHeight，使地面（z=0）落在 z=-kOrthoEyeHeight ——
    // 与原来 lookAt 的深度一致，正交投影的近/远裁剪面不用改。
    view.rotate(static_cast<float>(planeRotationDeg_), 0.0f, 0.0f, 1.0f);
    view.translate(static_cast<float>(-center_.x()), static_cast<float>(-center_.y()),
                   -kOrthoEyeHeight);
  }
  else
  {
    view.lookAt(eye, target, QVector3D(0.0f, 0.0f, 1.0f));
  }
  return view;
}

QMatrix4x4 Camera::projectionMatrix() const
{
  QMatrix4x4 projection;
  projection.setToIdentity();

  const float aspect = static_cast<float>(viewport_.width() / viewport_.height());

  if (mode_ == ViewMode::TopDownOrtho)
  {
    const double halfWidth = viewport_.width() / (2.0 * scale_);
    const double halfHeight = halfWidth / aspect;
    projection.ortho(static_cast<float>(-halfWidth), static_cast<float>(halfWidth),
                     static_cast<float>(-halfHeight), static_cast<float>(halfHeight),
                     0.01f, static_cast<float>(kOrthoEyeHeight + 1000.0));
  }
  else
  {
    projection.perspective(45.0f, aspect, 0.1f, 5000.0f);
  }
  return projection;
}

QMatrix4x4 Camera::viewProjection() const
{
  return projectionMatrix() * viewMatrix();
}

QVector3D Camera::screenToNdc(const QPointF& logicalPos, float ndcZ) const
{
  const double w = viewport_.width();
  const double h = viewport_.height();
  const double x = (logicalPos.x() / w) * 2.0 - 1.0;
  const double y = 1.0 - (logicalPos.y() / h) * 2.0;
  return QVector3D(static_cast<float>(x), static_cast<float>(y), ndcZ);
}

Ray Camera::rayFromNdc(const QVector3D& ndc) const
{
  const QMatrix4x4 inverse = viewProjection().inverted();
  const QVector3D nearPoint = inverse * QVector3D(ndc.x(), ndc.y(), -1.0f);
  const QVector3D farPoint = inverse * QVector3D(ndc.x(), ndc.y(), 1.0f);

  Ray ray;
  ray.origin = nearPoint;
  ray.direction = (farPoint - nearPoint).normalized();
  return ray;
}

Ray Camera::rayFromScreen(const QPointF& logicalPos) const
{
  return rayFromNdc(screenToNdc(logicalPos));
}

QPointF Camera::screenToWorld(const QPointF& logicalPos) const
{
  if (mode_ == ViewMode::TopDownOrtho)
  {
    // 正交 + 俯视：直接用线性映射，避免反投影的浮点误差。
    // 屏幕偏移先换算到「相机平面」的 (u, v)，再反旋转回世界方向。
    const double theta = planeRotationDeg_ * kDegToRad;
    const double c = std::cos(theta);
    const double s = std::sin(theta);
    const double u = (logicalPos.x() - viewport_.width() / 2.0) / scale_;
    const double v = (viewport_.height() / 2.0 - logicalPos.y()) / scale_;
    return QPointF(center_.x() + u * c + v * s, center_.y() - u * s + v * c);
  }

  const Ray ray = rayFromScreen(logicalPos);
  if (std::abs(ray.direction.z()) < 1e-6f)
  {
    return center_;
  }
  const float t = -ray.origin.z() / ray.direction.z();
  return QPointF(ray.origin.x() + t * ray.direction.x(),
                 ray.origin.y() + t * ray.direction.y());
}

QPointF Camera::worldToScreen(const QPointF& world) const
{
  if (mode_ == ViewMode::TopDownOrtho)
  {
    // 与 screenToWorld 严格互逆：世界 → 相机平面 (u, v) → 屏幕。
    const double theta = planeRotationDeg_ * kDegToRad;
    const double c = std::cos(theta);
    const double s = std::sin(theta);
    const double a = world.x() - center_.x();
    const double b = world.y() - center_.y();
    const double u = a * c - b * s;
    const double v = a * s + b * c;
    return QPointF(viewport_.width() / 2.0 + u * scale_,
                   viewport_.height() / 2.0 - v * scale_);
  }

  const QVector3D clip = viewProjection() * QVector3D(static_cast<float>(world.x()),
                                                      static_cast<float>(world.y()), 0.0f);
  if (clip.z() < -1.0f || std::abs(clip.z()) < 1e-6f)
  {
    return QPointF(-1.0, -1.0);  // 视图外
  }
  const float w = 1.0f;
  const double ndcX = clip.x() / w;
  const double ndcY = clip.y() / w;
  return QPointF((ndcX + 1.0) / 2.0 * viewport_.width(),
                 (1.0 - ndcY) / 2.0 * viewport_.height());
}

QPolygonF Camera::screenRectToWorld(const QPointF& from, const QPointF& to) const
{
  // 四角分别反投影：正交视角下是矩形，透视视角下是梯形，
  // 用同一段代码保证两种视角语义一致。
  QPolygonF polygon;
  polygon << screenToWorld(QPointF(from.x(), from.y()))
          << screenToWorld(QPointF(to.x(), from.y()))
          << screenToWorld(QPointF(to.x(), to.y()))
          << screenToWorld(QPointF(from.x(), to.y()));
  return polygon;
}

QRectF Camera::visibleWorldRect() const
{
  const double halfWidth = viewport_.width() / (2.0 * scale_);
  const double halfHeight = viewport_.height() / (2.0 * scale_);

  // 平面旋转后视口在世界里是一个斜着的矩形；返回它的轴对齐包围盒。
  // 用途（文字粗筛）只要求"覆盖可见区域"，包围盒略大是安全的。
  if (mode_ == ViewMode::TopDownOrtho && hasPlaneRotation())
  {
    const double theta = planeRotationDeg_ * kDegToRad;
    const double c = std::abs(std::cos(theta));
    const double s = std::abs(std::sin(theta));
    const double halfW = halfWidth * c + halfHeight * s;
    const double halfH = halfWidth * s + halfHeight * c;
    return QRectF(center_.x() - halfW, center_.y() - halfH, halfW * 2.0, halfH * 2.0);
  }

  return QRectF(center_.x() - halfWidth, center_.y() - halfHeight, halfWidth * 2.0,
                halfHeight * 2.0);
}

void Camera::focusOnRegion(const QRectF& worldRect, double marginRatio)
{
  if (worldRect.isEmpty() || viewport_.isEmpty())
  {
    return;
  }

  setCenter(worldRect.center().x(), worldRect.center().y());

  const double margin = std::max(0.0, marginRatio);
  const double usableWidth = viewport_.width() / (1.0 + margin * 2.0);
  const double usableHeight = viewport_.height() / (1.0 + margin * 2.0);

  // 旋转后区域的屏幕占位是"转动过的矩形"：按它在屏幕轴上的投影取尺寸，
  // 这样旋转画布后「适应视图」仍然能把整块地图放进来。
  double footprintWidth = std::max(1e-6, worldRect.width());
  double footprintHeight = std::max(1e-6, worldRect.height());
  if (mode_ == ViewMode::TopDownOrtho && hasPlaneRotation())
  {
    const double theta = planeRotationDeg_ * kDegToRad;
    const double c = std::abs(std::cos(theta));
    const double s = std::abs(std::sin(theta));
    const double width = worldRect.width();
    const double height = worldRect.height();
    footprintWidth = std::max(1e-6, width * c + height * s);
    footprintHeight = std::max(1e-6, width * s + height * c);
  }

  const double scaleX = usableWidth / footprintWidth;
  const double scaleY = usableHeight / footprintHeight;
  setScale(std::min(scaleX, scaleY));

  // 透视视角下同时把距离调到能容下整个区域。
  if (mode_ == ViewMode::Perspective)
  {
    const double diagonal = std::hypot(worldRect.width(), worldRect.height());
    setPerspectiveDistance(std::max(diagonal, 2.0));
  }
}

}  // namespace view
}  // namespace ant_ui

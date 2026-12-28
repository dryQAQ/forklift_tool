/**
 * @file ant_button.cpp
 * @brief AntButton 的实现：参考 QtAntWidgets AntButton，去掉外部主题/SVG 依赖。
 */
#include "ant_ui/ui/ant_button.h"

#include "ant_ui/ui/ant_style.h"

#include <QAbstractAnimation>
#include <QEvent>
#include <QFocusEvent>
#include <QFontMetricsF>
#include <QIcon>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPropertyAnimation>
#include <QSizePolicy>

#include <cmath>

namespace ant_ui
{
namespace ui
{
namespace
{

constexpr qreal kIconGap = 8.0;
constexpr int kRippleDurationMs = 450;

/** @brief 内容区左右内边距（Primary 更宽松，贴近参考主按钮）。 */
int horizontalPadding(AntButton::Variant variant)
{
  return variant == AntButton::Variant::Primary ? 19 : 17;
}

}  // namespace

AntButton::AntButton(const QString& text, QWidget* parent)
  : QPushButton(text, parent)
{
  setCursor(Qt::PointingHandCursor);
  setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
  setMinimumHeight(antstyle::kButtonHeight);
  setFocusPolicy(Qt::StrongFocus);

  applyVariantFont();

  rippleAnimation_ = new QPropertyAnimation(this, "rippleProgress", this);
  rippleAnimation_->setDuration(kRippleDurationMs);
  rippleAnimation_->setEasingCurve(QEasingCurve::OutCubic);

  // 参考 AntButton 的点击波纹只在按下后扩散；动画结束后不再保留高光。
  connect(rippleAnimation_, &QPropertyAnimation::finished, this, [this]() {
    rippleProgress_ = 0.0;
    update();
  });
}

AntButton::~AntButton() = default;

void AntButton::setVariant(Variant variant)
{
  if (variant_ == variant)
  {
    return;
  }
  variant_ = variant;
  applyVariantFont();
  updateGeometry();
  update();
}

void AntButton::applyVariantFont()
{
  QFont buttonFont = font();
  buttonFont.setWeight(variant_ == Variant::Primary ? QFont::DemiBold : QFont::Normal);
  setFont(buttonFont);
}

void AntButton::setRippleProgress(qreal progress)
{
  rippleProgress_ = progress;
  update();
}

void AntButton::startRipple(const QPointF& origin)
{
  if (!isEnabled() || rippleAnimation_ == nullptr)
  {
    return;
  }
  rippleOrigin_ = origin;
  rippleAnimation_->stop();
  rippleAnimation_->setStartValue(0.0);
  rippleAnimation_->setEndValue(1.0);
  rippleProgress_ = 0.0;
  rippleAnimation_->start();
}

QColor AntButton::contentColor() const
{
  if (!isEnabled())
  {
    return antstyle::disabledTextColor();
  }
  if (variant_ == Variant::Primary)
  {
    return QColor(Qt::white);
  }
  return (hovered_ || pressed_) ? antstyle::primaryColor() : antstyle::textColor();
}

QSize AntButton::sizeHint() const
{
  const QFontMetrics metrics(font());
  const int iconWidth = icon().isNull() ? 0 : qMax(14, iconSize().width());
  const int gap = (iconWidth > 0 && !text().isEmpty()) ? static_cast<int>(kIconGap) : 0;
  const int width = qMax(64, metrics.horizontalAdvance(text()) + iconWidth + gap +
                                2 * horizontalPadding(variant_));
  const int height = qMax(antstyle::kButtonHeight, metrics.height() + 16);
  return QSize(width, height);
}

QSize AntButton::minimumSizeHint() const
{
  return sizeHint();
}

void AntButton::paintEvent(QPaintEvent* event)
{
  Q_UNUSED(event);

  QPainter painter(this);
  painter.setRenderHint(QPainter::Antialiasing, true);

  const QRectF rect = QRectF(this->rect()).adjusted(0.5, 0.5, -0.5, -0.5);
  const qreal radius = static_cast<qreal>(antstyle::kRadius);

  QColor fill = antstyle::surfaceColor();
  QColor border = antstyle::borderColor();
  if (!isEnabled())
  {
    fill = antstyle::disabledSurfaceColor();
    border = antstyle::borderColor();
  }
  else if (variant_ == Variant::Primary)
  {
    fill = pressed_ ? antstyle::primaryActiveColor()
                    : (hovered_ ? antstyle::primaryHoverColor() : antstyle::primaryColor());
    border = fill;
  }
  else
  {
    fill = pressed_ ? antstyle::primarySoftColor() : antstyle::surfaceColor();
    border = (hovered_ || pressed_) ? antstyle::primaryColor() : antstyle::borderColor();
  }

  painter.setPen(QPen(border, 1.0));
  painter.setBrush(fill);
  painter.drawRoundedRect(rect, radius, radius);

  // 波纹：按按下点扩散的浅色圆，裁剪在按钮圆角内。
  if (rippleAnimation_ != nullptr && rippleAnimation_->state() == QAbstractAnimation::Running)
  {
    QPainterPath clipPath;
    clipPath.addRoundedRect(rect, radius, radius);
    painter.save();
    painter.setClipPath(clipPath);

    QColor ripple = variant_ == Variant::Primary ? QColor(Qt::white) : antstyle::primaryColor();
    ripple.setAlphaF(0.22 * (1.0 - rippleProgress_));
    const qreal maxRadius = std::hypot(rect.width(), rect.height());
    const qreal currentRadius = maxRadius * rippleProgress_;
    painter.setPen(Qt::NoPen);
    painter.setBrush(ripple);
    painter.drawEllipse(rippleOrigin_, currentRadius, currentRadius);
    painter.restore();
  }

  // 键盘焦点：描边内侧细环，不改变按钮主色。
  if (hasFocus() && isEnabled())
  {
    QColor ring = variant_ == Variant::Primary ? QColor(Qt::white) : antstyle::primaryColor();
    ring.setAlpha(150);
    painter.setPen(QPen(ring, 1.0));
    painter.setBrush(Qt::NoBrush);
    painter.drawRoundedRect(rect.adjusted(2.0, 2.0, -2.0, -2.0), radius - 1.0, radius - 1.0);
  }

  // 图标 + 文字作为一个整体水平居中；有图标时图标在左、间距 8。
  const QFontMetricsF metrics(font());
  const qreal textWidth = text().isEmpty() ? 0.0 : metrics.horizontalAdvance(text());
  const qreal iconWidth = icon().isNull() ? 0.0 : qMax(14, iconSize().width());
  const qreal gap = (iconWidth > 0.0 && textWidth > 0.0) ? kIconGap : 0.0;
  qreal x = rect.center().x() - (iconWidth + gap + textWidth) / 2.0;

  if (iconWidth > 0.0)
  {
    const QRectF iconRect(x, rect.center().y() - iconWidth / 2.0, iconWidth, iconWidth);
    icon().paint(&painter, iconRect.toRect(), Qt::AlignCenter,
                 isEnabled() ? QIcon::Normal : QIcon::Disabled);
    x += iconWidth + gap;
  }

  if (textWidth > 0.0)
  {
    painter.setPen(contentColor());
    painter.setFont(font());
    const QRectF textRect(x, rect.top(), textWidth + 1.0, rect.height());
    painter.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft, text());
  }
}

void AntButton::enterEvent(QEvent* event)
{
  hovered_ = true;
  update();
  QPushButton::enterEvent(event);
}

void AntButton::leaveEvent(QEvent* event)
{
  hovered_ = false;
  update();
  QPushButton::leaveEvent(event);
}

void AntButton::mousePressEvent(QMouseEvent* event)
{
  if (event->button() == Qt::LeftButton)
  {
    pressed_ = true;
    startRipple(event->pos());
    update();
  }
  QPushButton::mousePressEvent(event);
}

void AntButton::mouseReleaseEvent(QMouseEvent* event)
{
  if (event->button() == Qt::LeftButton)
  {
    pressed_ = false;
    update();
  }
  QPushButton::mouseReleaseEvent(event);
}

void AntButton::focusInEvent(QFocusEvent* event)
{
  update();
  QPushButton::focusInEvent(event);
}

void AntButton::focusOutEvent(QFocusEvent* event)
{
  update();
  QPushButton::focusOutEvent(event);
}

}  // namespace ui
}  // namespace ant_ui

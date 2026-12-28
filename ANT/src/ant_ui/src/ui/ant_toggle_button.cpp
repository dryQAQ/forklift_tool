#include "ant_ui/ui/ant_toggle_button.h"

#include "ant_ui/ui/ant_style.h"

#include <QEvent>
#include <QPainter>
#include <QPropertyAnimation>

#include <algorithm>

namespace ant_ui
{
namespace ui
{
namespace
{

constexpr int kAnimationMs = 160;

}  // namespace

AntToggleButton::AntToggleButton(QWidget* parent)
  : QAbstractButton(parent)
{
  setCheckable(true);
  setCursor(Qt::PointingHandCursor);
  setFocusPolicy(Qt::StrongFocus);
  setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
  setAttribute(Qt::WA_Hover, true);

  knobAnimation_ = new QPropertyAnimation(this, "knobPosition", this);
  knobAnimation_->setDuration(kAnimationMs);
  knobAnimation_->setEasingCurve(QEasingCurve::OutCubic);
}

AntToggleButton::~AntToggleButton() = default;

void AntToggleButton::setAnimationEnabled(bool enabled)
{
  animationEnabled_ = enabled;
  if (!enabled && knobAnimation_ != nullptr)
  {
    knobAnimation_->stop();
    setKnobPosition(isChecked() ? 1.0 : 0.0);
  }
}

int AntToggleButton::trackHeight() const
{
  return qBound(24, fontMetrics().height() + 8, 30);
}

int AntToggleButton::trackWidth() const
{
  return trackHeight() * 2;
}

QSize AntToggleButton::sizeHint() const
{
  return QSize(trackWidth(), trackHeight());
}

QSize AntToggleButton::minimumSizeHint() const
{
  return sizeHint();
}

void AntToggleButton::setKnobPosition(qreal position)
{
  const qreal clamped = qBound(0.0, position, 1.0);
  if (qFuzzyCompare(knobPosition_ + 1.0, clamped + 1.0))
  {
    return;
  }
  knobPosition_ = clamped;
  update();
}

void AntToggleButton::checkStateSet()
{
  QAbstractButton::checkStateSet();
  const qreal target = isChecked() ? 1.0 : 0.0;
  if (knobAnimation_ == nullptr || !animationEnabled_ || !isVisible())
  {
    if (knobAnimation_ != nullptr)
    {
      knobAnimation_->stop();
    }
    setKnobPosition(target);
    return;
  }
  knobAnimation_->stop();
  knobAnimation_->setStartValue(knobPosition_);
  knobAnimation_->setEndValue(target);
  knobAnimation_->start();
}

void AntToggleButton::paintEvent(QPaintEvent* event)
{
  Q_UNUSED(event);
  QPainter painter(this);
  painter.setRenderHint(QPainter::Antialiasing, true);

  const qreal height = static_cast<qreal>(trackHeight());
  const qreal width = static_cast<qreal>(trackWidth());
  const QRectF trackRect((this->width() - width) * 0.5, (this->height() - height) * 0.5,
                         width, height);
  const qreal radius = height * 0.5;

  QColor trackColor;
  QColor knobColor = Qt::white;
  if (!isEnabled())
  {
    trackColor = QColor(QStringLiteral("#e8e8e8"));
    knobColor = QColor(QStringLiteral("#fafafa"));
  }
  else if (isChecked())
  {
    trackColor = hovered_ ? antstyle::primaryHoverColor() : antstyle::primaryColor();
  }
  else
  {
    trackColor = hovered_ ? QColor(QStringLiteral("#a6a6a6"))
                          : QColor(QStringLiteral("#bfbfbf"));
  }

  painter.setPen(Qt::NoPen);
  painter.setBrush(trackColor);
  painter.drawRoundedRect(trackRect, radius, radius);

  // 键盘焦点：在滑轨内缘补一条细轮廓（关闭=主色，开启=白色半透明），
  // 不改变控件尺寸。
  if (hasFocus() && isEnabled())
  {
    QColor focusColor = isChecked() ? QColor(255, 255, 255, 170) : antstyle::primaryColor();
    painter.setPen(QPen(focusColor, 1.5));
    painter.setBrush(Qt::NoBrush);
    painter.drawRoundedRect(trackRect.adjusted(1.5, 1.5, -1.5, -1.5),
                            qMax(0.0, radius - 1.5), qMax(0.0, radius - 1.5));
  }

  const qreal margin = 3.0;
  const qreal knobSize = height - margin * 2.0;
  const qreal travel = width - knobSize - margin * 2.0;
  const QRectF knobRect(trackRect.left() + margin + travel * knobPosition_,
                        trackRect.top() + margin, knobSize, knobSize);
  painter.setBrush(knobColor);
  painter.setPen(QPen(QColor(0, 0, 0, isEnabled() ? 24 : 12), 1.0));
  painter.drawEllipse(knobRect);
}

void AntToggleButton::enterEvent(QEvent* event)
{
  hovered_ = true;
  update();
  QAbstractButton::enterEvent(event);
}

void AntToggleButton::leaveEvent(QEvent* event)
{
  hovered_ = false;
  update();
  QAbstractButton::leaveEvent(event);
}

}  // namespace ui
}  // namespace ant_ui

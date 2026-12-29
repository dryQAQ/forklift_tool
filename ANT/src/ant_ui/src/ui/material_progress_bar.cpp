#include "ant_ui/ui/material_progress_bar.h"

#include "ant_ui/ui/app_theme.h"

#include <QAbstractAnimation>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QVariantAnimation>

#include <algorithm>

namespace ant_ui
{
namespace ui
{

MaterialProgressBar::MaterialProgressBar(QWidget* parent) : QProgressBar(parent)
{
  setRange(0, 100);
  setTextVisible(false);
  setMinimumHeight(10);
  setMaximumHeight(10);
  setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

  animation_ = new QVariantAnimation(this);
  animation_->setDuration(300);
  animation_->setEasingCurve(QEasingCurve::InOutCubic);
  connect(animation_, &QVariantAnimation::valueChanged, this,
          [this](const QVariant& value) { setValue(value.toInt()); });

  indeterminateAnimation_ = new QVariantAnimation(this);
  indeterminateAnimation_->setStartValue(0.0);
  indeterminateAnimation_->setEndValue(1.0);
  indeterminateAnimation_->setDuration(1500);
  indeterminateAnimation_->setLoopCount(-1);
  indeterminateAnimation_->setEasingCurve(QEasingCurve::InOutSine);
  connect(indeterminateAnimation_, &QVariantAnimation::valueChanged, this,
          [this](const QVariant& value) {
            indeterminatePosition_ = value.toReal();
            update();
          });

  reloadTheme();
  setValue(0);
}

QSize MaterialProgressBar::sizeHint() const
{
  return QSize(260, 10);
}

void MaterialProgressBar::reloadTheme()
{
  const RegionPalette palette = toolActionBarPalette();
  background_ = palette.raised;
  chunk_ = themeAccent();
  success_ = QColor(QStringLiteral("#52c41a"));
  update();
}

void MaterialProgressBar::setGradientColors(const QColor& track, const QColor& start,
                                           const QColor& end)
{
  background_ = track;
  chunk_ = start;
  gradientEnd_ = end;
  update();
}

void MaterialProgressBar::setRealProgress(int targetValue)
{
  targetValue = std::clamp(targetValue, minimum(), maximum());
  if (indeterminate_)
  {
    setIndeterminate(false);
  }
  if (targetValue <= value())
  {
    animation_->stop();
    setValue(targetValue);
    return;
  }
  if (animation_->state() == QAbstractAnimation::Running &&
      animation_->endValue().toInt() == targetValue)
  {
    return;
  }
  animation_->stop();
  animation_->setStartValue(value());
  animation_->setEndValue(targetValue);
  const double deltaRatio =
      maximum() > minimum() ? double(targetValue - value()) / double(maximum() - minimum()) : 0.0;
  const int duration = std::clamp(static_cast<int>(deltaRatio * 100.0 / 0.02), 180, 1200);
  animation_->setDuration(duration);
  animation_->start();
}

void MaterialProgressBar::setIndeterminate(bool enabled)
{
  if (indeterminate_ == enabled)
  {
    return;
  }
  indeterminate_ = enabled;
  if (enabled)
  {
    animation_->stop();
    if (indeterminateAnimation_->state() != QAbstractAnimation::Running)
    {
      indeterminateAnimation_->start();
    }
  }
  else
  {
    indeterminateAnimation_->stop();
    indeterminatePosition_ = 0.0;
  }
  update();
}

void MaterialProgressBar::paintEvent(QPaintEvent*)
{
  QPainter painter(this);
  painter.setRenderHint(QPainter::Antialiasing);
  const QRectF rect = this->rect();
  const qreal radius = rect.height() / 2.0;
  painter.setPen(Qt::NoPen);
  painter.setBrush(background_);
  painter.drawRoundedRect(rect, radius, radius);

  const auto drawChunk = [&](const QRectF& chunk, const QColor& solidColor) {
    if (gradientEnd_.isValid())
    {
      QLinearGradient gradient(chunk.topLeft(), chunk.topRight());
      gradient.setColorAt(0.0, chunk_);
      gradient.setColorAt(1.0, gradientEnd_);
      painter.setBrush(gradient);
    }
    else
    {
      painter.setBrush(solidColor);
    }
    painter.drawRoundedRect(chunk, radius, radius);
  };

  QPainterPath clip;
  clip.addRoundedRect(rect, radius, radius);
  painter.setClipPath(clip);
  if (indeterminate_)
  {
    const qreal widthRatio = 0.4;
    const qreal start =
        rect.left() + (rect.width() + widthRatio * rect.width()) * indeterminatePosition_ -
        widthRatio * rect.width();
    drawChunk(QRectF(start, rect.top(), widthRatio * rect.width(), rect.height()), chunk_);
    return;
  }

  const double progress =
      maximum() > minimum() ? double(value() - minimum()) / double(maximum() - minimum()) : 0.0;
  const qreal chunkWidth = rect.width() * std::clamp(progress, 0.0, 1.0);
  if (chunkWidth <= 0.0)
  {
    return;
  }
  drawChunk(QRectF(rect.left(), rect.top(), chunkWidth, rect.height()),
            progress > 0.5 ? success_ : chunk_);
}

}  // namespace ui
}  // namespace ant_ui

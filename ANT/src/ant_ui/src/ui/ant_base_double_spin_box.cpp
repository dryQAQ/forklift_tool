/**
 * @file ant_base_double_spin_box.cpp
 * @brief AntBaseDoubleSpinBox 的实现：QSS 圆角边框 + 自绘滑入箭头。
 */
#include "ant_ui/ui/ant_base_double_spin_box.h"

#include "ant_ui/ui/ant_style.h"

#include <QAbstractAnimation>
#include <QEvent>
#include <QFocusEvent>
#include <QLineEdit>
#include <QPainter>
#include <QPen>
#include <QPointF>
#include <QPolygonF>
#include <QResizeEvent>

namespace ant_ui
{
namespace ui
{
namespace
{

/** @brief 滑入动画时长（参考 AntBaseDoubleSpinBox 的 300ms，略缩短更跟手）。 */
constexpr int kSlideDurationMs = 220;
/** @brief 箭头按钮与边框的距离。 */
constexpr int kButtonInset = 4;
/** @brief 箭头按钮距上下边框的留白。 */
constexpr int kButtonTop = 2;

/**
 * @brief 数字框右侧的上下箭头按钮。
 *
 * 参考实现用 SVG 图标；这里用 QPainter 画折线，避免引入 QtSvg 编译依赖和资源文件。
 */
class SpinArrowButton : public QToolButton
{
public:
  explicit SpinArrowButton(bool up, QWidget* parent)
    : QToolButton(parent)
    , up_(up)
  {
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::NoFocus);
    setAutoRaise(true);
    setStyleSheet(QStringLiteral("QToolButton { border: none; background: transparent; }"));
  }

protected:
  void enterEvent(QEvent* event) override
  {
    update();
    QToolButton::enterEvent(event);
  }

  void leaveEvent(QEvent* event) override
  {
    update();
    QToolButton::leaveEvent(event);
  }

  void paintEvent(QPaintEvent* event) override
  {
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    QColor color;
    if (!isEnabled())
    {
      color = antstyle::disabledTextColor();
    }
    else if (underMouse())
    {
      color = antstyle::primaryColor();
    }
    else
    {
      color = QColor(140, 140, 140);
    }

    QPen pen(color, 1.3);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    painter.setPen(pen);

    const qreal width = this->width();
    const qreal height = this->height();
    const qreal centerX = width / 2.0;
    const qreal centerY = height / 2.0;
    const qreal half = qMin(width, height) * 0.22;

    QPolygonF chevron;
    if (up_)
    {
      chevron << QPointF(centerX - half, centerY + half * 0.45)
              << QPointF(centerX, centerY - half * 0.55)
              << QPointF(centerX + half, centerY + half * 0.45);
    }
    else
    {
      chevron << QPointF(centerX - half, centerY - half * 0.45)
              << QPointF(centerX, centerY + half * 0.55)
              << QPointF(centerX + half, centerY - half * 0.45);
    }
    painter.drawPolyline(chevron);
  }

private:
  bool up_{false};
};

}  // namespace

AntBaseDoubleSpinBox::AntBaseDoubleSpinBox(QWidget* parent)
  : QDoubleSpinBox(parent)
{
  // 属性选择器让样式只依赖本控件，不占用调用方的 objectName。
  setProperty("antSpinStyle", true);
  setButtonSymbols(QAbstractSpinBox::NoButtons);
  setMinimumHeight(antstyle::kControlHeight);
  setContextMenuPolicy(Qt::DefaultContextMenu);
  applyStyleSheet();

  plusButton_ = new SpinArrowButton(true, this);
  plusButton_->setToolTip(QStringLiteral("增加"));
  minusButton_ = new SpinArrowButton(false, this);
  minusButton_->setToolTip(QStringLiteral("减少"));
  connect(plusButton_, &QToolButton::clicked, this, [this]() { stepBy(1); });
  connect(minusButton_, &QToolButton::clicked, this, [this]() { stepBy(-1); });

  animation_ = new QPropertyAnimation(this, "buttonX", this);
  animation_->setDuration(kSlideDurationMs);
  animation_->setEasingCurve(QEasingCurve::OutCubic);
}

AntBaseDoubleSpinBox::~AntBaseDoubleSpinBox() = default;

void AntBaseDoubleSpinBox::applyStyleSheet()
{
  QString sheet = QString::fromLatin1(R"(
    QDoubleSpinBox[antSpinStyle="true"] {
      background: #ffffff;
      border: 2px solid %1;
      border-radius: 6px;
      color: #1f2329;
      selection-background-color: %2;
      selection-color: #ffffff;
    }
    QDoubleSpinBox[antSpinStyle="true"]:hover {
      border-color: %3;
    }
    QDoubleSpinBox[antSpinStyle="true"]:focus {
      border-color: %2;
    }
    QDoubleSpinBox[antSpinStyle="true"]:disabled {
      background: #f5f5f5;
      color: #bfbfbf;
      border-color: #d9d9d9;
    }
    QDoubleSpinBox[antSpinStyle="true"] QLineEdit {
      border: none;
      background: transparent;
      color: #1f2329;
    }
  )");
  sheet = sheet.arg(antstyle::spinBorderColor().name())
              .arg(antstyle::primaryColor().name())
              .arg(antstyle::primaryHoverColor().name());
  setStyleSheet(sheet);
}

void AntBaseDoubleSpinBox::setButtonX(int x)
{
  buttonX_ = x;
  updateButtonsPosition();
}

void AntBaseDoubleSpinBox::updateButtonsPosition()
{
  if (plusButton_ == nullptr || minusButton_ == nullptr)
  {
    return;
  }
  plusButton_->move(buttonX_, kButtonTop);
  minusButton_->move(buttonX_, kButtonTop + plusButton_->height());
}

void AntBaseDoubleSpinBox::enterEvent(QEvent* event)
{
  if (animation_ != nullptr)
  {
    if (animation_->state() == QAbstractAnimation::Running)
    {
      animation_->stop();
    }
    animation_->setDirection(QAbstractAnimation::Forward);
    animation_->start();
  }
  QDoubleSpinBox::enterEvent(event);
}

void AntBaseDoubleSpinBox::leaveEvent(QEvent* event)
{
  if (animation_ != nullptr)
  {
    if (animation_->state() == QAbstractAnimation::Running)
    {
      animation_->stop();
    }
    animation_->setDirection(QAbstractAnimation::Backward);
    animation_->start();
  }
  QDoubleSpinBox::leaveEvent(event);
}

void AntBaseDoubleSpinBox::stepBy(int steps)
{
  QDoubleSpinBox::stepBy(steps);
  if (QLineEdit* edit = lineEdit())
  {
    edit->deselect();
    edit->setCursorPosition(edit->text().length());
  }
}

void AntBaseDoubleSpinBox::resizeEvent(QResizeEvent* event)
{
  QDoubleSpinBox::resizeEvent(event);
  if (plusButton_ == nullptr || minusButton_ == nullptr || animation_ == nullptr)
  {
    return;
  }

  const int available = height() - 2 * kButtonTop;
  const int buttonHeight = qMax(10, available / 2);
  const int buttonWidth = buttonHeight;
  plusButton_->setFixedSize(buttonWidth, buttonHeight);
  minusButton_->setFixedSize(buttonWidth, buttonHeight);

  const int startX = width();
  const int endX = qMax(kButtonTop, width() - buttonWidth - kButtonInset);
  if (animation_->state() != QAbstractAnimation::Running)
  {
    buttonX_ = startX;
    animation_->setStartValue(startX);
    animation_->setEndValue(endX);
    updateButtonsPosition();
  }

  // 右侧始终给箭头预留空间，避免悬停滑入时盖住数字/光标。
  if (QLineEdit* edit = lineEdit())
  {
    edit->setTextMargins(8, 0, buttonWidth + 8, 0);
  }
}

void AntBaseDoubleSpinBox::focusInEvent(QFocusEvent* event)
{
  QDoubleSpinBox::focusInEvent(event);
  update();
}

void AntBaseDoubleSpinBox::focusOutEvent(QFocusEvent* event)
{
  QDoubleSpinBox::focusOutEvent(event);
  update();
}

}  // namespace ui
}  // namespace ant_ui

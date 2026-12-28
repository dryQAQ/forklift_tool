/**
 * @file ant_base_input.cpp
 * @brief AntBaseInput 的实现：QProxyStyle 自绘圆角面板 + 聚焦内发光。
 */
#include "ant_ui/ui/ant_base_input.h"

#include "ant_ui/ui/ant_style.h"

#include <QEvent>
#include <QFocusEvent>
#include <QPainter>
#include <QPalette>
#include <QPen>
#include <QProxyStyle>
#include <QStyleOption>

namespace ant_ui
{
namespace ui
{

/**
 * @brief 只服务 AntBaseInput 的面板样式。
 *
 * 参考实现用 objectName()=="AntBaseInput" 判断；本仓设置页需要保留业务 objectName
 * （测试按 settingsVehicleHost 等查找），因此改为绑定 owner 指针。
 */
class AntBaseInputStyle : public QProxyStyle
{
public:
  explicit AntBaseInputStyle(QWidget* owner)
    : QProxyStyle()
    , owner_(owner)
  {
  }

  QRect subElementRect(SubElement element, const QStyleOption* option,
                       const QWidget* widget) const override
  {
    QRect rect = QProxyStyle::subElementRect(element, option, widget);
    if (widget == owner_ && element == SE_LineEditContents)
    {
      const int padding = 10;
      rect.adjust(padding, 0, -padding, 0);
    }
    return rect;
  }

  void drawPrimitive(PrimitiveElement element, const QStyleOption* option, QPainter* painter,
                     const QWidget* widget) const override
  {
    if (widget != owner_ || element != PE_PanelLineEdit || option == nullptr ||
        painter == nullptr)
    {
      QProxyStyle::drawPrimitive(element, option, painter, widget);
      return;
    }

    const bool enabled = (option->state & State_Enabled) != 0;
    const bool focused = (option->state & State_HasFocus) != 0;
    const bool hovered = (option->state & State_MouseOver) != 0;

    QColor background = enabled ? antstyle::surfaceColor() : antstyle::disabledSurfaceColor();
    QColor border = antstyle::borderColor();
    if (focused && enabled)
    {
      border = antstyle::primaryColor();
    }
    else if (hovered && enabled)
    {
      border = antstyle::primaryHoverColor();
    }

    const QRectF rect = QRectF(option->rect).adjusted(0.5, 0.5, -0.5, -0.5);
    const qreal radius = static_cast<qreal>(antstyle::kInputRadius);

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setPen(QPen(border, 1.0));
    painter->setBrush(background);
    painter->drawRoundedRect(rect, radius, radius);

    // 聚焦：边框内侧的浅蓝发光环（参考 AntBaseInput 的 focus shadow，改为内绘，
    // 避免控件在紧凑表单里需要额外外边距）。
    if (focused && enabled)
    {
      QColor glow = antstyle::primaryColor();
      glow.setAlpha(55);
      painter->setPen(QPen(glow, 3.0));
      painter->setBrush(Qt::NoBrush);
      painter->drawRoundedRect(rect.adjusted(2.0, 2.0, -2.0, -2.0), radius - 1.0, radius - 1.0);

      glow.setAlpha(110);
      painter->setPen(QPen(glow, 1.0));
      painter->drawRoundedRect(rect.adjusted(1.0, 1.0, -1.0, -1.0), radius - 0.5, radius - 0.5);
    }

    painter->restore();
  }

private:
  const QWidget* owner_{nullptr};
};

AntBaseInput::AntBaseInput(QWidget* parent)
  : QLineEdit(parent)
{
  setMinimumHeight(antstyle::kControlHeight);
  setAttribute(Qt::WA_Hover, true);

  QPalette pal = palette();
  pal.setColor(QPalette::Text, antstyle::textColor());
  pal.setColor(QPalette::PlaceholderText, antstyle::placeholderColor());
  pal.setColor(QPalette::Disabled, QPalette::Text, antstyle::disabledTextColor());
  pal.setColor(QPalette::Disabled, QPalette::PlaceholderText, antstyle::disabledTextColor());
  setPalette(pal);

  style_ = new AntBaseInputStyle(this);
  // QWidget::setStyle 不接管样式对象所有权；挂到控件上由 Qt 父子机制释放。
  style_->setParent(this);
  setStyle(style_);
}

AntBaseInput::~AntBaseInput() = default;

void AntBaseInput::enterEvent(QEvent* event)
{
  update();
  QLineEdit::enterEvent(event);
}

void AntBaseInput::leaveEvent(QEvent* event)
{
  update();
  QLineEdit::leaveEvent(event);
}

void AntBaseInput::focusInEvent(QFocusEvent* event)
{
  QLineEdit::focusInEvent(event);
  update();
}

void AntBaseInput::focusOutEvent(QFocusEvent* event)
{
  QLineEdit::focusOutEvent(event);
  update();
}

}  // namespace ui
}  // namespace ant_ui

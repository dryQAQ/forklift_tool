/**
 * @file ant_message.cpp
 * @brief AntMessage 的实现：参考组件的浅色消息条，去掉 DesignSystem 依赖。
 */
#include "ant_ui/ui/ant_message.h"

#include <QColor>
#include <QFont>
#include <QFontMetrics>
#include <QGraphicsDropShadowEffect>
#include <QPainter>
#include <QTimer>

#include <algorithm>

namespace ant_ui
{
namespace ui
{
namespace
{

// 与参考组件一致的浅色消息条几何参数。
constexpr int kPadding = 18;
constexpr int kIconSize = 20;
constexpr int kIconSpacing = 10;
constexpr int kHeight = 40;
constexpr int kMinWidth = 130;
constexpr qreal kRadius = 8.0;

/** @brief 消息文字颜色（参考 DesignSystem 浅色主题 msgTextColor）。 */
const QColor kTextColor(30, 30, 30);
/** @brief 消息背景颜色（参考 DesignSystem 浅色主题 msgBgColor）。 */
const QColor kBackgroundColor(255, 255, 255);

/** @brief 参考 AntMessage 的固定字号。 */
QFont messageFont()
{
  QFont font;
  font.setPointSizeF(10.5);
  return font;
}

}  // namespace

AntMessage::AntMessage(QWidget* parent, Type type, const QString& message, int maxWidth)
    : QWidget(parent), type_(type), message_(message.simplified()), maxWidth_(maxWidth)
{
  // 透明背景 + 不接收鼠标：消息浮在界面上，不能挡住画布框选/拖动/右键手势。
  setAttribute(Qt::WA_TranslucentBackground);
  setAttribute(Qt::WA_TransparentForMouseEvents);
  setFocusPolicy(Qt::NoFocus);

  initResources();
  updateTextLayout();

  timer_ = new QTimer(this);
  timer_->setSingleShot(true);
  connect(timer_, &QTimer::timeout, this, [this]() {
    timeoutOccurred_ = true;
    emit requestExit(this);
  });
}

AntMessage::~AntMessage() = default;

void AntMessage::initResources()
{
  switch (type_)
  {
    case Info:
      icon_ = QIcon(QStringLiteral(":/icons/ant-message-info.svg"));
      break;
    case Success:
      icon_ = QIcon(QStringLiteral(":/icons/ant-message-success.svg"));
      break;
    case Error:
      icon_ = QIcon(QStringLiteral(":/icons/ant-message-error.svg"));
      break;
    case Warning:
      icon_ = QIcon(QStringLiteral(":/icons/ant-message-warning.svg"));
      break;
  }

  // 与参考组件一致的阴影：卡片浮在界面上。
  auto* shadow = new QGraphicsDropShadowEffect(this);
  shadow->setBlurRadius(20);
  shadow->setOffset(0, 2);
  shadow->setColor(QColor(0, 0, 0, 80));
  setGraphicsEffect(shadow);
}

void AntMessage::updateTextLayout()
{
  const QFontMetrics metrics(messageFont());

  // 可用文本宽度 = 总宽 - 左右 padding - 图标 - 图标/文字间距。
  const int naturalTextWidth = metrics.horizontalAdvance(message_);
  int maxTextWidth = naturalTextWidth;
  if (maxWidth_ > 0)
  {
    maxTextWidth = std::max(40, maxWidth_ - kPadding * 2 - kIconSize - kIconSpacing);
  }

  displayText_ = metrics.elidedText(message_, Qt::ElideRight, maxTextWidth);
  const int textWidth = std::min(naturalTextWidth, metrics.horizontalAdvance(displayText_));

  int width = kPadding + kIconSize + kIconSpacing + textWidth + kPadding;
  width = std::max(width, kMinWidth);
  if (maxWidth_ > 0)
  {
    width = std::min(width, std::max(maxWidth_, 1));
  }
  setFixedSize(width, kHeight);
}

void AntMessage::setAvailableWidth(int maxWidth)
{
  if (maxWidth_ == maxWidth)
  {
    return;
  }
  maxWidth_ = maxWidth;
  updateTextLayout();
}

void AntMessage::startDisplayTimer(int ms)
{
  if (ms <= 0)
  {
    timer_->stop();
    return;
  }
  // 重复文案续期时也从头计时。
  timeoutOccurred_ = false;
  timer_->start(ms);
}

void AntMessage::setCustomOpacity(qreal opacity)
{
  customOpacity_ = std::clamp(opacity, 0.0, 1.0);
  update();
}

QColor AntMessage::typeColor() const
{
  switch (type_)
  {
    case Info:
      return QColor(0x12, 0x96, 0xdb);
    case Success:
      return QColor(0x2a, 0xbb, 0x50);
    case Error:
      return QColor(0xff, 0x52, 0x52);
    case Warning:
      return QColor(0xf9, 0xa8, 0x25);
  }
  return QColor(0x12, 0x96, 0xdb);
}

void AntMessage::paintEvent(QPaintEvent* event)
{
  Q_UNUSED(event);

  QPainter painter(this);
  painter.setRenderHint(QPainter::Antialiasing);
  painter.setOpacity(customOpacity_);

  // 背景圆角
  painter.setPen(Qt::NoPen);
  painter.setBrush(kBackgroundColor);
  painter.drawRoundedRect(rect(), kRadius, kRadius);

  // 类型图标；qsvg 插件缺失时画同色圆点，保证消息仍可读。
  const QRect iconRect(kPadding, (height() - kIconSize) / 2, kIconSize, kIconSize);
  if (!icon_.isNull())
  {
    icon_.paint(&painter, iconRect, Qt::AlignCenter, QIcon::Normal, QIcon::Off);
  }
  else
  {
    painter.setPen(Qt::NoPen);
    painter.setBrush(typeColor());
    painter.drawEllipse(iconRect.adjusted(3, 3, -3, -3));
  }

  // 单行文本
  painter.setFont(messageFont());
  painter.setPen(kTextColor);
  const QRect textRect =
      rect().adjusted(kPadding + kIconSize + kIconSpacing, 0, -kPadding, 0);
  painter.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine, displayText_);
}

}  // namespace ui
}  // namespace ant_ui

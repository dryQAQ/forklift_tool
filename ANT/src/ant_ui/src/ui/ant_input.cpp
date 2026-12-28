#include "ant_ui/ui/ant_input.h"

#include "ant_ui/ui/ant_style.h"

#include <QIcon>
#include <QKeyEvent>
#include <QPainter>
#include <QPen>
#include <QPixmap>
#include <QResizeEvent>
#include <QSize>
#include <QToolButton>

namespace ant_ui
{
namespace ui
{
namespace
{

/** @brief 放大镜图标：圆 + 手柄，按需着色（参考实现是 QtSvg 的 search.svg）。 */
QPixmap makeSearchPixmap(const QColor& color)
{
  const int size = 34;
  QPixmap pixmap(size, size);
  pixmap.fill(Qt::transparent);
  QPainter painter(&pixmap);
  painter.setRenderHint(QPainter::Antialiasing, true);
  QPen pen(color, 2.6);
  pen.setCapStyle(Qt::RoundCap);
  pen.setJoinStyle(Qt::RoundJoin);
  painter.setPen(pen);
  painter.setBrush(Qt::NoBrush);
  painter.drawEllipse(QPointF(13.5, 13.5), 7.8, 7.8);
  painter.drawLine(QPointF(19.4, 19.4), QPointF(26.0, 26.0));
  painter.end();
  return pixmap;
}

QIcon makeSearchIcon()
{
  QIcon icon;
  icon.addPixmap(makeSearchPixmap(antstyle::placeholderColor()), QIcon::Normal);
  // 悬停/按下换成主色，和 Ant 控件的聚焦描边一致。
  icon.addPixmap(makeSearchPixmap(antstyle::primaryHoverColor()), QIcon::Active);
  icon.addPixmap(makeSearchPixmap(antstyle::primaryActiveColor()), QIcon::Selected);
  icon.addPixmap(makeSearchPixmap(antstyle::disabledTextColor()), QIcon::Disabled);
  return icon;
}

}  // namespace

AntInput::AntInput(QWidget* parent)
  : AntBaseInput(parent)
{
  searchButton_ = new QToolButton(this);
  searchButton_->setObjectName(QStringLiteral("antInputSearchButton"));
  searchButton_->setCursor(Qt::PointingHandCursor);
  searchButton_->setToolTip(QStringLiteral("搜索"));
  searchButton_->setFocusPolicy(Qt::NoFocus);
  searchButton_->setAutoRaise(true);
  searchButton_->setIcon(makeSearchIcon());
  searchButton_->setIconSize(QSize(16, 16));
  searchButton_->setFixedSize(20, 20);
  searchButton_->setStyleSheet(QStringLiteral(
      "QToolButton { border:none; padding:0; background:transparent; }"
      "QToolButton:hover { background:transparent; }"));
  connect(searchButton_, &QToolButton::clicked, this, &AntInput::emitSearch);
  connect(this, &QLineEdit::returnPressed, this, &AntInput::emitSearch);

  updateSearchButtonPosition();
}

AntInput::~AntInput() = default;

void AntInput::setSearchButtonToolTip(const QString& text)
{
  if (searchButton_ != nullptr)
  {
    searchButton_->setToolTip(text);
  }
}

void AntInput::resizeEvent(QResizeEvent* event)
{
  AntBaseInput::resizeEvent(event);
  updateSearchButtonPosition();
}

void AntInput::keyPressEvent(QKeyEvent* event)
{
  // 回车由 returnPressed 统一转 searchTriggered()；这里只吞掉 Esc 的“清空”语义。
  if (event != nullptr && event->key() == Qt::Key_Escape && !text().isEmpty())
  {
    clear();
    event->accept();
    return;
  }
  AntBaseInput::keyPressEvent(event);
}

void AntInput::emitSearch()
{
  emit searchTriggered();
}

void AntInput::updateSearchButtonPosition()
{
  if (searchButton_ == nullptr)
  {
    return;
  }
  // 放大镜固定贴左侧：与 AntBaseInput 的 10 px 文本内边距叠加后视觉才均衡。
  const int padding = 10;
  const int buttonSize = searchButton_->width();
  searchButton_->move(padding, (height() - buttonSize) / 2);
  const int leftMargin = padding + buttonSize + 6;
  if (textMargins().left() != leftMargin)
  {
    setTextMargins(leftMargin, 0, 0, 0);
  }
}

}  // namespace ui
}  // namespace ant_ui

#include "ant_ui/ui/window_title_bar.h"

#include "ant_ui/ui/app_theme.h"

#include <QAbstractButton>
#include <QApplication>
#include <QEvent>
#include <QFont>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPaintEvent>
#include <QPen>
#include <QPixmap>
#include <QSizePolicy>

namespace ant_ui
{
namespace ui
{
namespace
{

constexpr int kTitleBarHeight = 40;
constexpr int kButtonWidth = 46;
constexpr int kButtonHeight = 28;
constexpr int kIconSize = 20;

/**
 * @brief 标题栏窗口控制按钮：自绘最小化/最大化/还原/关闭图形，避免依赖图片皮肤。
 */
class WindowTitleBarButton final : public QAbstractButton
{
public:
  enum class Kind
  {
    Minimize,
    Maximize,
    Restore,
    Close,
  };

  explicit WindowTitleBarButton(Kind kind, QWidget* parent = nullptr)
    : QAbstractButton(parent)
    , kind_(kind)
  {
    setFocusPolicy(Qt::NoFocus);
    setFixedSize(kButtonWidth, kButtonHeight);
    setAttribute(Qt::WA_Hover, true);
    setCursor(Qt::ArrowCursor);
  }

  void setColors(const QColor& foreground, const QColor& hover, const QColor& pressed)
  {
    foreground_ = foreground;
    hover_ = hover;
    pressed_ = pressed;
    closeHover_ = QColor(QStringLiteral("#c42b1c"));
    update();
  }

protected:
  void enterEvent(QEvent* event) override
  {
    QAbstractButton::enterEvent(event);
    update();
  }

  void leaveEvent(QEvent* event) override
  {
    QAbstractButton::leaveEvent(event);
    update();
  }

  void paintEvent(QPaintEvent* event) override
  {
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const bool hovered = underMouse();
    const bool down = isDown();
    QColor background;
    if (kind_ == Kind::Close && (hovered || down))
    {
      background = down ? closeHover_.darker(112) : closeHover_;
    }
    else if (down)
    {
      background = pressed_;
    }
    else if (hovered)
    {
      background = hover_;
    }

    if (background.isValid() && background.alpha() > 0)
    {
      painter.setPen(Qt::NoPen);
      painter.setBrush(background);
      painter.drawRoundedRect(QRectF(rect()).adjusted(2.0, 1.0, -2.0, -1.0), 4.0, 4.0);
    }

    QColor glyph = foreground_;
    if (kind_ == Kind::Close && (hovered || down))
    {
      glyph = QColor(Qt::white);
    }
    painter.setPen(QPen(glyph, 1.3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(Qt::NoBrush);

    const QPointF center = QRectF(rect()).center();
    switch (kind_)
    {
    case Kind::Minimize:
      painter.drawLine(QPointF(center.x() - 5.0, center.y() + 4.0),
                       QPointF(center.x() + 5.0, center.y() + 4.0));
      break;
    case Kind::Maximize:
      painter.drawRect(QRectF(center.x() - 5.0, center.y() - 4.5, 10.0, 9.0));
      break;
    case Kind::Restore:
      painter.drawRect(QRectF(center.x() - 3.5, center.y() - 5.0, 8.5, 7.5));
      painter.drawRect(QRectF(center.x() - 5.0, center.y() - 2.0, 8.5, 7.5));
      break;
    case Kind::Close:
      painter.drawLine(QPointF(center.x() - 4.8, center.y() - 4.8),
                       QPointF(center.x() + 4.8, center.y() + 4.8));
      painter.drawLine(QPointF(center.x() + 4.8, center.y() - 4.8),
                       QPointF(center.x() - 4.8, center.y() + 4.8));
      break;
    }
  }

private:
  Kind kind_;
  QColor foreground_;
  QColor hover_;
  QColor pressed_;
  QColor closeHover_;
};

}  // namespace

WindowTitleBar::WindowTitleBar(QWidget* parent)
  : QWidget(parent)
  , background_(QStringLiteral("#ffffff"))
  , foreground_(QStringLiteral("#35475a"))
  , border_(QStringLiteral("#dfe5ec"))
  , hover_(QStringLiteral("#f2f6fa"))
  , pressed_(QStringLiteral("#e2e9ef"))
{
  setObjectName(QStringLiteral("mainWindowTitleBar"));
  setFixedHeight(kTitleBarHeight);
  setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  setAutoFillBackground(false);

  auto* layout = new QHBoxLayout(this);
  layout->setContentsMargins(12, 6, 6, 6);
  layout->setSpacing(8);

  iconLabel_ = new QLabel(this);
  iconLabel_->setObjectName(QStringLiteral("titleBarIconLabel"));
  iconLabel_->setFixedSize(kIconSize, kIconSize);
  iconLabel_->setAlignment(Qt::AlignCenter);
  iconLabel_->setAttribute(Qt::WA_TransparentForMouseEvents, true);
  layout->addWidget(iconLabel_, 0, Qt::AlignVCenter);

  titleLabel_ = new QLabel(this);
  titleLabel_->setObjectName(QStringLiteral("titleBarTitleLabel"));
  titleLabel_->setTextFormat(Qt::PlainText);
  titleLabel_->setAttribute(Qt::WA_TransparentForMouseEvents, true);
  titleLabel_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
  QFont titleFont = titleLabel_->font();
  titleFont.setPixelSize(13);
  titleLabel_->setFont(titleFont);
  layout->addWidget(titleLabel_, 0, Qt::AlignVCenter);
  layout->addStretch(1);

  minimizeButton_ = new WindowTitleBarButton(WindowTitleBarButton::Kind::Minimize, this);
  minimizeButton_->setObjectName(QStringLiteral("titleBarMinButton"));
  maximizeButton_ = new WindowTitleBarButton(WindowTitleBarButton::Kind::Maximize, this);
  maximizeButton_->setObjectName(QStringLiteral("titleBarMaxButton"));
  restoreButton_ = new WindowTitleBarButton(WindowTitleBarButton::Kind::Restore, this);
  restoreButton_->setObjectName(QStringLiteral("titleBarRestoreButton"));
  closeButton_ = new WindowTitleBarButton(WindowTitleBarButton::Kind::Close, this);
  closeButton_->setObjectName(QStringLiteral("titleBarCloseButton"));

  minimizeButton_->setToolTip(QStringLiteral("最小化"));
  minimizeButton_->setAccessibleName(QStringLiteral("最小化"));
  maximizeButton_->setToolTip(QStringLiteral("最大化"));
  maximizeButton_->setAccessibleName(QStringLiteral("最大化"));
  restoreButton_->setToolTip(QStringLiteral("还原"));
  restoreButton_->setAccessibleName(QStringLiteral("还原"));
  closeButton_->setToolTip(QStringLiteral("关闭"));
  closeButton_->setAccessibleName(QStringLiteral("关闭"));

  for (QAbstractButton* button :
       {minimizeButton_, maximizeButton_, restoreButton_, closeButton_})
  {
    layout->addWidget(button, 0, Qt::AlignVCenter);
  }

  connect(minimizeButton_, &QAbstractButton::clicked, this,
          [this]() { emit minimizeRequested(); });
  connect(maximizeButton_, &QAbstractButton::clicked, this,
          [this]() { emit maximizeRequested(); });
  connect(restoreButton_, &QAbstractButton::clicked, this,
          [this]() { emit restoreRequested(); });
  connect(closeButton_, &QAbstractButton::clicked, this,
          [this]() { emit closeRequested(); });

  if (QWidget* host = window())
  {
    host->installEventFilter(this);
    connect(host, &QWidget::windowTitleChanged, this,
            [this](const QString&) { updateWindowPresentation(); });
    connect(host, &QWidget::windowIconChanged, this,
            [this](const QIcon&) { updateWindowPresentation(); });
  }

  updateButtonColors();
  updateWindowPresentation();
  refreshWindowState();
}

QSize WindowTitleBar::sizeHint() const
{
  return QSize(320, kTitleBarHeight);
}

void WindowTitleBar::applyTheme(const RegionPalette& palette)
{
  if (palette.background.isValid())
  {
    background_ = palette.background;
  }
  if (palette.foreground.isValid())
  {
    foreground_ = palette.foreground;
  }
  if (palette.border.isValid())
  {
    border_ = palette.border;
  }
  if (palette.hover.isValid())
  {
    hover_ = palette.hover;
  }
  if (palette.pressed.isValid())
  {
    pressed_ = palette.pressed;
  }
  titleLabel_->setStyleSheet(
      QStringLiteral("color:%1; background:transparent;").arg(cssColor(foreground_)));
  updateButtonColors();
  update();
}

void WindowTitleBar::refreshWindowState()
{
  const bool zoomed = windowIsZoomed();
  if (maximizeButton_ != nullptr)
  {
    maximizeButton_->setVisible(!zoomed);
  }
  if (restoreButton_ != nullptr)
  {
    restoreButton_->setVisible(zoomed);
  }
}

void WindowTitleBar::paintEvent(QPaintEvent* event)
{
  Q_UNUSED(event);
  QPainter painter(this);
  painter.fillRect(rect(), background_);
  if (border_.isValid())
  {
    painter.setPen(border_);
    painter.drawLine(0, height() - 1, width(), height() - 1);
  }
}

void WindowTitleBar::mousePressEvent(QMouseEvent* event)
{
  if (event != nullptr && event->button() == Qt::LeftButton && !windowIsZoomed() &&
      window() != nullptr)
  {
    dragging_ = true;
    dragOffset_ = event->globalPos() - window()->pos();
  }
  QWidget::mousePressEvent(event);
}

void WindowTitleBar::mouseMoveEvent(QMouseEvent* event)
{
  if (dragging_ && event != nullptr && (event->buttons() & Qt::LeftButton) &&
      window() != nullptr)
  {
    const QPoint target = event->globalPos() - dragOffset_;
    if (window()->pos() != target)
    {
      window()->move(target);
    }
  }
  QWidget::mouseMoveEvent(event);
}

void WindowTitleBar::mouseReleaseEvent(QMouseEvent* event)
{
  dragging_ = false;
  QWidget::mouseReleaseEvent(event);
}

void WindowTitleBar::mouseDoubleClickEvent(QMouseEvent* event)
{
  if (event != nullptr && event->button() == Qt::LeftButton)
  {
    if (windowIsZoomed())
    {
      emit restoreRequested();
    }
    else
    {
      emit maximizeRequested();
    }
    event->accept();
    return;
  }
  QWidget::mouseDoubleClickEvent(event);
}

bool WindowTitleBar::eventFilter(QObject* watched, QEvent* event)
{
  if (watched != nullptr && watched == window() && event != nullptr)
  {
    switch (event->type())
    {
    case QEvent::WindowStateChange:
    case QEvent::Show:
      refreshWindowState();
      break;
    default:
      break;
    }
  }
  return QWidget::eventFilter(watched, event);
}

void WindowTitleBar::updateWindowPresentation()
{
  QWidget* host = window();
  titleLabel_->setText(host != nullptr ? host->windowTitle() : QString());

  QIcon icon = host != nullptr ? host->windowIcon() : QIcon();
  if (icon.isNull())
  {
    icon = QApplication::windowIcon();
  }
  if (icon.isNull())
  {
    iconLabel_->clear();
    iconLabel_->setVisible(false);
    return;
  }

  const qreal ratio = devicePixelRatioF();
  const int pixels = qMax(1, qRound(kIconSize * ratio));
  QPixmap pixmap = icon.pixmap(QSize(pixels, pixels), QIcon::Normal, QIcon::Off);
  if (pixmap.isNull())
  {
    iconLabel_->clear();
    iconLabel_->setVisible(false);
    return;
  }
  pixmap.setDevicePixelRatio(ratio);
  iconLabel_->setPixmap(pixmap);
  iconLabel_->setVisible(true);
}

void WindowTitleBar::updateButtonColors()
{
  for (QAbstractButton* button :
       {minimizeButton_, maximizeButton_, restoreButton_, closeButton_})
  {
    auto* titleButton = static_cast<WindowTitleBarButton*>(button);
    titleButton->setColors(foreground_, hover_, pressed_);
  }
}

bool WindowTitleBar::windowIsZoomed() const
{
  QWidget* host = window();
  return host != nullptr && (host->isMaximized() || host->isFullScreen());
}

}  // namespace ui
}  // namespace ant_ui

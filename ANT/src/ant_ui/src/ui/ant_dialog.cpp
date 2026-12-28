#include "ant_ui/ui/ant_dialog.h"

#include <QAbstractAnimation>
#include <QApplication>
#include <QCursor>
#include <QEasingCurve>
#include <QEvent>
#include <QFont>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QParallelAnimationGroup>
#include <QPen>
#include <QPoint>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QResizeEvent>
#include <QScreen>
#include <QShowEvent>
#include <QVBoxLayout>
#include <QWidget>

#include <functional>
#include <utility>

namespace ant_ui
{
namespace ui
{
namespace
{

constexpr int kOverlayMargin = 24;
constexpr int kShowAnimationMs = 180;
constexpr int kMinCardWidth = 200;
constexpr int kMinCardHeight = 120;

const char* const kPrimaryButtonStyle =
    "QPushButton {"
    " background:#2878c8; border:1px solid #2878c8; border-radius:6px;"
    " color:#ffffff; padding:6px 18px; }"
    "QPushButton:hover { background:#1f68b0; border-color:#1f68b0; }"
    "QPushButton:pressed { background:#185a99; border-color:#185a99; }"
    "QPushButton:disabled { background:#a8b2bd; border-color:#a8b2bd;"
    " color:#f4f7fa; }";

const char* const kSecondaryButtonStyle =
    "QPushButton {"
    " background:#ffffff; border:1px solid #d8e0e8; border-radius:6px;"
    " color:#27384a; padding:6px 16px; }"
    "QPushButton:hover { background:#f2f6fa; border-color:#c8d4e0; }"
    "QPushButton:pressed { background:#e8eef5; }"
    "QPushButton:disabled { background:#f7f9fb; border-color:#e3e8ee;"
    " color:#a8b2bd; }";

QScreen* screenForWidget(const QWidget* widget)
{
  if (widget != nullptr)
  {
    const QPoint center = widget->mapToGlobal(widget->rect().center());
    if (QScreen* screen = QGuiApplication::screenAt(center))
    {
      return screen;
    }
  }
  return QGuiApplication::primaryScreen();
}

/**
 * @brief 卡片右下角缩放握把。
 *
 * QSizeGrip 只认顶层窗口；overlay 模式需要缩的是卡片而不是铺满父窗口的
 * QDialog，所以这里用普通 QWidget 自己算尺寸，通过回调交给 AntDialog。
 */
class DialogSizeGrip final : public QWidget
{
public:
  explicit DialogSizeGrip(QWidget* parent, std::function<void(const QSize&)> onResize)
    : QWidget(parent)
    , onResize_(std::move(onResize))
  {
    setAttribute(Qt::WA_NoSystemBackground, true);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setCursor(Qt::SizeFDiagCursor);
    setFocusPolicy(Qt::NoFocus);
    setToolTip(QStringLiteral("拖动调整窗口大小"));
  }

  QSize sizeHint() const override { return QSize(14, 14); }

protected:
  void paintEvent(QPaintEvent*) override
  {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    QPen pen(QColor(QStringLiteral("#9aa6b2")));
    pen.setWidthF(1.2);
    painter.setPen(pen);
    const int w = width() - 1;
    const int h = height() - 1;
    for (int i = 0; i < 3; ++i)
    {
      const int offset = i * 4;
      painter.drawLine(w - 2 - offset, h, w, h - 2 - offset);
    }
  }

  void mousePressEvent(QMouseEvent* event) override
  {
    if (event->button() == Qt::LeftButton)
    {
      startGlobal_ = event->globalPos();
      startSize_ = parentWidget() != nullptr ? parentWidget()->size() : QSize();
      dragging_ = true;
      event->accept();
      return;
    }
    QWidget::mousePressEvent(event);
  }

  void mouseMoveEvent(QMouseEvent* event) override
  {
    if (!dragging_ || !(event->buttons() & Qt::LeftButton))
    {
      QWidget::mouseMoveEvent(event);
      return;
    }
    const QPoint delta = event->globalPos() - startGlobal_;
    if (onResize_)
    {
      onResize_(QSize(startSize_.width() + delta.x(), startSize_.height() + delta.y()));
    }
    event->accept();
  }

  void mouseReleaseEvent(QMouseEvent* event) override
  {
    dragging_ = false;
    event->accept();
  }

private:
  std::function<void(const QSize&)> onResize_;
  QPoint startGlobal_;
  QSize startSize_;
  bool dragging_{false};
};

}  // namespace

AntDialog::AntDialog(QWidget* parent)
  : QDialog(parent)
{
  buildUi();
}

AntDialog::~AntDialog()
{
  stopShowAnimation();
  if (host_ != nullptr)
  {
    host_->removeEventFilter(this);
  }
}

void AntDialog::buildUi()
{
  setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
  setAttribute(Qt::WA_TranslucentBackground, true);
  setAttribute(Qt::WA_NoSystemBackground, true);
  setAutoFillBackground(false);
  setModal(true);
  setWindowOpacity(0.0);

  card_ = new QFrame(this);
  card_->setObjectName(QStringLiteral("antDialogCard"));
  card_->setFrameShape(QFrame::NoFrame);
  auto* cardLayout = new QVBoxLayout(card_);
  cardLayout->setContentsMargins(0, 0, 0, 0);
  cardLayout->setSpacing(0);

  header_ = new QWidget(card_);
  header_->setObjectName(QStringLiteral("antDialogHeader"));
  auto* headerLayout = new QHBoxLayout(header_);
  headerLayout->setContentsMargins(24, 20, 24, 0);
  headerLayout->setSpacing(12);

  auto* titleColumn = new QVBoxLayout();
  titleColumn->setContentsMargins(0, 0, 0, 0);
  titleColumn->setSpacing(2);
  titleLabel_ = new QLabel(header_);
  titleLabel_->setObjectName(QStringLiteral("antDialogTitle"));
  titleLabel_->setTextInteractionFlags(Qt::NoTextInteraction);
  titleLabel_->setWordWrap(true);
  subtitleLabel_ = new QLabel(header_);
  subtitleLabel_->setObjectName(QStringLiteral("antDialogSubtitle"));
  subtitleLabel_->setTextInteractionFlags(Qt::NoTextInteraction);
  subtitleLabel_->setWordWrap(true);
  titleColumn->addWidget(titleLabel_);
  titleColumn->addWidget(subtitleLabel_);
  headerLayout->addLayout(titleColumn, 1);

  closeButton_ = new QPushButton(QStringLiteral("×"), header_);
  closeButton_->setObjectName(QStringLiteral("antDialogCloseButton"));
  closeButton_->setFixedSize(28, 28);
  closeButton_->setCursor(Qt::PointingHandCursor);
  closeButton_->setToolTip(QStringLiteral("关闭"));
  closeButton_->setFocusPolicy(Qt::NoFocus);
  headerLayout->addWidget(closeButton_, 0, Qt::AlignTop);
  cardLayout->addWidget(header_);

  body_ = new QWidget(card_);
  body_->setObjectName(QStringLiteral("antDialogBody"));
  bodyLayout_ = new QVBoxLayout(body_);
  bodyLayout_->setContentsMargins(24, 16, 24, 16);
  bodyLayout_->setSpacing(10);
  cardLayout->addWidget(body_, 1);

  footer_ = new QWidget(card_);
  footer_->setObjectName(QStringLiteral("antDialogFooter"));
  actionLayout_ = new QHBoxLayout(footer_);
  // 右侧留 20px 给右下角握把，避免和底部主按钮重叠。
  actionLayout_->setContentsMargins(24, 0, 20, 20);
  actionLayout_->setSpacing(8);
  cardLayout->addWidget(footer_);
  footer_->hide();

  sizeGrip_ = new DialogSizeGrip(card_, [this](const QSize& size) { resizeCardTo(size); });
  sizeGrip_->setObjectName(QStringLiteral("antDialogSizeGrip"));
  sizeGrip_->hide();

  applyChromeStyle();
  updateTitleFonts();

  header_->setCursor(Qt::OpenHandCursor);
  titleLabel_->setCursor(Qt::OpenHandCursor);
  subtitleLabel_->setCursor(Qt::OpenHandCursor);
  header_->installEventFilter(this);
  titleLabel_->installEventFilter(this);
  subtitleLabel_->installEventFilter(this);
  card_->installEventFilter(this);

  connect(closeButton_, &QPushButton::clicked, this, &QDialog::reject);
}

void AntDialog::applyChromeStyle()
{
  if (card_ == nullptr)
  {
    return;
  }
  const QString radius = roundedCard_ ? QStringLiteral("12px") : QStringLiteral("0px");
  card_->setStyleSheet(
      QStringLiteral("QFrame#antDialogCard { background:%1; border:1px solid #e3e8ee;"
                     " border-radius:%2; }")
          .arg(cardBackground_.name(), radius));
  if (header_ != nullptr)
  {
    header_->setStyleSheet(QStringLiteral("background:transparent;"));
  }
  if (body_ != nullptr)
  {
    body_->setStyleSheet(QStringLiteral("background:transparent;"));
  }
  if (footer_ != nullptr)
  {
    footer_->setStyleSheet(QStringLiteral("background:transparent;"));
  }
  if (titleLabel_ != nullptr)
  {
    titleLabel_->setStyleSheet(QStringLiteral("color:#27384a; background:transparent;"));
  }
  if (subtitleLabel_ != nullptr)
  {
    subtitleLabel_->setStyleSheet(QStringLiteral("color:#7a8795; background:transparent;"));
  }
  if (closeButton_ != nullptr)
  {
    closeButton_->setStyleSheet(
        QStringLiteral("QPushButton#antDialogCloseButton { background:transparent;"
                       " border:0; border-radius:6px; color:#7a8795; }"
                       "QPushButton#antDialogCloseButton:hover { background:#eef2f6;"
                       " color:#27384a; }"
                       "QPushButton#antDialogCloseButton:disabled { color:#c6ced8; }"));
  }
}

void AntDialog::updateTitleFonts()
{
  QFont base = QApplication::font();
  if (titleLabel_ != nullptr)
  {
    QFont title = base;
    title.setBold(true);
    const qreal pointSize = title.pointSizeF();
    if (pointSize > 0.0)
    {
      title.setPointSizeF(qMax<qreal>(10.0, pointSize * 1.55));
    }
    else
    {
      title.setPixelSize(22);
    }
    titleLabel_->setFont(title);
  }
  if (subtitleLabel_ != nullptr)
  {
    QFont subtitle = base;
    const qreal pointSize = subtitle.pointSizeF();
    if (pointSize > 0.0)
    {
      subtitle.setPointSizeF(qMax<qreal>(8.0, pointSize * 0.95));
    }
    else
    {
      subtitle.setPixelSize(12);
    }
    subtitleLabel_->setFont(subtitle);
  }
  if (closeButton_ != nullptr)
  {
    QFont closeFont = base;
    const qreal pointSize = closeFont.pointSizeF();
    if (pointSize > 0.0)
    {
      closeFont.setPointSizeF(qMax<qreal>(10.0, pointSize * 1.2));
    }
    closeButton_->setFont(closeFont);
  }
}

void AntDialog::setDialogTitle(const QString& title)
{
  if (titleLabel_ != nullptr)
  {
    titleLabel_->setText(title);
  }
  setWindowTitle(title);
  updateTitleFonts();
}

void AntDialog::setDialogSubtitle(const QString& subtitle)
{
  if (subtitleLabel_ == nullptr)
  {
    return;
  }
  subtitleLabel_->setText(subtitle);
  subtitleLabel_->setVisible(!subtitle.isEmpty());
  updateTitleFonts();
}

void AntDialog::setCardBackground(const QColor& color)
{
  if (color.isValid())
  {
    cardBackground_ = color;
    applyChromeStyle();
  }
}

void AntDialog::setRoundedCard(bool rounded)
{
  if (roundedCard_ == rounded)
  {
    return;
  }
  roundedCard_ = rounded;
  applyChromeStyle();
}

void AntDialog::setCloseButtonVisible(bool visible)
{
  if (closeButton_ != nullptr)
  {
    closeButton_->setVisible(visible);
  }
}

void AntDialog::setCloseButtonEnabled(bool enabled)
{
  closeButtonEnabled_ = enabled;
  if (closeButton_ != nullptr)
  {
    closeButton_->setEnabled(enabled);
  }
}

void AntDialog::setCardSize(const QSize& size)
{
  preferredCardSize_ = size;
  if (!isVisible())
  {
    return;
  }
  updateOverlayGeometry();
  positionCard();
}

void AntDialog::setMinimumCardSize(const QSize& size)
{
  minimumCardSize_ = size;
  if (isVisible())
  {
    updateOverlayGeometry();
    positionCard();
  }
}

void AntDialog::setMaximumCardSize(const QSize& size)
{
  maximumCardSize_ = size;
  if (isVisible())
  {
    updateOverlayGeometry();
    positionCard();
  }
}

void AntDialog::setResizable(bool resizable)
{
  resizable_ = resizable;
  updateGripPosition();
}

void AntDialog::setOverlayEnabled(bool enabled)
{
  overlayEnabled_ = enabled;
  if (isVisible())
  {
    updateHost();
    updateOverlayGeometry();
    positionCard();
  }
}

void AntDialog::setCloseOnMaskClick(bool enabled)
{
  closeOnMaskClick_ = enabled;
}

void AntDialog::setAnimationEnabled(bool enabled)
{
  animationEnabled_ = enabled;
  if (!enabled)
  {
    const bool wasAnimating = showAnim_ != nullptr;
    stopShowAnimation();
    if (wasAnimating && card_ != nullptr && finalCardRect_.isValid())
    {
      card_->setGeometry(finalCardRect_);
    }
    setWindowOpacity(1.0);
  }
}

QWidget* AntDialog::bodyWidget() const
{
  return body_;
}

QWidget* AntDialog::footerWidget() const
{
  return footer_;
}

QVBoxLayout* AntDialog::contentLayout() const
{
  return bodyLayout_;
}

QHBoxLayout* AntDialog::actionLayout() const
{
  return actionLayout_;
}

QPushButton* AntDialog::addActionButton(const QString& text, const QString& objectName,
                                        ActionRole role)
{
  auto* button = new QPushButton(text, footer_);
  button->setObjectName(objectName);
  button->setCursor(Qt::PointingHandCursor);
  button->setMinimumHeight(32);
  QFont font = QApplication::font();
  font.setBold(role == ActionRole::Primary);
  button->setFont(font);
  button->setStyleSheet(QString::fromLatin1(
      role == ActionRole::Primary ? kPrimaryButtonStyle : kSecondaryButtonStyle));
  if (actionLayout_ != nullptr)
  {
    actionLayout_->addWidget(button);
  }
  updateFooterVisibility();
  return button;
}

void AntDialog::addFooterButton(QWidget* button)
{
  if (button == nullptr || footer_ == nullptr || actionLayout_ == nullptr)
  {
    return;
  }
  if (button->parentWidget() != footer_)
  {
    button->setParent(footer_);
  }
  actionLayout_->addWidget(button);
  updateFooterVisibility();
}

void AntDialog::updateFooterVisibility()
{
  if (footer_ == nullptr)
  {
    return;
  }
  const bool hasAction = actionLayout_ != nullptr && actionLayout_->count() > 0;
  footer_->setVisible(hasAction);
  if (hasAction && isVisible())
  {
    positionCard();
  }
}

bool AntDialog::overlayMode() const
{
  return overlayEnabled_ && host_ != nullptr;
}

bool AntDialog::isOverlayMode() const
{
  return overlayMode();
}

QWidget* AntDialog::hostWindow() const
{
  QWidget* parent = parentWidget();
  return parent != nullptr ? parent->window() : nullptr;
}

void AntDialog::updateHost()
{
  QWidget* newHost = hostWindow();
  if (newHost == host_)
  {
    return;
  }
  if (host_ != nullptr)
  {
    host_->removeEventFilter(this);
  }
  host_ = newHost;
  if (host_ != nullptr)
  {
    host_->installEventFilter(this);
  }
}

QSize AntDialog::availableArea() const
{
  if (overlayMode() && width() > 0 && height() > 0)
  {
    return QSize(qMax(kMinCardWidth, width() - 2 * kOverlayMargin),
                 qMax(kMinCardHeight, height() - 2 * kOverlayMargin));
  }
  if (host_ != nullptr && host_->width() > 0 && host_->height() > 0)
  {
    return QSize(qMax(kMinCardWidth, host_->width() - 2 * kOverlayMargin),
                 qMax(kMinCardHeight, host_->height() - 2 * kOverlayMargin));
  }
  if (QScreen* screen = screenForWidget(host_.data() != nullptr ? host_.data() : this))
  {
    const QRect available = screen->availableGeometry();
    return QSize(qMax(kMinCardWidth, available.width() - 48),
                 qMax(kMinCardHeight, available.height() - 48));
  }
  return QSize(1280, 800);
}

QSize AntDialog::resolveCardSize() const
{
  QSize size = preferredCardSize_.isValid() ? preferredCardSize_ : QSize();
  if (!size.isValid() || size.isEmpty())
  {
    if (card_ != nullptr)
    {
      size = card_->sizeHint();
    }
  }
  if (!size.isValid() || size.isEmpty())
  {
    size = QSize(640, 480);
  }
  if (minimumCardSize_.width() > 0)
  {
    size.setWidth(qMax(size.width(), minimumCardSize_.width()));
  }
  if (minimumCardSize_.height() > 0)
  {
    size.setHeight(qMax(size.height(), minimumCardSize_.height()));
  }
  if (maximumCardSize_.width() > 0)
  {
    size.setWidth(qMin(size.width(), maximumCardSize_.width()));
  }
  if (maximumCardSize_.height() > 0)
  {
    size.setHeight(qMin(size.height(), maximumCardSize_.height()));
  }
  const QSize available = availableArea();
  if (available.width() > 0)
  {
    size.setWidth(qMin(size.width(), available.width()));
  }
  if (available.height() > 0)
  {
    size.setHeight(qMin(size.height(), available.height()));
  }
  size.setWidth(qMax(size.width(), kMinCardWidth));
  size.setHeight(qMax(size.height(), kMinCardHeight));
  return size;
}

QSize AntDialog::clampCardSize(const QSize& size) const
{
  QSize result = size;
  if (minimumCardSize_.width() > 0)
  {
    result.setWidth(qMax(result.width(), minimumCardSize_.width()));
  }
  if (minimumCardSize_.height() > 0)
  {
    result.setHeight(qMax(result.height(), minimumCardSize_.height()));
  }
  if (maximumCardSize_.width() > 0)
  {
    result.setWidth(qMin(result.width(), maximumCardSize_.width()));
  }
  if (maximumCardSize_.height() > 0)
  {
    result.setHeight(qMin(result.height(), maximumCardSize_.height()));
  }
  const QSize available = availableArea();
  if (available.width() > 0)
  {
    result.setWidth(qMin(result.width(), available.width()));
  }
  if (available.height() > 0)
  {
    result.setHeight(qMin(result.height(), available.height()));
  }
  result.setWidth(qMax(result.width(), kMinCardWidth));
  result.setHeight(qMax(result.height(), kMinCardHeight));
  return result;
}

void AntDialog::updateOverlayGeometry()
{
  if (updatingGeometry_)
  {
    return;
  }
  updatingGeometry_ = true;

  if (overlayMode() && host_ != nullptr)
  {
    const QRect hostRect(host_->mapToGlobal(QPoint(0, 0)), host_->size());
    if (geometry() != hostRect)
    {
      setGeometry(hostRect);
    }
  }
  else
  {
    const QSize cardSize = resolveCardSize();
    if (size() != cardSize)
    {
      resize(cardSize);
    }
    QPoint center;
    QScreen* targetScreen = screenForWidget(host_.data() != nullptr ? host_.data() : this);
    if (host_ != nullptr)
    {
      center = host_->mapToGlobal(host_->rect().center());
    }
    else if (targetScreen != nullptr)
    {
      center = targetScreen->availableGeometry().center();
    }
    QRect target(QPoint(0, 0), size());
    target.moveCenter(center);
    if (targetScreen != nullptr)
    {
      const QRect available = targetScreen->availableGeometry();
      const int maxLeft = qMax(available.left(), available.right() - target.width() + 1);
      const int maxTop = qMax(available.top(), available.bottom() - target.height() + 1);
      target.moveLeft(qBound(available.left(), target.left(), maxLeft));
      target.moveTop(qBound(available.top(), target.top(), maxTop));
    }
    move(target.topLeft());
  }

  updatingGeometry_ = false;
}

void AntDialog::positionCard()
{
  if (card_ == nullptr)
  {
    return;
  }

  QRect target;
  if (overlayMode())
  {
    const QSize cardSize = resolveCardSize();
    target = QRect(QPoint(0, 0), cardSize);
    target.moveCenter(rect().center());
    const int maxLeft = qMax(kOverlayMargin, width() - kOverlayMargin - target.width());
    const int maxTop = qMax(kOverlayMargin, height() - kOverlayMargin - target.height());
    target.moveLeft(qBound(kOverlayMargin, target.left(), maxLeft));
    target.moveTop(qBound(kOverlayMargin, target.top(), maxTop));
  }
  else
  {
    target = rect();
  }

  if (card_->geometry() != target)
  {
    card_->setGeometry(target);
  }
  finalCardRect_ = target;
  updateGripPosition();
}

void AntDialog::resizeCardTo(const QSize& size)
{
  if (card_ == nullptr)
  {
    return;
  }
  const QSize targetSize = clampCardSize(size);
  preferredCardSize_ = targetSize;
  if (overlayMode())
  {
    QRect target = card_->geometry();
    target.setSize(targetSize);
    const int maxLeft = qMax(kOverlayMargin, width() - kOverlayMargin - target.width());
    const int maxTop = qMax(kOverlayMargin, height() - kOverlayMargin - target.height());
    target.moveLeft(qBound(kOverlayMargin, target.left(), maxLeft));
    target.moveTop(qBound(kOverlayMargin, target.top(), maxTop));
    card_->setGeometry(target);
  }
  else
  {
    resize(targetSize);
    positionCard();
  }
  finalCardRect_ = card_->geometry();
  updateGripPosition();
}

void AntDialog::updateGripPosition()
{
  if (sizeGrip_ == nullptr || card_ == nullptr)
  {
    return;
  }
  if (!resizable_)
  {
    sizeGrip_->hide();
    return;
  }
  sizeGrip_->show();
  sizeGrip_->raise();
  const int gripSize = 14;
  sizeGrip_->setGeometry(qMax(0, card_->width() - gripSize - 4),
                         qMax(0, card_->height() - gripSize - 4), gripSize, gripSize);
}

void AntDialog::startShowAnimation()
{
  if (card_ == nullptr)
  {
    return;
  }
  stopShowAnimation();
  setWindowOpacity(0.0);

  const QRect finalRect = card_->geometry();
  QRect startRect = finalRect;
  const int deltaW = qMax(1, finalRect.width() * 6 / 100);
  const int deltaH = qMax(1, finalRect.height() * 6 / 100);
  startRect.adjust(deltaW, deltaH, -deltaW, -deltaH);
  card_->setGeometry(startRect);

  auto* group = new QParallelAnimationGroup(this);
  auto* opacity = new QPropertyAnimation(this, "windowOpacity", group);
  opacity->setDuration(kShowAnimationMs);
  opacity->setStartValue(0.0);
  opacity->setEndValue(1.0);
  opacity->setEasingCurve(QEasingCurve::OutCubic);
  auto* geometry = new QPropertyAnimation(card_, "geometry", group);
  geometry->setDuration(kShowAnimationMs);
  geometry->setStartValue(startRect);
  geometry->setEndValue(finalRect);
  geometry->setEasingCurve(QEasingCurve::OutCubic);
  group->addAnimation(opacity);
  group->addAnimation(geometry);

  connect(group, &QParallelAnimationGroup::finished, this, [this, finalRect]() {
    if (card_ != nullptr)
    {
      card_->setGeometry(finalRect);
    }
    setWindowOpacity(1.0);
  });

  showAnim_ = group;
  group->start(QAbstractAnimation::DeleteWhenStopped);
}

void AntDialog::stopShowAnimation()
{
  if (showAnim_ != nullptr)
  {
    showAnim_->stop();
    showAnim_ = nullptr;
  }
}

void AntDialog::showEvent(QShowEvent* event)
{
  QDialog::showEvent(event);
  updateHost();
  updateOverlayGeometry();
  positionCard();
  if (overlayMode() && animationEnabled_)
  {
    startShowAnimation();
  }
  else
  {
    stopShowAnimation();
    setWindowOpacity(1.0);
  }
}

void AntDialog::hideEvent(QHideEvent* event)
{
  stopShowAnimation();
  QDialog::hideEvent(event);
  // 下一次 showEvent 从透明开始做淡入；card 模式下 showEvent 会直接恢复 1.0。
  setWindowOpacity(0.0);
}

void AntDialog::resizeEvent(QResizeEvent* event)
{
  QDialog::resizeEvent(event);
  if (updatingGeometry_)
  {
    return;
  }
  if (overlayMode())
  {
    positionCard();
  }
  else if (card_ != nullptr)
  {
    card_->setGeometry(rect());
    finalCardRect_ = rect();
    updateGripPosition();
  }
}

void AntDialog::mousePressEvent(QMouseEvent* event)
{
  if (overlayMode() && closeOnMaskClick_ && card_ != nullptr &&
      !card_->geometry().contains(event->pos()))
  {
    event->accept();
    reject();
    return;
  }
  QDialog::mousePressEvent(event);
}

void AntDialog::paintEvent(QPaintEvent* event)
{
  Q_UNUSED(event);
  if (!overlayMode())
  {
    return;
  }
  QPainter painter(this);
  painter.fillRect(rect(), QColor(0, 0, 0, 115));
}

bool AntDialog::eventFilter(QObject* watched, QEvent* event)
{
  if (watched == host_)
  {
    if (event != nullptr && isVisible() &&
        (event->type() == QEvent::Resize || event->type() == QEvent::Move ||
         event->type() == QEvent::Show))
    {
      stopShowAnimation();
      setWindowOpacity(1.0);
      updateOverlayGeometry();
      positionCard();
    }
    return false;
  }

  if (watched == card_ && event != nullptr && event->type() == QEvent::Resize)
  {
    updateGripPosition();
    return false;
  }

  if (watched == header_ || watched == titleLabel_ || watched == subtitleLabel_)
  {
    if (event == nullptr)
    {
      return false;
    }
    switch (event->type())
    {
      case QEvent::MouseButtonPress: {
        auto* mouse = static_cast<QMouseEvent*>(event);
        if (mouse->button() == Qt::LeftButton)
        {
          draggingHeader_ = true;
          headerDragOffset_ =
              mouse->globalPos() -
              (overlayMode() && card_ != nullptr ? card_->mapToGlobal(QPoint(0, 0))
                                                 : frameGeometry().topLeft());
          if (header_ != nullptr)
          {
            header_->setCursor(Qt::ClosedHandCursor);
          }
          mouse->accept();
          return true;
        }
        break;
      }
      case QEvent::MouseMove: {
        auto* mouse = static_cast<QMouseEvent*>(event);
        if (draggingHeader_ && (mouse->buttons() & Qt::LeftButton))
        {
          if (overlayMode() && card_ != nullptr)
          {
            const QPoint wantedGlobal = mouse->globalPos() - headerDragOffset_;
            QPoint topLeft = mapFromGlobal(wantedGlobal);
            const int maxLeft = qMax(kOverlayMargin, width() - kOverlayMargin - card_->width());
            const int maxTop = qMax(kOverlayMargin, height() - kOverlayMargin - card_->height());
            topLeft.setX(qBound(kOverlayMargin, topLeft.x(), maxLeft));
            topLeft.setY(qBound(kOverlayMargin, topLeft.y(), maxTop));
            card_->move(topLeft);
          }
          else
          {
            move(mouse->globalPos() - headerDragOffset_);
          }
          mouse->accept();
          return true;
        }
        break;
      }
      case QEvent::MouseButtonRelease: {
        if (draggingHeader_)
        {
          draggingHeader_ = false;
          if (header_ != nullptr)
          {
            header_->setCursor(Qt::OpenHandCursor);
          }
          event->accept();
          return true;
        }
        break;
      }
      default:
        break;
    }
  }

  return QDialog::eventFilter(watched, event);
}

}  // namespace ui
}  // namespace ant_ui

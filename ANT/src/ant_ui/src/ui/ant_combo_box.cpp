/**
 * @file ant_combo_box.cpp
 * @brief AntComboBox 的实现：QComboBox 字段自绘 + 内置 Qt::Popup 弹层。
 */
#include "ant_ui/ui/ant_combo_box.h"

#include "ant_ui/ui/ant_style.h"

#include <QAbstractItemView>
#include <QEvent>
#include <QFontMetrics>
#include <QFrame>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QListView>
#include <QMouseEvent>
#include <QPainter>
#include <QPen>
#include <QPolygonF>
#include <QPropertyAnimation>
#include <QScreen>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

namespace ant_ui
{
namespace ui
{
namespace
{

/** @brief 字段与弹层之间的间距。 */
constexpr int kPopupGap = 4;
/** @brief 字段文字左内边距。 */
constexpr int kFieldTextLeft = 10;
/** @brief 字段右侧给箭头预留的宽度。 */
constexpr int kFieldArrowReserve = 30;
/** @brief 弹层选项文字左右内边距。 */
constexpr int kItemTextPadding = 12;
/** @brief 弹层淡入时长。 */
constexpr int kPopupFadeDurationMs = 120;

/** @brief 选项行高：默认 36px，字体调大时按行高增高。 */
int comboItemHeight(const QFont& font)
{
  return qMax(antstyle::kComboItemHeight, QFontMetrics(font).height() + 14);
}

/**
 * @brief 弹层选项绘制：圆角悬停/选中底、左对齐单行文本。
 *
 * 参考实现的单选列表是居中文本；本仓表单下拉统一左对齐，和字段文本保持一致。
 */
class ComboItemDelegate : public QStyledItemDelegate
{
public:
  explicit ComboItemDelegate(QObject* parent = nullptr)
    : QStyledItemDelegate(parent)
  {
  }

  QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
  {
    const QSize base = QStyledItemDelegate::sizeHint(option, index);
    return QSize(base.width(), comboItemHeight(option.font));
  }

  void paint(QPainter* painter, const QStyleOptionViewItem& option,
             const QModelIndex& index) const override
  {
    if (painter == nullptr)
    {
      return;
    }

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    const bool selected = (option.state & QStyle::State_Selected) != 0;
    const bool hovered = (option.state & QStyle::State_MouseOver) != 0;
    const bool enabled = (option.state & QStyle::State_Enabled) != 0;

    const QRectF itemRect = QRectF(option.rect).adjusted(4.0, 2.0, -4.0, -2.0);
    if (selected || hovered)
    {
      const QColor fill = selected ? antstyle::primarySoftColor()
                                   : antstyle::popupItemHoverColor();
      painter->setPen(Qt::NoPen);
      painter->setBrush(fill);
      painter->drawRoundedRect(itemRect, antstyle::kRadius, antstyle::kRadius);
    }

    QFont itemFont = option.font;
    itemFont.setBold(selected);
    painter->setFont(itemFont);
    painter->setPen(enabled ? antstyle::textColor() : antstyle::disabledTextColor());

    const QString text = index.data(Qt::DisplayRole).toString();
    const QRect textRect = option.rect.adjusted(kItemTextPadding, 0, -kItemTextPadding, 0);
    const QString elided = QFontMetrics(itemFont).elidedText(text, Qt::ElideRight,
                                                             textRect.width());
    painter->drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft, elided);

    painter->restore();
  }
};

}  // namespace

/**
 * @brief AntComboBox 的弹层：透明 Qt::Popup 窗口内放 QListView。
 *
 * 不继承 QObject 信号：点击/键盘直接回调 AntComboBox 的私有方法。定义为私有嵌套类，
 * 由 AntComboBox 持有并随父控件销毁。
 */
class AntComboBox::Popup : public QFrame
{
public:
  explicit Popup(AntComboBox* combo)
    : QFrame(combo)
    , combo_(combo)
  {
    setObjectName(QStringLiteral("antComboBoxPopup"));
    setWindowFlags(Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAutoFillBackground(false);
    setFrameShape(QFrame::NoFrame);

    list_ = new QListView(this);
    list_->setObjectName(QStringLiteral("antComboBoxPopupList"));
    list_->setFrameShape(QFrame::NoFrame);
    list_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    list_->setSelectionMode(QAbstractItemView::SingleSelection);
    list_->setSelectionBehavior(QAbstractItemView::SelectRows);
    list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list_->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    list_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list_->setMouseTracking(true);
    list_->setUniformItemSizes(true);
    list_->setItemDelegate(new ComboItemDelegate(list_));
    list_->viewport()->setAutoFillBackground(false);
    list_->setStyleSheet(QStringLiteral(
        "QListView#antComboBoxPopupList { background: transparent; border: 0px;"
        " outline: 0px; }"
        "QListView#antComboBoxPopupList::item { background: transparent; border: 0px; }"
        "QScrollBar:vertical { background: transparent; width: 8px;"
        " margin: 2px 1px 2px 0px; }"
        "QScrollBar::handle:vertical { background: #d9d9d9; min-height: 24px;"
        " border-radius: 3px; }"
        "QScrollBar::handle:vertical:hover { background: #bfbfbf; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0px; }"
        "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {"
        " background: transparent; }"));

    auto* layout = new QVBoxLayout(this);
    const int margin = antstyle::kComboPopupShadow + antstyle::kComboPopupPadding;
    layout->setContentsMargins(margin, margin, margin, margin);
    layout->setSpacing(0);
    layout->addWidget(list_);

    setFocusProxy(list_);
    list_->installEventFilter(this);

    connect(list_, &QListView::clicked, this, [this](const QModelIndex& index) {
      if (index.isValid())
      {
        combo_->commitPopupRow(index.row());
      }
    });

    fade_ = new QPropertyAnimation(this, "windowOpacity", this);
    fade_->setDuration(kPopupFadeDurationMs);
    fade_->setStartValue(0.0);
    fade_->setEndValue(1.0);
    fade_->setEasingCurve(QEasingCurve::OutCubic);
  }

  /** @brief 父控件析构前断开回调，避免 hideEvent 访问已销毁的 QComboBox。 */
  void detachFromCombo() { combo_ = nullptr; }

  /** @brief 刷新模型、定位并显示弹层；无数据/控件无效时返回 false。 */
  bool showForCombo()
  {
    if (combo_ == nullptr || combo_->model() == nullptr || combo_->count() <= 0)
    {
      return false;
    }

    list_->setFont(combo_->font());
    list_->setModel(combo_->model());
    list_->setRootIndex(combo_->rootModelIndex());

    const int count = combo_->count();
    const int rowHeight = comboItemHeight(combo_->font());
    const int maxRowsByHeight = qMax(1, antstyle::kComboPopupMaxHeight / rowHeight);
    const int maxRows = qMax(1, qMin(combo_->maxVisibleItems(), maxRowsByHeight));
    const int visibleRows = qMin(count, maxRows);
    const int padding = antstyle::kComboPopupPadding;
    const int shadow = antstyle::kComboPopupShadow;

    int cardWidth = qMax(combo_->width(), 120);
    int cardHeight = visibleRows * rowHeight + 2 * padding;

    const QPoint comboGlobal = combo_->mapToGlobal(QPoint(0, 0));
    QScreen* screen = QGuiApplication::screenAt(
        comboGlobal + QPoint(combo_->width() / 2, combo_->height() / 2));
    if (screen == nullptr)
    {
      screen = QGuiApplication::primaryScreen();
    }
    const QRect available = screen != nullptr
                                ? screen->availableGeometry()
                                : QRect(comboGlobal, QSize(1280, 720));

    cardWidth = qMin(cardWidth, qMax(80, available.width() - 2 * shadow));

    const int belowTop = comboGlobal.y() + combo_->height() + kPopupGap;
    const int aboveBottom = comboGlobal.y() - kPopupGap;
    const int belowSpace = available.bottom() + 1 - belowTop;
    const int aboveSpace = aboveBottom - available.top();

    int cardTop = belowTop;
    if (cardHeight > belowSpace && cardHeight > aboveSpace)
    {
      if (belowSpace >= aboveSpace)
      {
        cardHeight = qMax(rowHeight + 2 * padding, belowSpace);
        cardTop = belowTop;
      }
      else
      {
        cardHeight = qMax(rowHeight + 2 * padding, aboveSpace);
        cardTop = aboveBottom - cardHeight;
      }
    }
    else if (cardHeight > belowSpace)
    {
      cardTop = aboveBottom - cardHeight;
    }

    cardHeight = qMax(1, qMin(cardHeight, available.height()));
    cardTop = qBound(available.top(), cardTop,
                     qMax(available.top(), available.bottom() + 1 - cardHeight));

    int cardX = comboGlobal.x();
    cardX = qBound(available.left(), cardX,
                   qMax(available.left(), available.right() + 1 - cardWidth));

    const int listHeight = qMax(1, cardHeight - 2 * padding);
    list_->setFixedHeight(listHeight);
    setGeometry(cardX - shadow, cardTop - shadow, cardWidth + 2 * shadow,
                cardHeight + 2 * shadow);

    const QModelIndex current =
        combo_->model()->index(combo_->currentIndex(), combo_->modelColumn(),
                               combo_->rootModelIndex());
    list_->setCurrentIndex(current);
    if (current.isValid())
    {
      list_->scrollTo(current, QAbstractItemView::EnsureVisible);
    }

    fade_->stop();
    setWindowOpacity(0.0);
    show();
    raise();
    list_->setFocus(Qt::PopupFocusReason);
    fade_->start();
    return true;
  }

  /** @brief 立即收起（不播放淡出）。 */
  void hideNow()
  {
    fade_->stop();
    setWindowOpacity(1.0);
    hide();
  }

protected:
  void paintEvent(QPaintEvent*) override
  {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const qreal shadow = antstyle::kComboPopupShadow;
    const qreal radius = antstyle::kRadius;
    const QRectF card =
        QRectF(rect()).adjusted(shadow + 0.5, shadow + 0.5, -shadow - 0.5, -shadow - 0.5);

    // 多层圆角描边模拟柔和阴影；最外圈最淡，最内圈最深。
    const QColor shadowBase = antstyle::popupShadowColor();
    for (int i = antstyle::kComboPopupShadow; i >= 1; --i)
    {
      QColor color = shadowBase;
      color.setAlpha(qMax(1, shadowBase.alpha() * (antstyle::kComboPopupShadow - i + 1) /
                                antstyle::kComboPopupShadow));
      painter.setPen(QPen(color, 1.0));
      painter.setBrush(Qt::NoBrush);
      painter.drawRoundedRect(card.adjusted(-i, -i, i, i), radius + i, radius + i);
    }

    painter.setPen(QPen(antstyle::borderColor(), 1.0));
    painter.setBrush(antstyle::surfaceColor());
    painter.drawRoundedRect(card, radius, radius);
  }

  void hideEvent(QHideEvent* event) override
  {
    if (combo_ != nullptr)
    {
      combo_->notifyPopupHidden();
    }
    fade_->stop();
    setWindowOpacity(1.0);
    QFrame::hideEvent(event);
  }

  bool eventFilter(QObject* watched, QEvent* event) override
  {
    if (watched == list_ && event->type() == QEvent::KeyPress)
    {
      auto* key = static_cast<QKeyEvent*>(event);
      switch (key->key())
      {
        case Qt::Key_Return:
        case Qt::Key_Enter:
          activateCurrent();
          return true;
        case Qt::Key_Escape:
          combo_->hidePopup();
          combo_->setFocus(Qt::PopupFocusReason);
          return true;
        case Qt::Key_Tab:
          combo_->hidePopup();
          combo_->moveFocusOutOfPopup(true);
          return true;
        case Qt::Key_Backtab:
          combo_->hidePopup();
          combo_->moveFocusOutOfPopup(false);
          return true;
        case Qt::Key_F4:
          combo_->hidePopup();
          combo_->setFocus(Qt::PopupFocusReason);
          return true;
        case Qt::Key_Down:
          if ((key->modifiers() & Qt::AltModifier) != 0)
          {
            combo_->hidePopup();
            combo_->setFocus(Qt::PopupFocusReason);
            return true;
          }
          break;
        default:
          break;
      }
    }
    return QFrame::eventFilter(watched, event);
  }

private:
  void activateCurrent()
  {
    const QModelIndex current = list_->currentIndex();
    if (current.isValid())
    {
      combo_->commitPopupRow(current.row());
    }
  }

  AntComboBox* combo_{nullptr};
  QListView* list_{nullptr};
  QPropertyAnimation* fade_{nullptr};
};

AntComboBox::AntComboBox(QWidget* parent)
  : QComboBox(parent)
{
  setMinimumHeight(antstyle::kControlHeight);
  setCursor(Qt::PointingHandCursor);
  setFocusPolicy(Qt::StrongFocus);
  popup_ = new Popup(this);
}

AntComboBox::~AntComboBox()
{
  if (popup_ != nullptr)
  {
    // hideEvent 会回写 popupVisible_；先断开，避免在析构阶段访问半销毁的控件。
    popup_->detachFromCombo();
    popup_->hide();
    popup_ = nullptr;
  }
}

bool AntComboBox::isPopupVisible() const
{
  return popupVisible_ && popup_ != nullptr && popup_->isVisible();
}

void AntComboBox::showPopup()
{
  if (!isEnabled() || !isVisible() || count() <= 0 || popup_ == nullptr)
  {
    return;
  }
  if (popupVisible_)
  {
    return;
  }

  popupVisible_ = popup_->showForCombo();
  update();
}

void AntComboBox::hidePopup()
{
  if (popup_ != nullptr && popup_->isVisible())
  {
    popup_->hideNow();
  }
  popupVisible_ = false;
  QComboBox::hidePopup();
  update();
}

void AntComboBox::commitPopupRow(int row)
{
  if (row < 0 || row >= count())
  {
    return;
  }

  hidePopup();
  setCurrentIndex(row);
  emit activated(row);
  setFocus(Qt::PopupFocusReason);
}

void AntComboBox::notifyPopupHidden()
{
  popupVisible_ = false;
  update();
}

void AntComboBox::moveFocusOutOfPopup(bool forward)
{
  if (!focusNextPrevChild(forward))
  {
    setFocus(Qt::TabFocusReason);
  }
}

void AntComboBox::paintEvent(QPaintEvent*)
{
  QPainter painter(this);
  painter.setRenderHint(QPainter::Antialiasing, true);

  const QRectF field = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
  const qreal radius = antstyle::kRadius;

  QColor border = antstyle::borderColor();
  QColor background = antstyle::surfaceColor();
  QColor text = antstyle::textColor();
  QColor arrow = QColor(138, 138, 138);

  if (!isEnabled())
  {
    border = antstyle::borderColor();
    background = antstyle::disabledSurfaceColor();
    text = antstyle::disabledTextColor();
    arrow = antstyle::disabledTextColor();
  }
  else if (popupVisible_ || hasFocus())
  {
    border = antstyle::primaryColor();
    arrow = antstyle::primaryColor();
  }
  else if (underMouse())
  {
    border = antstyle::primaryHoverColor();
    arrow = antstyle::primaryHoverColor();
  }

  painter.setPen(QPen(border, 1.0));
  painter.setBrush(background);
  painter.drawRoundedRect(field, radius, radius);

  painter.setFont(font());
  painter.setPen(text);
  const QRect textRect = rect().adjusted(kFieldTextLeft, 0, -kFieldArrowReserve, 0);
  const QString elided =
      fontMetrics().elidedText(currentText(), Qt::ElideRight, textRect.width());
  painter.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft, elided);

  const qreal centerX = width() - kFieldTextLeft - 7.0;
  const qreal centerY = height() / 2.0;
  const qreal halfWidth = 4.0;
  const qreal halfHeight = 2.0;
  QPolygonF chevron;
  chevron << QPointF(centerX - halfWidth, centerY - halfHeight)
          << QPointF(centerX, centerY + halfHeight)
          << QPointF(centerX + halfWidth, centerY - halfHeight);
  QPen arrowPen(arrow, 1.3);
  arrowPen.setCapStyle(Qt::RoundCap);
  arrowPen.setJoinStyle(Qt::RoundJoin);
  painter.setPen(arrowPen);
  painter.setBrush(Qt::NoBrush);
  painter.drawPolyline(chevron);
}

void AntComboBox::enterEvent(QEvent* event)
{
  update();
  QComboBox::enterEvent(event);
}

void AntComboBox::leaveEvent(QEvent* event)
{
  update();
  QComboBox::leaveEvent(event);
}

void AntComboBox::mousePressEvent(QMouseEvent* event)
{
  if (event->button() == Qt::LeftButton)
  {
    setFocus(Qt::MouseFocusReason);
    if (popupVisible_)
    {
      hidePopup();
    }
    else
    {
      showPopup();
    }
    event->accept();
    return;
  }
  QComboBox::mousePressEvent(event);
}

void AntComboBox::mouseReleaseEvent(QMouseEvent* event)
{
  // 按下时已经完成展开/收起，不能让基类在部分平台按 release 再次打开原生弹层。
  event->accept();
}

void AntComboBox::focusInEvent(QFocusEvent* event)
{
  QComboBox::focusInEvent(event);
  update();
}

void AntComboBox::focusOutEvent(QFocusEvent* event)
{
  QComboBox::focusOutEvent(event);
  update();
}

}  // namespace ui
}  // namespace ant_ui

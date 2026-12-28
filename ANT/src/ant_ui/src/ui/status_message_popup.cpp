/**
 * @file status_message_popup.cpp
 * @brief 非模态状态消息弹窗的实现（系统窗体样式，不自动消失）。
 */
#include "ant_ui/ui/status_message_popup.h"

#include <QDialogButtonBox>
#include <QEvent>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScreen>
#include <QStyle>
#include <QVBoxLayout>

#include <algorithm>

namespace ant_ui
{
namespace ui
{
namespace
{

constexpr int kScreenMargin = 24;
constexpr int kMinWidth = 360;
constexpr int kMaxWidth = 560;
constexpr int kTextMargin = 24;
constexpr int kIconSize = 48;

}  // namespace

bool isSaveLocationStatusPopupText(const QString& text)
{
  const QString message = text.trimmed();
  static const QStringList prefixes{
      QStringLiteral("已保存："),
      QStringLiteral("已保存到车体 "),
      QStringLiteral("已保存地图压缩包："),
      QStringLiteral("已保存地图压缩包到车体："),
      QStringLiteral("已另存为："),
      QStringLiteral("已另存到车体："),
      QStringLiteral("已写回车体 "),
      QStringLiteral("已另存编辑点云图："),
      QStringLiteral("已导出点云："),
      QStringLiteral("已加载点云文件："),
  };
  for (const QString& prefix : prefixes)
  {
    if (message.startsWith(prefix))
    {
      return true;
    }
  }
  return false;
}

StatusMessagePopup::StatusMessagePopup(QWidget* host) : QDialog(host), host_(host)
{
  setObjectName(QStringLiteral("statusMessagePopup"));
  setWindowTitle(QStringLiteral("状态消息"));
  // 去掉系统 "?" 帮助按钮，保留原生标题栏、图标和关闭按钮。
  setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);
  // 保留旧行为：非模态显示，不抢驾驶键盘焦点；用户必须确认后才关闭。
  setModal(false);
  setWindowModality(Qt::NonModal);
  setAttribute(Qt::WA_ShowWithoutActivating, true);
  setAttribute(Qt::WA_DeleteOnClose, false);
  setFocusPolicy(Qt::NoFocus);
  buildUi();

  if (host_ != nullptr)
  {
    host_->installEventFilter(this);
  }
  connect(this, &QDialog::finished, this, [this](int) { emit dismissed(); });
  hide();
}

StatusMessagePopup::~StatusMessagePopup()
{
  if (host_ != nullptr)
  {
    host_->removeEventFilter(this);
  }
  for (const QPointer<QWidget>& watched : watchedWidgets_)
  {
    if (watched != nullptr)
    {
      watched->removeEventFilter(this);
    }
  }
  watchedWidgets_.clear();
}

void StatusMessagePopup::buildUi()
{
  // 不设自定义样式表：内容、图标、标准按钮完全跟随系统原生样式。
  setWindowIcon(style()->standardIcon(QStyle::SP_MessageBoxInformation));

  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(22, 20, 22, 16);
  root->setSpacing(16);

  auto* messageRow = new QHBoxLayout();
  messageRow->setContentsMargins(0, 0, 0, 0);
  messageRow->setSpacing(14);

  auto* iconLabel = new QLabel(this);
  iconLabel->setObjectName(QStringLiteral("statusMessagePopupIcon"));
  iconLabel->setPixmap(
      style()->standardIcon(QStyle::SP_MessageBoxInformation).pixmap(kIconSize, kIconSize));
  iconLabel->setFixedSize(kIconSize, kIconSize);
  iconLabel->setAlignment(Qt::AlignTop | Qt::AlignHCenter);
  iconLabel->setFocusPolicy(Qt::NoFocus);
  messageRow->addWidget(iconLabel, 0, Qt::AlignTop);

  messageLabel_ = new QLabel(this);
  messageLabel_->setObjectName(QStringLiteral("statusMessagePopupText"));
  messageLabel_->setWordWrap(true);
  messageLabel_->setTextFormat(Qt::PlainText);
  messageLabel_->setTextInteractionFlags(Qt::NoTextInteraction);
  messageLabel_->setFocusPolicy(Qt::NoFocus);
  messageLabel_->setMinimumWidth(220);
  messageLabel_->setMaximumWidth(440);
  messageRow->addWidget(messageLabel_, 1);
  root->addLayout(messageRow);

  auto* buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok, this);
  buttonBox->setObjectName(QStringLiteral("statusMessagePopupButtons"));
  buttonBox->setFocusPolicy(Qt::NoFocus);
  confirmButton_ = buttonBox->button(QDialogButtonBox::Ok);
  if (confirmButton_ != nullptr)
  {
    confirmButton_->setObjectName(QStringLiteral("statusMessagePopupConfirm"));
    confirmButton_->setText(QStringLiteral("确定"));
    confirmButton_->setFocusPolicy(Qt::NoFocus);
  }
  connect(buttonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
  root->addWidget(buttonBox, 0, Qt::AlignRight);
}

void StatusMessagePopup::showMessage(const QString& text)
{
  if (messageLabel_ == nullptr)
  {
    return;
  }
  if (text.trimmed().isEmpty())
  {
    hide();
    return;
  }

  messageLabel_->setText(text);
  // 弹窗最多跟随画布可用宽度，窄画布时自动变窄并让正文换行。
  const QRect canvas = effectiveCanvasRect();
  const int canvasWidth =
      canvas.isValid() ? canvas.width() : (host_ != nullptr ? host_->width() : kMaxWidth);
  const int dialogWidth =
      std::clamp(canvasWidth - 2 * kScreenMargin, kMinWidth, kMaxWidth);
  if (layout() != nullptr)
  {
    layout()->activate();
  }
  adjustSize();
  const int desiredWidth = std::max(dialogWidth, sizeHint().width());
  setFixedWidth(std::min(kMaxWidth, desiredWidth));
  adjustSize();
  show();
  raise();
  reposition();
}

QString StatusMessagePopup::messageText() const
{
  return messageLabel_ != nullptr ? messageLabel_->text() : QString();
}

void StatusMessagePopup::setAnchorWidget(QWidget* anchor)
{
  if (anchor_.data() == anchor)
  {
    return;
  }

  for (const QPointer<QWidget>& watched : watchedWidgets_)
  {
    if (watched != nullptr)
    {
      watched->removeEventFilter(this);
    }
  }
  watchedWidgets_.clear();
  anchor_ = anchor;

  QWidget* host = host_.data();
  if (anchor != nullptr && host != nullptr && anchor != host && host->isAncestorOf(anchor))
  {
    // 画布可能被 splitter / 布局容器移动或缩放，父链一起监听才能跟上几何变化。
    for (QWidget* widget = anchor; widget != nullptr && widget != host;
         widget = widget->parentWidget())
    {
      widget->installEventFilter(this);
      watchedWidgets_.append(widget);
    }
  }
  if (isVisible())
  {
    reposition();
  }
}

void StatusMessagePopup::setCenterOffsetY(int pixels)
{
  centerOffsetY_ = pixels;
  if (isVisible())
  {
    reposition();
  }
}

bool StatusMessagePopup::eventFilter(QObject* watched, QEvent* event)
{
  if (event != nullptr && watched != nullptr &&
      (event->type() == QEvent::Resize || event->type() == QEvent::Move ||
       event->type() == QEvent::Show || event->type() == QEvent::Hide))
  {
    bool relevant = watched == host_.data();
    if (!relevant)
    {
      for (const QPointer<QWidget>& widget : watchedWidgets_)
      {
        if (widget != nullptr && widget.data() == watched)
        {
          relevant = true;
          break;
        }
      }
    }
    if (relevant && isVisible())
    {
      reposition();
    }
  }
  return QDialog::eventFilter(watched, event);
}

QRect StatusMessagePopup::effectiveCanvasRect() const
{
  QWidget* host = host_.data();
  if (host == nullptr)
  {
    return QRect();
  }
  QWidget* anchor = anchor_.data();
  if (anchor != nullptr && anchor != host && anchor->isVisible() &&
      host->isAncestorOf(anchor))
  {
    const QRect rect(anchor->mapTo(host, QPoint(0, 0)), anchor->size());
    if (rect.isValid() && !rect.isEmpty())
    {
      return rect;
    }
  }
  // 画布不可用（其他模块页、页面被禁用、Dock 浮出等）：按宿主窗口居中。
  return host->rect();
}

void StatusMessagePopup::reposition()
{
  QWidget* host = host_.data();
  if (host == nullptr || !isVisible())
  {
    return;
  }
  const QRect canvas = effectiveCanvasRect();
  if (canvas.isEmpty())
  {
    return;
  }
  QPoint center = host->mapToGlobal(canvas.center());
  center.ry() += centerOffsetY_;

  const QRect frame = frameGeometry();
  // 顶层窗口的 move() 定位的是不含系统边框的客户区左上角；按边框偏移修正。
  QPoint topLeft = center - QPoint(frame.width() / 2, frame.height() / 2);
  topLeft += geometry().topLeft() - frame.topLeft();
  QScreen* screen = QGuiApplication::screenAt(center);
  if (screen == nullptr)
  {
    screen = QGuiApplication::primaryScreen();
  }
  if (screen != nullptr)
  {
    const QRect available = screen->availableGeometry();
    const int maxX = std::max(available.left() + kScreenMargin,
                              available.right() - frame.width() - kScreenMargin);
    const int maxY = std::max(available.top() + kScreenMargin,
                              available.bottom() - frame.height() - kScreenMargin);
    topLeft.setX(std::clamp(topLeft.x(), available.left() + kScreenMargin, maxX));
    topLeft.setY(std::clamp(topLeft.y(), available.top() + kScreenMargin, maxY));
  }
  move(topLeft);
  raise();
}

}  // namespace ui
}  // namespace ant_ui

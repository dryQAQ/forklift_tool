#include "ant_ui/platform/window_embedder.h"

#include "ant_ui/platform/x11_window_finder.h"

#include <QEvent>
#include <QLabel>
#include <QTimer>
#include <QVBoxLayout>
#include <QWindow>

namespace ant_ui
{
namespace launcher
{
namespace
{

/** @brief 外部窗口存活探测间隔；外部进程退出后最迟一个周期内被发现。 */
constexpr int kWatchIntervalMs = 500;

}  // namespace

WindowEmbedder::WindowEmbedder(QWidget* parent)
  : QWidget(parent)
  , layout_(new QVBoxLayout(this))
  , placeholder_(new QLabel(tr("尚未嵌入外部窗口"), this))
  , container_(nullptr)
  , watchTimer_(new QTimer(this))
{
  layout_->setContentsMargins(0, 0, 0, 0);
  layout_->setSpacing(0);
  placeholder_->setAlignment(Qt::AlignCenter);
  placeholder_->setStyleSheet(QStringLiteral("color:#7a8795; background:#f7f9fb;"));
  layout_->addWidget(placeholder_);

  watchTimer_->setInterval(kWatchIntervalMs);
  connect(watchTimer_, &QTimer::timeout, this, [this]() {
    if (windowId_ != 0 && !windowExists(windowId_))
    {
      handleForeignLost();
    }
  });
}

WindowEmbedder::~WindowEmbedder()
{
  detach();
}

void WindowEmbedder::clearPlaceholder()
{
  if (placeholder_ != nullptr)
  {
    layout_->removeWidget(placeholder_);
    placeholder_->deleteLater();
    placeholder_ = nullptr;
  }
}

void WindowEmbedder::showPlaceholder(const QString& text)
{
  if (placeholder_ == nullptr)
  {
    placeholder_ = new QLabel(this);
    placeholder_->setAlignment(Qt::AlignCenter);
    placeholder_->setStyleSheet(QStringLiteral("color:#7a8795; background:#f7f9fb;"));
    layout_->addWidget(placeholder_);
  }
  placeholder_->setText(text);
  placeholder_->show();
}

bool WindowEmbedder::attach(unsigned long windowId, QString* error)
{
  if (windowId == 0)
  {
    if (error != nullptr)
    {
      *error = tr("窗口 ID 无效");
    }
    return false;
  }

  // findWindowsForPids 返回的可能是 WM frame，真正可接管的是内部的 client。
  const unsigned long client = resolveClientWindow(windowId);
  if (client == 0 || !windowExists(client))
  {
    const QString reason = tr("窗口 0x%1 已不存在").arg(windowId, 0, 16);
    if (error != nullptr)
    {
      *error = reason;
    }
    emit embedFailed(reason);
    return false;
  }

  if (embedded() && windowId_ == client)
  {
    return true;
  }

  detach();

  // 记录原始尺寸，供主窗口放大以完整显示工具。
  foreignOriginalSize_ = QSize();
  int originalWidth = 0;
  int originalHeight = 0;
  if (queryWindowSize(client, &originalWidth, &originalHeight) && originalWidth > 0 &&
      originalHeight > 0)
  {
    foreignOriginalSize_ = QSize(originalWidth, originalHeight);
  }

  // 先让窗口管理器释放窗口并去掉装饰，否则接管后仍会带标题栏。
  QString prepareError;
  if (!prepareForeignWindow(client, &prepareError))
  {
    if (error != nullptr)
    {
      *error = prepareError;
    }
    emit embedFailed(prepareError);
    return false;
  }

  QWindow* foreign = QWindow::fromWinId(static_cast<WId>(client));
  if (foreign == nullptr)
  {
    const QString reason = tr("无法接管窗口 0x%1").arg(client, 0, 16);
    if (error != nullptr)
    {
      *error = reason;
    }
    emit embedFailed(reason);
    return false;
  }

  QWidget* container = QWidget::createWindowContainer(foreign, this);
  if (container == nullptr)
  {
    delete foreign;
    const QString reason = tr("创建窗口容器失败");
    if (error != nullptr)
    {
      *error = reason;
    }
    emit embedFailed(reason);
    return false;
  }

  clearPlaceholder();
  container->setObjectName(QStringLiteral("embedContainer"));
  container->setMinimumSize(320, 240);
  container->installEventFilter(this);
  layout_->addWidget(container);
  container_ = container;
  windowId_ = client;

  startWatch();
  syncForeignGeometry();
  return true;
}

void WindowEmbedder::detach()
{
  stopWatch();

  const unsigned long windowId = windowId_;
  windowId_ = 0;

  if (container_ != nullptr)
  {
    container_->removeEventFilter(this);
    layout_->removeWidget(container_);
    container_->setParent(nullptr);
    // 同步销毁：延迟销毁会让 Qt 在随后的布局/绘制中继续操作该容器。
    delete container_;
    container_ = nullptr;
  }

  // 只有窗口仍存活时才恢复装饰，否则每个 X 请求都会是 BadWindow。
  if (windowId != 0 && windowExists(windowId))
  {
    restoreForeignWindow(windowId);
  }

  foreignOriginalSize_ = QSize();
  showPlaceholder(tr("外部窗口已切换为独立窗口"));
}

void WindowEmbedder::handleForeignLost()
{
  stopWatch();

  if (container_ != nullptr)
  {
    container_->removeEventFilter(this);
    layout_->removeWidget(container_);
    container_->setParent(nullptr);
    delete container_;
    container_ = nullptr;
  }

  // 窗口已经不存在，不再对它做任何 X 操作（包括恢复装饰）。
  windowId_ = 0;
  foreignOriginalSize_ = QSize();
  showPlaceholder(tr("外部窗口已关闭"));
  emit foreignWindowClosed();
}

bool WindowEmbedder::eventFilter(QObject* watched, QEvent* event)
{
  if (watched == container_ && event->type() == QEvent::Resize)
  {
    syncForeignGeometry();
  }
  return QWidget::eventFilter(watched, event);
}

void WindowEmbedder::refreshForeignGeometry()
{
  syncForeignGeometry();
}

void WindowEmbedder::startWatch()
{
  if (watchTimer_ != nullptr && !watchTimer_->isActive())
  {
    watchTimer_->start();
  }
}

void WindowEmbedder::stopWatch()
{
  if (watchTimer_ != nullptr)
  {
    watchTimer_->stop();
  }
}

void WindowEmbedder::syncForeignGeometry()
{
  if (container_ == nullptr || windowId_ == 0)
  {
    return;
  }
  const QSize size = container_->size();
  if (size.width() <= 0 || size.height() <= 0)
  {
    return;
  }
  resizeForeignWindow(windowId_, size.width(), size.height());
}

}  // namespace launcher
}  // namespace ant_ui

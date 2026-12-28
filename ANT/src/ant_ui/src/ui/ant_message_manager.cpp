/**
 * @file ant_message_manager.cpp
 * @brief 窗口底部消息条队列的实现。
 */
#include "ant_ui/ui/ant_message_manager.h"

#include <QEasingCurve>
#include <QEvent>
#include <QParallelAnimationGroup>
#include <QPropertyAnimation>
#include <QWidget>

#include <algorithm>
#include <utility>

namespace ant_ui
{
namespace ui
{

AntMessageManager::AntMessageManager(QWidget* target, QWidget* host, QObject* parent)
    : QObject(parent), target_(target), host_(host)
{
  if (target_ != nullptr)
  {
    target_->installEventFilter(this);
  }
  if (host_ != nullptr)
  {
    host_->installEventFilter(this);
  }
}

AntMessageManager::~AntMessageManager()
{
  // 消息是 host 的子控件：主窗口销毁时随 host 一起释放。这里只断开队列，
  // 避免在宿主/target 析构过程中再触发动画或事件过滤。
  messages_.clear();
}

void AntMessageManager::setBottomMarginProvider(BottomMarginProvider provider)
{
  bottomMarginProvider_ = std::move(provider);
  relayout(false);
}

int AntMessageManager::normalizedDuration(int durationMs)
{
  return durationMs > 0 ? durationMs : kDefaultDurationMs;
}

QRect AntMessageManager::targetRectInHost() const
{
  if (target_ == nullptr || host_ == nullptr)
  {
    return QRect();
  }
  const QPoint topLeft = target_->mapTo(host_.data(), QPoint(0, 0));
  return QRect(topLeft, target_->size());
}

void AntMessageManager::showMessage(AntMessage::Type type, const QString& message,
                                    int durationMs)
{
  const QString text = message.simplified();
  if (text.isEmpty() || host_ == nullptr || target_ == nullptr)
  {
    return;
  }

  const int duration = normalizedDuration(durationMs);

  // 相同文案（直接状态提示 + 250ms 日志回显 / 重复操作）只续期，不重复堆叠。
  if (!messages_.isEmpty())
  {
    AntMessage* last = messages_.last().widget;
    if (last != nullptr && last->type() == type && last->text() == text)
    {
      last->startDisplayTimer(duration);
      return;
    }
  }

  // 最多同时 3 条：超过时先摘掉最旧一条，避免遮挡界面。
  while (messages_.size() >= kMaxVisible)
  {
    AntMessage* oldest = messages_.first().widget;
    if (oldest == nullptr)
    {
      messages_.removeFirst();
      continue;
    }
    removeMessage(oldest, false);
  }

  const QRect targetRect = targetRectInHost();
  const int maxWidth = targetRect.isValid() && targetRect.width() > 0
                           ? std::max(160, targetRect.width() - 2 * 16)
                           : 0;
  auto* msg = new AntMessage(host_, type, text, maxWidth);

  connect(msg, &AntMessage::requestExit, this,
          [this](AntMessage* message) { removeMessage(message, true); });

  Entry entry;
  entry.widget = msg;
  messages_.append(entry);

  // 先按最终位置落位（新消息直接贴底，已有消息做补位动画），再淡入。
  relayout(true, msg);

  msg->setCustomOpacity(0.0);
  auto* fade = new QPropertyAnimation(msg, "customOpacity", msg);
  fade->setDuration(280);
  fade->setEasingCurve(QEasingCurve::OutCubic);
  fade->setStartValue(0.0);
  fade->setEndValue(1.0);
  fade->start(QAbstractAnimation::DeleteWhenStopped);
  msg->startDisplayTimer(duration);
}

void AntMessageManager::relayout(bool animate, AntMessage* instant)
{
  // 清掉已被宿主销毁的消息槽。
  for (int i = messages_.size() - 1; i >= 0; --i)
  {
    if (messages_.at(i).widget == nullptr)
    {
      messages_.removeAt(i);
    }
  }

  const QRect rect = targetRectInHost();
  const bool valid = rect.isValid() && rect.width() > 0 && rect.height() > 0 && host_ != nullptr;
  if (!valid)
  {
    for (Entry& entry : messages_)
    {
      if (entry.widget != nullptr)
      {
        entry.widget->hide();
      }
    }
    return;
  }

  // target 可能被拖动分隔条改宽：逐条重新计算省略文本与固定宽度。
  const int maxWidth = std::max(160, rect.width() - 2 * 16);
  int bottom = rect.bottom() - bottomMargin();

  // 从最新一条开始向上排：最新贴底，旧的依次在上。
  for (int i = messages_.size() - 1; i >= 0; --i)
  {
    Entry& entry = messages_[i];
    AntMessage* msg = entry.widget;
    if (msg == nullptr)
    {
      continue;
    }

    msg->setAvailableWidth(maxWidth);
    const int x = rect.x() + (rect.width() - msg->width()) / 2;
    const int y = bottom - msg->height();

    if (y < rect.top())
    {
      // 目标过矮，放不下的消息先隐藏（计时器仍会到点清理）。
      msg->hide();
      bottom = y - kSpacing;
      continue;
    }

    const QPoint target(x, y);
    msg->show();
    if (animate && msg != instant)
    {
      if (!entry.positionAnimation.isNull())
      {
        entry.positionAnimation->stop();
      }
      if (msg->pos() != target)
      {
        auto* anim = new QPropertyAnimation(msg, "pos", msg);
        anim->setDuration(kMoveDurationMs);
        anim->setEasingCurve(QEasingCurve::OutCubic);
        anim->setStartValue(msg->pos());
        anim->setEndValue(target);
        entry.positionAnimation = anim;
        anim->start(QAbstractAnimation::DeleteWhenStopped);
      }
    }
    else
    {
      if (!entry.positionAnimation.isNull())
      {
        entry.positionAnimation->stop();
      }
      entry.positionAnimation.clear();
      msg->move(target);
    }

    bottom = y - kSpacing;
  }

  // 旧消息先 raise、新消息最后 raise：重叠时新消息在上。
  for (Entry& entry : messages_)
  {
    if (entry.widget != nullptr)
    {
      entry.widget->raise();
    }
  }
}

void AntMessageManager::removeMessage(AntMessage* message, bool animate)
{
  int index = -1;
  for (int i = 0; i < messages_.size(); ++i)
  {
    if (messages_.at(i).widget == message)
    {
      index = i;
      break;
    }
  }
  if (index < 0)
  {
    return;
  }

  const Entry entry = messages_.takeAt(index);
  if (entry.positionAnimation != nullptr)
  {
    entry.positionAnimation->stop();
  }

  AntMessage* msg = entry.widget;
  if (msg == nullptr)
  {
    relayout(true);
    return;
  }

  msg->startDisplayTimer(0);

  if (!animate)
  {
    msg->hide();
    msg->deleteLater();
    relayout(true);
    return;
  }

  auto* group = new QParallelAnimationGroup(msg);
  auto* fade = new QPropertyAnimation(msg, "customOpacity", group);
  fade->setDuration(kExitDurationMs);
  fade->setEasingCurve(QEasingCurve::InCubic);
  fade->setStartValue(msg->customOpacity());
  fade->setEndValue(0.0);

  auto* slide = new QPropertyAnimation(msg, "pos", group);
  slide->setDuration(kExitDurationMs);
  slide->setEasingCurve(QEasingCurve::InCubic);
  slide->setStartValue(msg->pos());
  slide->setEndValue(msg->pos() + QPoint(0, 8));

  group->addAnimation(fade);
  group->addAnimation(slide);
  connect(group, &QParallelAnimationGroup::finished, msg, &QObject::deleteLater);
  group->start(QAbstractAnimation::DeleteWhenStopped);

  // 其余消息向下补位。
  relayout(true);
}

void AntMessageManager::clearMessages()
{
  const QList<Entry> entries = messages_;
  messages_.clear();

  for (const Entry& entry : entries)
  {
    if (entry.positionAnimation != nullptr)
    {
      entry.positionAnimation->stop();
    }
    AntMessage* msg = entry.widget;
    if (msg == nullptr)
    {
      continue;
    }
    msg->startDisplayTimer(0);
    msg->hide();
    msg->deleteLater();
  }
}

bool AntMessageManager::eventFilter(QObject* watched, QEvent* event)
{
  if (watched == target_.data())
  {
    switch (event->type())
    {
      case QEvent::Resize:
      case QEvent::Move:
      case QEvent::Show:
        relayout(false);
        break;
      case QEvent::Hide:
        for (Entry& entry : messages_)
        {
          if (entry.widget != nullptr)
          {
            entry.widget->hide();
          }
        }
        break;
      default:
        break;
    }
  }
  else if (watched == host_.data() &&
           (event->type() == QEvent::Resize || event->type() == QEvent::Show ||
            event->type() == QEvent::LayoutRequest))
  {
    // 主窗口锚定时，菜单栏/状态栏/页签布局变化也会触发 LayoutRequest；
    // 重新布局并 raise，保证消息仍在所有模块页之上。
    relayout(false);
  }

  return QObject::eventFilter(watched, event);
}

}  // namespace ui
}  // namespace ant_ui

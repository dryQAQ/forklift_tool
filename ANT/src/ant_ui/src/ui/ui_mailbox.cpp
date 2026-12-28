#include "ant_ui/ui/ui_mailbox.h"

#include <QElapsedTimer>
#include <QMutexLocker>

#include <utility>

namespace ant_ui
{
namespace ui
{

UiMailbox::UiMailbox(Limits limits) : limits_(limits)
{
  if (limits_.maxFrames < 1)
  {
    limits_.maxFrames = 1;
  }
  if (limits_.maxBytes < 1024)
  {
    limits_.maxBytes = 1024;
  }
  if (limits_.maxLatestTopics < 1)
  {
    limits_.maxLatestTopics = 1;
  }
}

UiMailbox::~UiMailbox() = default;

qint64 UiMailbox::removeLatest(const QString& topic)
{
  const auto it = latest_.find(topic);
  if (it == latest_.end())
  {
    return 0;
  }
  const qint64 bytes = it->estimatedBytes();
  latest_.erase(it);
  return bytes;
}

void UiMailbox::trimQueue()
{
  while (!queue_.isEmpty() &&
         (queue_.size() > limits_.maxFrames || bytes_ > limits_.maxBytes))
  {
    const protocol::UiFrame removed = queue_.dequeue();
    bytes_ -= removed.estimatedBytes();
    if (bytes_ < 0)
    {
      bytes_ = 0;
    }
    dropped_.fetch_add(1);
    if (queue_.isEmpty())
    {
      bytes_ = 0;
      break;
    }
  }
}

void UiMailbox::post(const protocol::UiFrame& frame, Policy policy)
{
  QMutexLocker locker(&mutex_);
  posted_.fetch_add(1);

  if (policy == Policy::Latest)
  {
    if (latest_.contains(frame.topic))
    {
      bytes_ -= removeLatest(frame.topic);
    }
    else if (latest_.size() >= limits_.maxLatestTopics)
    {
      const auto first = latest_.begin();
      if (first != latest_.end())
      {
        bytes_ -= first->estimatedBytes();
        latest_.erase(first);
      }
    }
    latest_.insert(frame.topic, frame);
    bytes_ += frame.estimatedBytes();
    if (bytes_ < 0)
    {
      bytes_ = 0;
    }
    return;
  }

  queue_.enqueue(frame);
  bytes_ += frame.estimatedBytes();
  trimQueue();
}

void UiMailbox::drain(QVector<protocol::UiFrame>* frames, int maxFrames, int maxMs)
{
  if (frames == nullptr)
  {
    return;
  }
  frames->clear();

  QMutexLocker locker(&mutex_);

  // Latest 项优先：位姿/状态码每 tick 最多一份。
  for (auto it = latest_.begin(); it != latest_.end();)
  {
    const qint64 bytes = it->estimatedBytes();
    frames->append(it.value());
    bytes_ -= bytes;
    it = latest_.erase(it);
    if (maxFrames > 0 && frames->size() >= maxFrames)
    {
      break;
    }
  }

  QElapsedTimer timer;
  timer.start();
  while (!queue_.isEmpty())
  {
    if (maxFrames > 0 && frames->size() >= maxFrames)
    {
      break;
    }
    if (maxMs > 0 && timer.elapsed() >= maxMs)
    {
      break;
    }
    const protocol::UiFrame frame = queue_.dequeue();
    bytes_ -= frame.estimatedBytes();
    frames->append(frame);
  }
  if (bytes_ < 0)
  {
    bytes_ = 0;
  }
}

void UiMailbox::clear()
{
  QMutexLocker locker(&mutex_);
  latest_.clear();
  queue_.clear();
  bytes_ = 0;
}

int UiMailbox::pendingFrames() const
{
  QMutexLocker locker(&mutex_);
  return latest_.size() + queue_.size();
}

qint64 UiMailbox::pendingBytes() const
{
  QMutexLocker locker(&mutex_);
  return bytes_;
}

}  // namespace ui
}  // namespace ant_ui

#include "ant_ui/protocol/frame_queue.h"

#include <QMutexLocker>

#include <algorithm>
#include <utility>

namespace ant_ui
{
namespace protocol
{

FrameQueue::FrameQueue(Limits limits) : limits_(limits)
{
  if (limits_.maxBytesPerQueue < 1024)
  {
    limits_.maxBytesPerQueue = 1024;
  }
  if (limits_.maxFramesPerQueue < 1)
  {
    limits_.maxFramesPerQueue = 1;
  }
}

FrameQueue::~FrameQueue() = default;

qint64 FrameQueue::frameBytes(const InboundFrame& frame)
{
  return static_cast<qint64>(frame.body.size()) +
         static_cast<qint64>(frame.rawPreview.size()) + 64;
}

bool FrameQueue::pushTo(std::deque<InboundFrame>* queue, qint64* bytes, InboundFrame frame)
{
  const qint64 incoming = frameBytes(frame);
  if (incoming > limits_.maxBytesPerQueue)
  {
    dropped_.fetch_add(1);
    return false;
  }

  while (!queue->empty() &&
         (static_cast<int>(queue->size()) >= limits_.maxFramesPerQueue ||
          *bytes + incoming > limits_.maxBytesPerQueue))
  {
    *bytes -= frameBytes(queue->front());
    queue->pop_front();
    dropped_.fetch_add(1);
  }
  queue->push_back(std::move(frame));
  *bytes += incoming;
  pushed_.fetch_add(1);
  return true;
}

bool FrameQueue::push(InboundFrame frame)
{
  std::function<void()> wake;
  {
    QMutexLocker locker(&mutex_);
    const bool highPriority = frame.channel == 2 || frame.channel == 3;
    const bool accepted =
        highPriority ? pushTo(&high_, &highBytes_, std::move(frame))
                     : pushTo(&normal_, &normalBytes_, std::move(frame));
    if (!accepted)
    {
      return false;
    }
    wake = wake_;
  }
  if (wake)
  {
    wake();
  }
  return true;
}

bool FrameQueue::pop(InboundFrame* frame)
{
  if (frame == nullptr)
  {
    return false;
  }
  QMutexLocker locker(&mutex_);
  if (!high_.empty())
  {
    *frame = std::move(high_.front());
    highBytes_ -= frameBytes(*frame);
    high_.pop_front();
    return true;
  }
  if (!normal_.empty())
  {
    *frame = std::move(normal_.front());
    normalBytes_ -= frameBytes(*frame);
    normal_.pop_front();
    return true;
  }
  return false;
}

bool FrameQueue::empty() const
{
  QMutexLocker locker(&mutex_);
  return high_.empty() && normal_.empty();
}

int FrameQueue::size() const
{
  QMutexLocker locker(&mutex_);
  return static_cast<int>(high_.size() + normal_.size());
}

qint64 FrameQueue::bytes() const
{
  QMutexLocker locker(&mutex_);
  return highBytes_ + normalBytes_;
}

void FrameQueue::clear()
{
  QMutexLocker locker(&mutex_);
  high_.clear();
  normal_.clear();
  highBytes_ = 0;
  normalBytes_ = 0;
}

void FrameQueue::setWakeCallback(std::function<void()> callback)
{
  QMutexLocker locker(&mutex_);
  wake_ = std::move(callback);
}

void FrameQueue::clearWakeCallback()
{
  QMutexLocker locker(&mutex_);
  wake_ = nullptr;
}

qint64 FrameQueue::highBytes() const
{
  QMutexLocker locker(&mutex_);
  return highBytes_;
}

qint64 FrameQueue::normalBytes() const
{
  QMutexLocker locker(&mutex_);
  return normalBytes_;
}

}  // namespace protocol
}  // namespace ant_ui

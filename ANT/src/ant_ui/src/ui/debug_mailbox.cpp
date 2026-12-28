#include "ant_ui/ui/debug_mailbox.h"

#include <QMutexLocker>

namespace ant_ui
{
namespace ui
{

DebugMailbox::DebugMailbox(int maxFrames, qint64 maxBytes)
  : maxFrames_(maxFrames > 0 ? maxFrames : 1)
  , maxBytes_(maxBytes > 1024 ? maxBytes : 1024)
{
}

DebugMailbox::~DebugMailbox() = default;

qint64 DebugMailbox::frameBytes(const debug::DebugFrame& frame)
{
  return static_cast<qint64>(frame.rawPreview.size()) +
         static_cast<qint64>(frame.bodyPreview.size()) +
         static_cast<qint64>(frame.contentCompact.size()) +
         static_cast<qint64>(frame.summary.size()) * 2 +
         static_cast<qint64>(frame.parseError.size()) * 2 + 256;
}

void DebugMailbox::push(debug::DebugFrame frame)
{
  const qint64 incoming = frameBytes(frame);
  if (incoming > maxBytes_)
  {
    dropped_.fetch_add(1);
    return;
  }

  QMutexLocker locker(&mutex_);
  while (!frames_.empty() &&
         (static_cast<int>(frames_.size()) >= maxFrames_ || bytes_ + incoming > maxBytes_))
  {
    bytes_ -= frameBytes(frames_.front());
    frames_.pop_front();
    dropped_.fetch_add(1);
  }
  frames_.push_back(std::move(frame));
  bytes_ += incoming;
  pushed_.fetch_add(1);
}

void DebugMailbox::drain(QVector<debug::DebugFrame>* frames, int maxFrames)
{
  if (frames == nullptr)
  {
    return;
  }
  frames->clear();
  QMutexLocker locker(&mutex_);
  while (!frames_.empty() && (maxFrames <= 0 || frames->size() < maxFrames))
  {
    debug::DebugFrame frame = frames_.front();
    bytes_ -= frameBytes(frame);
    frames_.pop_front();
    frames->append(frame);
  }
  if (bytes_ < 0)
  {
    bytes_ = 0;
  }
}

void DebugMailbox::clear()
{
  QMutexLocker locker(&mutex_);
  frames_.clear();
  bytes_ = 0;
}

int DebugMailbox::pendingFrames() const
{
  QMutexLocker locker(&mutex_);
  return static_cast<int>(frames_.size());
}

qint64 DebugMailbox::pendingBytes() const
{
  QMutexLocker locker(&mutex_);
  return bytes_;
}

}  // namespace ui
}  // namespace ant_ui

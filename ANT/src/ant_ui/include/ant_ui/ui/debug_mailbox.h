/**
 * @file debug_mailbox.h
 * @brief 已解码调试帧的有界队列：IO 线程生产，GUI 批量消费。
 */
#ifndef ANT_UI_UI_DEBUG_MAILBOX_H
#define ANT_UI_UI_DEBUG_MAILBOX_H

#include <QMutex>
#include <QVector>
#include <QtGlobal>

#include <atomic>
#include <deque>

#include "ant_ui/debug/debug_frame_store.h"

namespace ant_ui
{
namespace ui
{

class DebugMailbox
{
public:
  DebugMailbox(int maxFrames = 2000, qint64 maxBytes = 16 * 1024 * 1024);
  ~DebugMailbox();

  DebugMailbox(const DebugMailbox&) = delete;
  DebugMailbox& operator=(const DebugMailbox&) = delete;

  void push(debug::DebugFrame frame);
  void drain(QVector<debug::DebugFrame>* frames, int maxFrames);
  void clear();

  quint64 pushedFrames() const { return pushed_.load(); }
  quint64 droppedFrames() const { return dropped_.load(); }
  int pendingFrames() const;
  qint64 pendingBytes() const;

private:
  static qint64 frameBytes(const debug::DebugFrame& frame);

  mutable QMutex mutex_;
  std::deque<debug::DebugFrame> frames_;
  int maxFrames_;
  qint64 maxBytes_;
  qint64 bytes_{0};
  std::atomic<quint64> pushed_{0};
  std::atomic<quint64> dropped_{0};
};

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_DEBUG_MAILBOX_H

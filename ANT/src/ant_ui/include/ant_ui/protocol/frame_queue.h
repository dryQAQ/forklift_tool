/**
 * @file frame_queue.h
 * @brief 收帧队列：HP-Socket 工作线程与协议解析线程之间的有界缓冲。
 *
 * 设计约束：
 *   - 生产端（HP-Socket 回调线程）永不阻塞；
 *   - 队列有界，满时丢最旧帧并计数，绝不无限增长；
 *   - v2 的 File/Cloud 通道走高优先级，避免实时话题洪水挤掉文件分块；
 *   - 唤醒回调只负责投递一次“去 drain”的事件，不携带业务数据。
 */
#ifndef ANT_UI_PROTOCOL_FRAME_QUEUE_H
#define ANT_UI_PROTOCOL_FRAME_QUEUE_H

#include <QByteArray>
#include <QMutex>
#include <QString>
#include <QtGlobal>

#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>

namespace ant_ui
{
namespace protocol
{

/** @brief 一条已分帧、尚未解析的入站帧。 */
struct InboundFrame
{
  QByteArray body;
  /** raw 的前 64 KiB，供调试台显示整帧；避免每帧复制完整 raw。 */
  QByteArray rawPreview;
  bool rawTruncated{false};
  quint16 reserved{0};
  int frameBytes{0};
  int channel{0};
  int connectionId{-1};
  bool fromClient{false};
  QString peer;
};

/**
 * @brief 有界双队列。
 *
 * 线程安全：push/pop/clear 可在任意线程调用。wake 回调在锁外执行，
 * 回调实现必须短小且线程安全（FrameDispatcher 用 queued invoke 合并唤醒）。
 */
class FrameQueue
{
public:
  struct Limits
  {
    Limits() {}
    qint64 maxBytesPerQueue{16 * 1024 * 1024};
    int maxFramesPerQueue{10000};
  };

  explicit FrameQueue(Limits limits = Limits());
  ~FrameQueue();

  FrameQueue(const FrameQueue&) = delete;
  FrameQueue& operator=(const FrameQueue&) = delete;

  /** @brief 入队；返回 false 表示该帧被丢弃（超大或队列无法容纳）。 */
  bool push(InboundFrame frame);

  /** @brief 取一帧；优先取高优先级队列。无数据返回 false。 */
  bool pop(InboundFrame* frame);

  bool empty() const;
  int size() const;
  qint64 bytes() const;
  void clear();

  /** @brief 设置唤醒回调；回调只应投递一次 drain 事件。 */
  void setWakeCallback(std::function<void()> callback);
  void clearWakeCallback();

  quint64 pushedFrames() const { return pushed_.load(); }
  quint64 droppedFrames() const { return dropped_.load(); }
  qint64 highBytes() const;
  qint64 normalBytes() const;

private:
  bool pushTo(std::deque<InboundFrame>* queue, qint64* bytes, InboundFrame frame);
  static qint64 frameBytes(const InboundFrame& frame);

  mutable QMutex mutex_;
  std::deque<InboundFrame> high_;
  std::deque<InboundFrame> normal_;
  qint64 highBytes_{0};
  qint64 normalBytes_{0};
  Limits limits_;
  std::function<void()> wake_;
  std::atomic<quint64> pushed_{0};
  std::atomic<quint64> dropped_{0};
};

}  // namespace protocol
}  // namespace ant_ui

#endif  // ANT_UI_PROTOCOL_FRAME_QUEUE_H

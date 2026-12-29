/**
 * @file frame_dispatcher.h
 * @brief 协议解析/路由线程：全局唯一消费 FrameQueue 的地方。
 *
 * 该对象 moveToThread(ioThread)，所有方法都在 IO 线程执行。GUI 只接收
 * 低频控制信号和已解码的 fs 块；高频业务帧推进 UiMailbox，由 GUI 轮询。
 *
 * display.pages 禁用页面时，GUI 在 start() 前关闭对应模块：禁用页的业务帧
 * 在模块闸门处直接丢弃（计 framesGated），工具1 禁用时不做调试帧解析。
 */
#ifndef ANT_UI_PROTOCOL_FRAME_DISPATCHER_H
#define ANT_UI_PROTOCOL_FRAME_DISPATCHER_H

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QVector>

#include <atomic>
#include <cstdint>
#include <memory>

#include "ant_ui/debug/debug_frame_store.h"
#include "ant_ui/protocol/frame_queue.h"
#include "ant_ui/protocol/frame_types.h"
#include "ant_ui/protocol/topic_router.h"

namespace ant_ui
{
namespace ui
{
class UiMailbox;
class DebugMailbox;
}  // namespace ui

namespace protocol
{

class TopicRouter;

class FrameDispatcher final : public QObject
{
  Q_OBJECT

public:
  struct Stats
  {
    quint64 framesParsed{0};
    quint64 parseErrors{0};
    quint64 fsDecoded{0};
    quint64 queueDropped{0};
    /** @brief 因所属模块页被 display.pages 禁用而丢弃的业务帧。 */
    quint64 framesGated{0};
    qint64 maxParseMs{0};
  };

  explicit FrameDispatcher(QObject* parent = nullptr);
  ~FrameDispatcher() override;

  void setQueue(std::shared_ptr<FrameQueue> queue);
  void setMailboxes(std::shared_ptr<ui::UiMailbox> uiMailbox,
                    std::shared_ptr<ui::DebugMailbox> debugMailbox);
  void setRouter(TopicRouter* router);

  /**
   * @brief 是否处理某模块页的业务帧。
   *
   * display.pages 禁用页面后，GUI 在 start() 前调用本方法关闭该模块；
   * IO 线程按模块丢弃业务帧，不再投递 UiMailbox/点云/文件请求。
   * 控制帧、fs 响应和主窗口状态栏话题不受影响。
   */
  void setModuleEnabled(Module module, bool enabled);
  /** @brief 工具1 调试台是否启用；false 时跳过调试帧解析与 DebugMailbox 投递。 */
  void setDebugCaptureEnabled(bool enabled);
  /** @brief 部署页是否启用；false 时不解析内联点云（文件帧由模块闸门丢弃）。 */
  void setCloudIngestEnabled(bool enabled);
  /** @brief 感知控制台页是否启用；关闭时不解析其专用控制帧与点云帧。 */
  void setPerceptionEnabled(bool enabled);

  /** @brief 在 IO 线程调用：注册唤醒回调并开始处理。 */
  void start();
  /** @brief 在 IO 线程调用：停止接收并清空唤醒回调。 */
  void stop();

  Stats stats() const;

signals:
  /** @brief 低频控制帧（pong/status/subscribe 等），envelope 已解析。 */
  void controlFrame(const QJsonObject& envelope, qint64 receivedAtMs);
  /** @brief fs 响应的二进制 data 已解码；content 中不再包含 data。 */
  void fsResponseDecoded(const QJsonObject& content, const QByteArray& binary);
  /** @brief content.mode=file/cloud 且带 filepath：请求异步取文件。 */
  void remoteFileRequest(const QString& topic, const QString& msgType, const QString& path);
  /** @brief 内联点云（base64 已解码）。 */
  void inlineCloudBytes(const QByteArray& raw, const QString& formatHint);
  /** @brief 内联点云（points 数组）。 */
  void inlineCloudPoints(const QJsonArray& points);
  /** @brief 感知控制专用 JSON envelope（op=subscribe，未走通用话题路由）。 */
  void perceptionFrame(const QJsonObject& envelope, qint64 receivedAtMs);
  /** @brief 感知显示点云二进制帧；只在页面启用时转发。 */
  void perceptionCloudFrame(const QByteArray& body, int channel, qint64 receivedAtMs);
  /** @brief 通道 3 上收到的 ROS1 序列化 sensor_msgs/PointCloud2。 */
  void pointCloudTopicFrame(const QString& topic, const QByteArray& message, qint64 receivedAtMs);
  /** @brief 协议问题，最多 1 次/秒。 */
  void protocolIssue(const QString& text);

private slots:
  void drain();

private:
  void process(const InboundFrame& frame);
  bool moduleEnabled(Module module) const;
  debug::IncomingFrame makeDebugFrame(const InboundFrame& frame,
                                      const RouteResult* route) const;
  void pushDebug(const debug::IncomingFrame& frame, const QJsonObject& object, bool jsonValid,
                 const QString& parseError, qint64 receivedAtMs);
  void emitIssue(const QString& text);
  bool handleFileResponse(const InboundFrame& frame, const QJsonObject& envelope,
                          const QJsonObject& content);
  bool handleCloud(const InboundFrame& frame, const QJsonObject& envelope,
                   const QJsonObject& content, const QString& topic);

  std::shared_ptr<FrameQueue> queue_;
  std::shared_ptr<ui::UiMailbox> uiMailbox_;
  std::shared_ptr<ui::DebugMailbox> debugMailbox_;
  TopicRouter* router_{nullptr};
  std::atomic<bool> stopping_{false};
  std::atomic<bool> wakeQueued_{false};
  std::atomic<quint64> framesParsed_{0};
  std::atomic<quint64> parseErrors_{0};
  std::atomic<quint64> fsDecoded_{0};
  std::atomic<quint64> framesGated_{0};
  std::atomic<qint64> maxParseMs_{0};
  /** @brief 四个 Module 的启用位图；默认全开，GUI 在 start() 前按页面配置设置。 */
  std::atomic<unsigned> enabledModules_{0x0Fu};
  std::atomic<bool> debugCaptureEnabled_{true};
  std::atomic<bool> cloudIngestEnabled_{true};
  std::atomic<bool> perceptionEnabled_{false};
  qint64 lastIssueMs_{0};
};

}  // namespace protocol
}  // namespace ant_ui

#endif  // ANT_UI_PROTOCOL_FRAME_DISPATCHER_H

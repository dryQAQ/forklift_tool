/**
 * @file perception_bridge.h
 * @brief 网关内的感知控制协议核心（无 ROS 依赖，可单独测试）。
 *
 * 本类只负责：能力握手、通道绑定、分片/重组、请求关联和向指定连接回帧。
 * 真正的 ROS 服务代理和点云预览由 PerceptionBackend 实现，经 BusRuntime
 * 主线程调度；它不能修改配置后再假装成功，最终结果必须来自原服务。
 */
#ifndef FORKLIFT_NAV_DEPLOY_BUS_PERCEPTION_BRIDGE_H
#define FORKLIFT_NAV_DEPLOY_BUS_PERCEPTION_BRIDGE_H

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QVector>

#include <functional>

namespace forklift_nav {
namespace bus {

struct PerceptionRequest {
  quint64 connId{0};
  int channel{2};
  QString id;
  QString method;
  QJsonObject params;
};

class PerceptionBridge;

/**
 * @brief 车端 ROS 适配器需要实现的异步后端。
 *
 * request() 可以在工作线程执行原 ROS 服务，完成后回到主线程调用
 * PerceptionBridge::complete/fail。bridge 已按 connId/id 记录回帧通道。
 */
class PerceptionBackend {
 public:
  virtual ~PerceptionBackend() = default;
  virtual bool ready() const = 0;
  virtual QJsonObject helloResult() const = 0;
  virtual void request(const PerceptionRequest& request) = 0;
  virtual void connectionClosed(quint64 connId) = 0;
  /** @brief 网关安装桥接核心后注入回送入口；后端完成异步工作后调用 complete/fail。 */
  virtual void attach(PerceptionBridge*) {}
};

class PerceptionBridge {
 public:
  using Sender = std::function<void(quint64 connId, int channel, const QByteArray& body)>;

  explicit PerceptionBridge(PerceptionBackend* backend = nullptr);

  void setBackend(PerceptionBackend* backend);
  void setSender(Sender sender);
  /** @brief 仅在 ROS 适配器已就绪时允许网关向 pong 加入感知能力位。 */
  void setEnabled(bool enabled);
  bool enabled() const;
  bool isReady() const;

  void handleFrame(quint64 connId, int channel, const QJsonObject& envelope);
  void connectionClosed(quint64 connId);

  void complete(quint64 connId, const QString& id, const QJsonValue& result);
  void fail(quint64 connId, const QString& id, const QString& code, const QString& message,
            bool retryable = false);
  void sendEvent(quint64 connId, const QJsonObject& event);
  void broadcastEvent(const QJsonObject& event);
  /** @brief 向通过令牌绑定的通道 3 发送二进制显示帧；backend 负责只发合法代次。 */
  bool sendCloud(quint64 connId, const QByteArray& body);

 private:
  struct Session {
    bool helloDone{false};
    QString token;
    /** @brief hello 所在的控制通道（新客户端 2，旧客户端兼容 1）。 */
    int controlChannel{2};
  };
  struct Pending {
    int channel{2};
  };
  struct Part {
    QString sha256;
    quint64 totalBytes{0};
    int count{0};
    QString innerKind;
    QVector<QByteArray> chunks;
    QVector<bool> received;
    int receivedCount{0};
  };

  static QString pendingKey(quint64 connId, const QString& id);
  bool handleChunk(quint64 connId, const QJsonObject& content, QJsonObject* complete);
  void handleRequest(quint64 connId, int channel, const QJsonObject& content);
  void handleHello(quint64 connId, int channel, const QString& id, const QJsonObject& params);
  void sendContent(quint64 connId, int channel, const QJsonObject& content);
  void sendSimple(quint64 connId, int channel, const QJsonObject& content);
  void sendResponse(quint64 connId, int channel, const QString& id,
                    const QJsonValue& result);
  void sendError(quint64 connId, int channel, const QString& id, const QString& code,
                 const QString& message, bool retryable = false);

  PerceptionBackend* backend_{nullptr};
  Sender sender_;
  bool enabled_{false};
  QHash<quint64, Session> sessions_;
  QHash<QString, quint64> tokenSessions_;
  QHash<QString, Pending> pending_;
  QHash<quint64, Part> parts_;
  QHash<quint64, QString> displayTokens_;
};

}  // namespace bus
}  // namespace forklift_nav

#endif  // FORKLIFT_NAV_DEPLOY_BUS_PERCEPTION_BRIDGE_H

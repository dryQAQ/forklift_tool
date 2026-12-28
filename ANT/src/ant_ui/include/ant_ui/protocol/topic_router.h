/**
 * @file topic_router.h
 * @brief 协议 v1 JSON body 校验与模块路由
 *
 * body 字段：
 *   topic     话题名，必须以 '/' 开头
 *   op        publish / subscribe / add
 *   msg_type  ROS 消息类型，例如 custom_msgs/BatteryState
 *   content   publish/add 时为包含 mode 的 object；subscribe 时为 object/array
 *
 * 数据/文件模式不再放在外层 mode，而是看 content.mode：
 *   - content.mode = "file"：必须同时提供 content.filepath（车体路径）；
 *   - content.mode 缺省 / 其它值：按 data 处理。
 */
#ifndef ANT_UI_PROTOCOL_TOPIC_ROUTER_H
#define ANT_UI_PROTOCOL_TOPIC_ROUTER_H

#include <QByteArray>
#include <QJsonValue>
#include <QList>
#include <QPair>
#include <QString>

class QJsonObject;

namespace ant_ui
{
namespace protocol
{

enum class Module
{
  Debug,        // 部署工具
  Calibration,  // 标定工具
  Tool1,
  Tool2,
};

enum class Operation
{
  Publish,
  Subscribe,
  Create,
};

enum class PayloadMode
{
  Data,
  File,
};

struct Message
{
  QString topic;
  Operation op{Operation::Publish};
  PayloadMode mode{PayloadMode::Data};
  QString msgType;
  QJsonValue content;
  /**
   * @brief 路径模式的文件路径（来自 content.filepath）。
   *
   * 跨机器部署时由客户端通过 op:"fs" 读取车体文件。
   */
  QString contentPath;

  /** @brief 旧内联模式字段：新协议不再产生，保留仅为兼容旧结构定义。 */
  bool inlinePayload{false};
  /** @brief 旧内联模式的文件名。 */
  QString inlineName;
  /** @brief 旧内联模式的 base64 文本。 */
  QString inlineBase64;
};

struct RouteResult
{
  bool valid{false};
  /** @brief 统一错误码；0 表示成功，校验失败时 1002/1003/1004/3001。 */
  int code{0};
  QString error;
  Message message;
  Module module{Module::Debug};
  bool routed{false};
  QString note;
};

class TopicRouter
{
public:
  TopicRouter();

  /** @brief 追加/覆盖前缀规则；前缀越具体越应较早注册。 */
  void addPrefix(const QString& prefix, Module module);
  void resetDefaults();

  RouteResult route(const QByteArray& body) const;
  /** @brief 用已解析的 JSON object 路由（避免二次解析）。 */
  RouteResult routeObject(const QJsonObject& object) const;

  static QString moduleName(Module module);
  static QString moduleKey(Module module);
  static QString operationName(Operation op);
  static QString modeName(PayloadMode mode);

private:
  Module matchModule(const QString& topic, bool* matched) const;

  QList<QPair<QString, Module>> prefixes_;
};

}  // namespace protocol
}  // namespace ant_ui

#endif  // ANT_UI_PROTOCOL_TOPIC_ROUTER_H

/**
 * @file message_dispatcher.h
 * @brief 业务分发层：路由 + 载荷解析（data 内嵌 / file 按路径读取）
 *
 * 收到一帧后由本层完成：
 *   1. 校验 JSON body 并把 topic 路由到模块；
 *   2. content.mode=data  直接取 content；
 *   3. content.mode=file  按 content.filepath 读取本机文件（服务端/本机模式；
 *      客户端模式的远端子路径由 MainWindow 先走文件服务读取）。
 *
 * 结果同时供调试台显示与模块业务使用，避免重复读文件。
 */
#ifndef ANT_UI_PROTOCOL_MESSAGE_DISPATCHER_H
#define ANT_UI_PROTOCOL_MESSAGE_DISPATCHER_H

#include <QByteArray>
#include <QJsonValue>
#include <QString>

#include "ant_ui/protocol/topic_router.h"

namespace ant_ui
{
namespace protocol
{

struct DispatchedMessage
{
  /** 收到的原始 JSON body，便于按协议格式原样展示。 */
  QByteArray rawBody;

  bool valid{false};
  QString error;
  RouteResult route;

  /** mode=data 时可用的结构化载荷。 */
  QJsonValue content;

  /** mode=file 时读取到的文件内容。 */
  QByteArray fileData;
  qint64 fileSize{0};
  bool fileTruncated{false};

  /** mode=file 的展示文本（含路径、大小、内容/HEX）。 */
  QString fileText;

  /** 便于日志展示的一行摘要。 */
  QString summary;
};

class MessageDispatcher
{
public:
  explicit MessageDispatcher(const TopicRouter* router);

  /** @brief 解析一帧 body；不抛异常，失败通过 valid/error 返回。 */
  DispatchedMessage dispatch(const QByteArray& body) const;

  /** @brief 默认的文件预览读取上限。 */
  static qint64 defaultFileLimitBytes() { return 1024 * 1024; }

private:
  const TopicRouter* router_;
};

}  // namespace protocol
}  // namespace ant_ui

#endif  // ANT_UI_PROTOCOL_MESSAGE_DISPATCHER_H

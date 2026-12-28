#include "ant_ui/protocol/message_dispatcher.h"

#include "ant_ui/protocol/file_payload.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace ant_ui
{
namespace protocol
{

MessageDispatcher::MessageDispatcher(const TopicRouter* router)
  : router_(router)
{
}

DispatchedMessage MessageDispatcher::dispatch(const QByteArray& body) const
{
  DispatchedMessage result;
  result.rawBody = body;

  if (router_ == nullptr)
  {
    result.error = QStringLiteral("路由器未初始化");
    return result;
  }

  result.route = router_->route(body);
  if (!result.route.valid)
  {
    result.error = result.route.error;
    return result;
  }

  const Message& message = result.route.message;
  result.valid = true;

  if (message.mode == PayloadMode::Data)
  {
    result.content = message.content;
    const QByteArray compact =
        message.content.isObject()
            ? QJsonDocument(message.content.toObject()).toJson(QJsonDocument::Compact)
            : QJsonDocument(message.content.toArray()).toJson(QJsonDocument::Compact);
    result.summary = QStringLiteral("%1 %2/%3 %4 %5")
                         .arg(message.topic, TopicRouter::operationName(message.op),
                              TopicRouter::modeName(message.mode), message.msgType,
                              QString::fromUtf8(compact).left(120));
    return result;
  }

  // content.mode=file：读取 contentPath（本机/服务端模式）。客户端模式下文件帧
  // 已由 MainWindow 的文件服务分支先消费，不会走到这里。
  const QString label = message.inlinePayload
                            ? (message.inlineName.isEmpty() ? QStringLiteral("<inline>")
                                                            : message.inlineName)
                            : message.contentPath;
  const FileLoadResult loaded =
      message.inlinePayload
          ? decodeInlinePayload(message.inlineName, message.inlineBase64, defaultFileLimitBytes())
          : readPayloadFile(message.contentPath, defaultFileLimitBytes());
  result.fileText = describeFilePayload(label, loaded);
  if (loaded.ok)
  {
    result.fileData = loaded.data;
    result.fileSize = loaded.size;
    result.fileTruncated = loaded.truncated;
    result.summary = QStringLiteral("%1 file %2 %3 字节%4")
                         .arg(message.topic, message.msgType)
                         .arg(loaded.size)
                         .arg(loaded.truncated ? QStringLiteral("（预览已截断）") : QString());
  }
  else
  {
    result.error = QStringLiteral("文件读取失败：%1").arg(loaded.error);
    result.summary = QStringLiteral("%1 file %2 %3")
                         .arg(message.topic, message.msgType, loaded.error);
  }
  return result;
}

}  // namespace protocol
}  // namespace ant_ui

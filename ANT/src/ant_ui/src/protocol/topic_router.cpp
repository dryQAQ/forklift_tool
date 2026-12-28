#include "ant_ui/protocol/topic_router.h"

#include "ant_ui/protocol/error_code.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace ant_ui
{
namespace protocol
{
namespace
{

int errorValue(ErrorCode code)
{
  return static_cast<int>(errorCodeValue(code));
}

bool parseOperation(const QString& text, Operation* op)
{
  if (text == QStringLiteral("publish"))
  {
    *op = Operation::Publish;
    return true;
  }
  if (text == QStringLiteral("subscribe"))
  {
    *op = Operation::Subscribe;
    return true;
  }
  if (text == QStringLiteral("add"))
  {
    *op = Operation::Create;
    return true;
  }
  return false;
}
}  // namespace

TopicRouter::TopicRouter()
{
  resetDefaults();
}

void TopicRouter::resetDefaults()
{
  prefixes_ = {
      {QStringLiteral("/chassis/"), Module::Debug},
      {QStringLiteral("/nav/"), Module::Debug},
      {QStringLiteral("/map/"), Module::Debug},
      {QStringLiteral("/calib/"), Module::Calibration},
      {QStringLiteral("/tool1/"), Module::Tool1},
      {QStringLiteral("/tool2/"), Module::Tool2},
  };
}

void TopicRouter::addPrefix(const QString& prefix, Module module)
{
  prefixes_.prepend(qMakePair(prefix, module));
}

Module TopicRouter::matchModule(const QString& topic, bool* matched) const
{
  for (const auto& entry : prefixes_)
  {
    if (topic.startsWith(entry.first))
    {
      if (matched != nullptr)
      {
        *matched = true;
      }
      return entry.second;
    }
  }
  if (matched != nullptr)
  {
    *matched = false;
  }
  return Module::Debug;
}

RouteResult TopicRouter::route(const QByteArray& body) const
{
  QJsonParseError parseError{};
  const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
  if (parseError.error != QJsonParseError::NoError)
  {
    RouteResult result;
    result.code = errorValue(ErrorCode::FrameParse);
    result.error = QStringLiteral("JSON 解析失败：%1（偏移 %2）")
                       .arg(parseError.errorString())
                       .arg(parseError.offset);
    return result;
  }
  if (!document.isObject())
  {
    RouteResult result;
    result.code = errorValue(ErrorCode::FrameParse);
    result.error = QStringLiteral("body 顶层必须是 JSON object");
    return result;
  }
  return routeObject(document.object());
}

RouteResult TopicRouter::routeObject(const QJsonObject& object) const
{
  RouteResult result;

  const QJsonValue topicValue = object.value(QStringLiteral("topic"));
  if (!topicValue.isString())
  {
    result.code = errorValue(ErrorCode::MissingParam);
    result.error = QStringLiteral("缺少字符串字段 topic");
    return result;
  }
  const QString topic = topicValue.toString().trimmed();
  if (!topic.startsWith(QLatin1Char('/')) || topic.size() < 2)
  {
    result.code = errorValue(ErrorCode::InvalidMode);
    result.error = QStringLiteral("topic 必须以 '/' 开头且非空");
    return result;
  }

  const QJsonValue opValue = object.value(QStringLiteral("op"));
  if (!opValue.isString())
  {
    result.code = errorValue(ErrorCode::MissingParam);
    result.error = QStringLiteral("缺少字符串字段 op");
    return result;
  }
  Operation op = Operation::Publish;
  if (!parseOperation(opValue.toString(), &op))
  {
    result.code = errorValue(ErrorCode::InvalidMode);
    result.error = QStringLiteral("op 取值无效：%1（应为 publish / subscribe / add）")
                       .arg(opValue.toString());
    return result;
  }

  const QJsonValue typeValue = object.value(QStringLiteral("msg_type"));
  if (!typeValue.isString())
  {
    result.code = errorValue(ErrorCode::MissingParam);
    result.error = QStringLiteral("缺少字符串字段 msg_type");
    return result;
  }
  const QString msgType = typeValue.toString().trimmed();
  static const QRegularExpression kTypePattern(QStringLiteral("^[A-Za-z0-9_]+/[A-Za-z0-9_]+$"));
  if (!kTypePattern.match(msgType).hasMatch())
  {
    result.code = errorValue(ErrorCode::InvalidMode);
    result.error = QStringLiteral("msg_type 格式无效：%1（应为 pkg/Type）").arg(msgType);
    return result;
  }

  if (!object.contains(QStringLiteral("content")))
  {
    result.code = errorValue(ErrorCode::MissingParam);
    result.error = QStringLiteral("缺少字段 content");
    return result;
  }
  const QJsonValue content = object.value(QStringLiteral("content"));

  Message message;
  message.topic = topic;
  message.op = op;
  message.msgType = msgType;

  if (op == Operation::Subscribe)
  {
    if (!content.isObject() && !content.isArray())
    {
      result.code = errorValue(ErrorCode::MissingParam);
      result.error = QStringLiteral("op=subscribe 时 content 必须是 JSON object 或 array");
      return result;
    }
    message.mode = PayloadMode::Data;
    message.content = content;
  }
  else
  {
    // publish / add：content 统一为 object，mode 放在 content 里。
    // 缺省 mode 或非 file 值都按 data 处理；只有精确的 file 才走文件路径。
    if (!content.isObject())
    {
      result.code = errorValue(ErrorCode::MissingParam);
      result.error = QStringLiteral("op=%1 时 content 必须是包含 mode 的 JSON object")
                         .arg(opValue.toString());
      return result;
    }
    const QJsonObject contentObject = content.toObject();
    const QString modeText = contentObject.value(QStringLiteral("mode")).toString().trimmed();
    if (modeText.compare(QStringLiteral("file"), Qt::CaseInsensitive) == 0)
    {
      const QString filepath = contentObject.value(QStringLiteral("filepath")).toString().trimmed();
      if (filepath.isEmpty())
      {
        result.code = errorValue(ErrorCode::FilePath);
        result.error = QStringLiteral("content.mode=file 时必须提供非空字符串 filepath");
        return result;
      }
      message.mode = PayloadMode::File;
      message.contentPath = filepath;
      message.content = content;
    }
    else
    {
      message.mode = PayloadMode::Data;
      message.content = content;
    }
  }

  bool matched = false;
  result.module = matchModule(topic, &matched);
  result.routed = matched;
  if (!matched)
  {
    result.note = QStringLiteral("未匹配模块前缀，已归入调试界面");
  }

  result.message = message;
  result.valid = true;
  return result;
}

QString TopicRouter::moduleName(Module module)
{
  switch (module)
  {
    case Module::Debug:
      return QStringLiteral("部署工具");
    case Module::Calibration:
      return QStringLiteral("标定工具");
    case Module::Tool1:
      return QStringLiteral("工具1");
    case Module::Tool2:
      return QStringLiteral("工具2");
  }
  return QStringLiteral("未知模块");
}

QString TopicRouter::moduleKey(Module module)
{
  switch (module)
  {
    case Module::Debug:
      return QStringLiteral("debug");
    case Module::Calibration:
      return QStringLiteral("calibration");
    case Module::Tool1:
      return QStringLiteral("tool_1");
    case Module::Tool2:
      return QStringLiteral("tool_2");
  }
  return QStringLiteral("unknown");
}

QString TopicRouter::operationName(Operation op)
{
  switch (op)
  {
    case Operation::Publish:
      return QStringLiteral("publish");
    case Operation::Subscribe:
      return QStringLiteral("subscribe");
    case Operation::Create:
      return QStringLiteral("add");
  }
  return QStringLiteral("unknown");
}

QString TopicRouter::modeName(PayloadMode mode)
{
  return mode == PayloadMode::File ? QStringLiteral("file") : QStringLiteral("data");
}

}  // namespace protocol
}  // namespace ant_ui

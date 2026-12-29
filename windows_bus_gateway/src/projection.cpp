#include "windows_bus_gateway/projection.h"

#include <QJsonValue>
#include <QStringList>

namespace busgw {
namespace {

void assignPath(QJsonObject* target, const QStringList& segments, int index,
                const QJsonValue& value) {
  const QString& key = segments.at(index);
  if (index == segments.size() - 1) {
    target->insert(key, value);
    return;
  }
  QJsonObject child = target->value(key).toObject();
  assignPath(&child, segments, index + 1, value);
  target->insert(key, child);
}

}  // namespace

QJsonObject projectFields(const QJsonObject& source,
                          const std::vector<std::string>& fields) {
  if (fields.empty()) return source;
  bool full = false;
  for (const auto& field : fields) {
    if (field == "*") {
      full = true;
      break;
    }
  }
  if (full) return source;

  // `_type` 是信封 msg_type 的唯一来源（bus_runtime 在 payload 顶层找它）。
  // 按字段裁剪时若丢掉它，信封会退化成 unknown/Unknown —— 客户端日志与
  // 现场排查都会失去真实类型。显式带上是幂等的：没有该字段就什么也不加。
  QJsonObject result;
  if (source.contains(QStringLiteral("_type"))) {
    result.insert(QStringLiteral("_type"), source.value(QStringLiteral("_type")));
  }

  for (const auto& field : fields) {
    const QStringList segments = QString::fromStdString(field).split(QLatin1Char('.'));
    if (segments.isEmpty()) continue;

    QJsonValue value = source.value(segments.first());
    bool present = !value.isUndefined();
    for (int i = 1; present && i < segments.size(); ++i) {
      if (!value.isObject()) {
        present = false;
        break;
      }
      value = value.toObject().value(segments.at(i));
      present = !value.isUndefined();
    }
    if (!present) continue;
    assignPath(&result, segments, 0, value);
  }
  return result;
}

}  // namespace busgw

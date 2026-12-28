#include "forklift_nav_deploy/bus/projection.h"

#include <QJsonValue>
#include <QStringList>

namespace forklift_nav {
namespace bus {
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

  QJsonObject result;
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

}  // namespace bus
}  // namespace forklift_nav

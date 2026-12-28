#include "forklift_nav_deploy/bus/json_util.h"

#include <QJsonDocument>

namespace forklift_nav {
namespace bus {

std::string toCompactJson(const QJsonObject& object) {
  return QJsonDocument(object).toJson(QJsonDocument::Compact).toStdString();
}

}  // namespace bus
}  // namespace forklift_nav

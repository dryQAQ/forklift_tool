#include "windows_bus_gateway/json_util.h"

#include <QJsonDocument>

namespace busgw {

std::string toCompactJson(const QJsonObject& object) {
  return QJsonDocument(object).toJson(QJsonDocument::Compact).toStdString();
}

}  // namespace busgw

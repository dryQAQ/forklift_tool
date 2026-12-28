#include "ant_ui/tool/map_properties.h"

#include <QFileInfo>
#include <QSet>
#include <QString>

#include <algorithm>
#include <cmath>
#include <limits>
#include <variant>

#include "forklift_nav_deploy/json/json_map_document.h"

namespace ant_ui
{
namespace tool
{

MapProperties mapPropertiesFrom(const forklift_nav::jsonv2::JsonMapDocument& document,
                                const QString& directory)
{
  MapProperties properties;
  properties.hasDocument = true;
  properties.directory = directory;

  properties.name = document.meta.name.trimmed();
  if (properties.name.isEmpty())
  {
    properties.name = QFileInfo(directory).fileName().trimmed();
  }
  if (properties.name.isEmpty())
  {
    properties.name = QStringLiteral("未命名地图");
  }

  properties.version = document.meta.version.trimmed();
  if (properties.version.isEmpty())
  {
    properties.version = QStringLiteral("—");
  }

  const QString unit =
      document.meta.coordinateSystem.value(QStringLiteral("unit")).toString().trimmed();
  properties.unit = unit.isEmpty() ? QStringLiteral("米") : unit;
  properties.resolution = QStringLiteral("—");

  properties.nodeCount = document.nodes.size();
  properties.edgeCount = document.edges.size();
  properties.zoneCount = document.zones.size();
  properties.bindingCount = document.bindings.size();
  properties.landmarkCount = document.landmarks.size();

  QSet<int> floors;
  double minX = std::numeric_limits<double>::max();
  double minY = std::numeric_limits<double>::max();
  double maxX = std::numeric_limits<double>::lowest();
  double maxY = std::numeric_limits<double>::lowest();

  for (const forklift_nav::jsonv2::JsonNode& node : document.nodes)
  {
    floors.insert(node.floor);

    const double x = node.position.x;
    const double y = node.position.y;
    if (!std::isfinite(x) || !std::isfinite(y))
    {
      continue;
    }
    minX = std::min(minX, x);
    minY = std::min(minY, y);
    maxX = std::max(maxX, x);
    maxY = std::max(maxY, y);
  }
  properties.floorCount = floors.size();

  if (minX <= maxX && minY <= maxY)
  {
    properties.hasBounds = true;
    properties.minX = minX;
    properties.minY = minY;
    properties.maxX = maxX;
    properties.maxY = maxY;
  }

  for (const forklift_nav::jsonv2::JsonBinding& binding : document.bindings)
  {
    if (binding.type.compare(QStringLiteral("STOCK"), Qt::CaseInsensitive) == 0 ||
        std::get_if<forklift_nav::jsonv2::JsonStockBinding>(&binding.payload) != nullptr)
    {
      ++properties.stockCount;
    }
  }

  for (const forklift_nav::jsonv2::JsonLandmark& landmark : document.landmarks)
  {
    const QString type = landmark.type.trimmed().toUpper();
    if (type == QStringLiteral("REFLECTOR"))
    {
      ++properties.reflectorCount;
    }
    else if (type == QStringLiteral("QRCODE"))
    {
      ++properties.qrCodeCount;
    }
  }

  return properties;
}

}  // namespace tool
}  // namespace ant_ui

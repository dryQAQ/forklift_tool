#include "forklift_nav_deploy/ui/vehicle_error_state.h"

#include "forklift_nav_deploy/ui/signal_config_validation.h"

#include <yaml-cpp/yaml.h>

#include <stdexcept>

namespace forklift_nav {

VehicleErrorCatalog makeVehicleErrorCatalog(const QByteArray& yamlBytes) {
  VehicleErrorCatalog catalog;
  try {
    const YAML::Node config = YAML::Load(yamlBytes.constData());
    QString error;
    if (!validateSignalOutputs(config, &error)) {
      throw std::runtime_error(error.toStdString());
    }
    for (const auto& entry : config["outputs"]) {
      const QString code = QString::fromStdString(entry.first.as<std::string>());
      const QString description =
          QString::fromStdString(entry.second["description"].as<std::string>());
      // The fourth code character encodes severity; it does not determine rank.
      const QString level = code.size() > 3 && code.at(3) == QLatin1Char('2')
                                ? QStringLiteral("ERROR")
                                : code.size() > 3 && code.at(3) == QLatin1Char('1')
                                      ? QStringLiteral("WARNING")
                                      : QStringLiteral("NORMAL");
      catalog.definitions.insert(
          code, {level, description, description, QStringLiteral("outputs.%1").arg(code)});
    }
  } catch (const std::exception& exception) {
    catalog.definitions.clear();
    catalog.configError =
        QStringLiteral("声光输出配置无效：%1").arg(QString::fromUtf8(exception.what()));
  }
  return catalog;
}

VehicleErrorState resolveVehicleErrorState(bool connected, const QString& code,
                                           const VehicleErrorCatalog& catalog,
                                           qint64 staleTimeoutMs) {
  VehicleErrorState state;
  state.connected = connected;
  state.code = connected ? code : QString();
  if (!connected) {
    state.level = VehicleErrorLevel::Disconnected;
    state.alertLevel = QStringLiteral("DISCONNECTED");
    state.name = QStringLiteral("声光状态未连接");
    state.description =
        QStringLiteral("%1 毫秒内未收到 /signal_controller/active_code")
            .arg(qMax<qint64>(0, staleTimeoutMs));
    return state;
  }
  if (!catalog.configError.isEmpty()) {
    state.level = VehicleErrorLevel::Unknown;
    state.alertLevel = QStringLiteral("UNKNOWN");
    state.name = QStringLiteral("声光配置错误");
    state.description = catalog.configError;
    return state;
  }
  if (code.isEmpty()) {
    state.level = VehicleErrorLevel::Normal;
    state.alertLevel = QStringLiteral("NORMAL");
    state.name = QStringLiteral("无激活状态");
    state.description = state.name;
    return state;
  }
  const auto definition = catalog.definitions.constFind(code);
  if (definition == catalog.definitions.constEnd()) {
    state.level = VehicleErrorLevel::Unknown;
    state.alertLevel = QStringLiteral("UNKNOWN");
    state.name = QStringLiteral("未登记状态：%1").arg(code);
    state.description = state.name;
    return state;
  }
  state.alertLevel = definition->alertLevel;
  state.level = state.alertLevel == QStringLiteral("ERROR")
                    ? VehicleErrorLevel::Error
                    : state.alertLevel == QStringLiteral("WARNING")
                          ? VehicleErrorLevel::Warning
                          : VehicleErrorLevel::Normal;
  state.name = definition->name;
  state.description = definition->description;
  state.source = definition->source;
  return state;
}

}  // namespace forklift_nav

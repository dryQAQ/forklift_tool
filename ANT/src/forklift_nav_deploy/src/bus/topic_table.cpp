#include "forklift_nav_deploy/bus/topic_table.h"
#include "forklift_nav_deploy/utils/path_utils.h"

#include <yaml-cpp/yaml.h>

#include <QDir>
#include <QSet>
#include <QStringList>

#include <fstream>
#include <sstream>
#include <unordered_set>

namespace forklift_nav {
namespace bus {
namespace {

QString fromStd(const std::string& text) { return QString::fromStdString(text); }

/**
 * @brief 解析顶层 signal_config 段：车体配置两份 YAML 的绝对路径。
 *
 * 路径按网关运行用户的 HOME 展开 `~/`；必须是绝对路径、成对且不同。
 * 段存在但内容非法时让网关启动失败（与其他配置错误一致），避免现场静默不生效。
 */
bool parseSignalConfig(const YAML::Node& node, BusConfig* config, QString* error) {
  if (!node || node.IsNull()) return true;
  if (!node.IsMap()) {
    if (error) *error = QStringLiteral("signal_config 必须是映射");
    return false;
  }
  std::string outputs;
  std::string constraints;
  try {
    const YAML::Node outputNode = node["outputs"];
    const YAML::Node constraintsNode = node["constraints"];
    if (!outputNode || !constraintsNode) {
      if (error) *error = QStringLiteral("signal_config 必须同时提供 outputs 和 constraints");
      return false;
    }
    outputs = outputNode.as<std::string>();
    constraints = constraintsNode.as<std::string>();
  } catch (const std::exception&) {
    if (error) *error = QStringLiteral("signal_config 的 outputs/constraints 必须是字符串");
    return false;
  }
  const QString output = expandHomePath(fromStd(outputs).trimmed());
  const QString constraint = expandHomePath(fromStd(constraints).trimmed());
  if (output.isEmpty() || constraint.isEmpty()) {
    if (error) *error = QStringLiteral("signal_config 的 outputs/constraints 不能为空");
    return false;
  }
  if (!QDir::isAbsolutePath(output) || !QDir::isAbsolutePath(constraint)) {
    if (error) *error = QStringLiteral("signal_config 的路径必须是绝对路径或以 ~/ 开头");
    return false;
  }
  if (output == constraint) {
    if (error) *error = QStringLiteral("signal_config 的声光输出与业务约束不能是同一文件");
    return false;
  }
  config->signalOutputsFile = output.toStdString();
  config->signalConstraintsFile = constraint.toStdString();
  return true;
}

/**
 * @brief 解析顶层 perception_config 段：车体感知配置模板 runtime.yaml 的绝对路径。
 *
 * 路径按网关运行用户的 HOME 展开 `~/`；必须是绝对路径。
 * 段存在但内容非法时让网关启动失败（与 signal_config 一致）。
 */
bool parsePerceptionConfig(const YAML::Node& node, BusConfig* config, QString* error) {
  if (!node || node.IsNull()) return true;
  if (!node.IsScalar()) {
    if (error) *error = QStringLiteral("perception_config 必须是字符串路径");
    return false;
  }
  std::string raw;
  try {
    raw = node.as<std::string>();
  } catch (const std::exception&) {
    if (error) *error = QStringLiteral("perception_config 必须是字符串路径");
    return false;
  }
  const QString path = expandHomePath(fromStd(raw).trimmed());
  if (path.isEmpty()) {
    if (error) *error = QStringLiteral("perception_config 不能为空");
    return false;
  }
  if (!QDir::isAbsolutePath(path)) {
    if (error) *error = QStringLiteral("perception_config 必须是绝对路径或以 ~/ 开头");
    return false;
  }
  config->perceptionConfigFile = path.toStdString();
  return true;
}

}  // namespace

bool validateFieldPaths(const std::vector<std::string>& fields, QString* error) {
  for (const auto& field : fields) {
    const QString path = fromStd(field).trimmed();
    if (path.isEmpty()) {
      if (error) *error = QStringLiteral("fields 中存在空字段名");
      return false;
    }
    if (path == QStringLiteral("*")) continue;
    if (path.startsWith(QLatin1Char('.')) || path.endsWith(QLatin1Char('.')) ||
        path.contains(QStringLiteral(".."))) {
      if (error) *error = QStringLiteral("非法字段路径：%1").arg(path);
      return false;
    }
  }
  return true;
}

bool validateBusConfig(const BusConfig& config, QString* error) {
  if (config.bind.empty()) {
    if (error) *error = QStringLiteral("bus.bind 不能为空");
    return false;
  }
  // 与设置页保持一致：拒绝特权端口（<1024），普通用户绑定必然失败，
  // 提前在配置校验阶段报错，而不是等到启动时才失败。
  if (config.port < 1024) {
    if (error) *error = QStringLiteral("bus.port 必须在 1024..65535 之间（当前 %1）")
                            .arg(config.port);
    return false;
  }
  if (config.maxClients <= 0) {
    if (error) *error = QStringLiteral("bus.max_clients 必须大于 0");
    return false;
  }
  if (config.maxFrameBytes < 1024 || config.maxFrameBytes > 64u * 1024u * 1024u) {
    if (error) *error = QStringLiteral("bus.max_frame_bytes 必须在 1 KiB..64 MiB 之间");
    return false;
  }
  if (config.drainIntervalMs < 1 || config.drainIntervalMs > 200) {
    if (error) *error = QStringLiteral("bus.drain_interval_ms 必须在 1..200 之间");
    return false;
  }
  if (config.perceptionServiceCheckMode < 0 || config.perceptionServiceCheckMode > 2) {
    if (error) {
      *error = QStringLiteral(
          "perception_service_check_mode 只能是 0（全部服务）、1（任一服务）或 2（不检查，仅调试）");
    }
    return false;
  }
  return true;
}

QStringList allowedBusFiles(const BusConfig& config) {
  QStringList files;
  const QString outputs = fromStd(config.signalOutputsFile).trimmed();
  const QString constraints = fromStd(config.signalConstraintsFile).trimmed();
  // signal_config 必须成对生效：只配一份时两份都不加入白名单。
  if (!outputs.isEmpty() && !constraints.isEmpty()) {
    files << outputs << constraints;
  }
  const QString perception = fromStd(config.perceptionConfigFile).trimmed();
  if (!perception.isEmpty()) {
    files << perception;
  }
  return files;
}

bool TopicTable::loadFromText(const std::string& yamlText, QString* error) {
  topics_.clear();
  config_ = BusConfig();

  YAML::Node root;
  try {
    root = YAML::Load(yamlText);
  } catch (const std::exception& exception) {
    if (error) *error = QStringLiteral("bus.yaml 解析失败：%1").arg(fromStd(exception.what()));
    return false;
  }
  if (!root.IsMap()) {
    if (error) *error = QStringLiteral("bus.yaml 根节点必须是映射");
    return false;
  }

  if (const YAML::Node bus = root["bus"]; bus && bus.IsMap()) {
    try {
      if (const YAML::Node node = bus["enabled"]) config_.enabled = node.as<bool>();
      if (const YAML::Node node = bus["bind"]) config_.bind = node.as<std::string>();
      if (const YAML::Node node = bus["port"]) {
        config_.port = static_cast<std::uint16_t>(node.as<unsigned int>());
      }
      if (const YAML::Node node = bus["max_clients"]) config_.maxClients = node.as<int>();
      if (const YAML::Node node = bus["max_frame_bytes"]) {
        config_.maxFrameBytes = static_cast<std::size_t>(node.as<unsigned long long>());
      }
      if (const YAML::Node node = bus["drain_interval_ms"]) {
        config_.drainIntervalMs = node.as<int>();
      }
      if (const YAML::Node node = bus["backpressure_bytes"]) {
        config_.backpressureBytes = static_cast<std::size_t>(node.as<unsigned long long>());
      }
      if (const YAML::Node node = bus["fs_root"]) config_.fsRoot = node.as<std::string>();
      if (const YAML::Node node = bus["log_root"]) config_.logRoot = node.as<std::string>();
      if (const YAML::Node node = bus["config_file"]) {
        config_.configFile = node.as<std::string>();
      }
    } catch (const std::exception&) {
      if (error) *error = QStringLiteral("bus 段存在非法取值");
      return false;
    }
  }
  // 可选：车体配置（声光输出 / 业务约束）的两份 YAML 路径。
  if (!parseSignalConfig(root["signal_config"], &config_, error)) return false;
  // 可选：部署工具页「感知配置」下拉的模板路径（runtime.yaml）。
  if (!parsePerceptionConfig(root["perception_config"], &config_, error)) return false;
  // 可选：感知桥接 Business 服务在线校验模式（顶层整数 0/1/2；缺省 0=严格全部到位）。
  if (const YAML::Node node = root["perception_service_check_mode"]) {
    try {
      config_.perceptionServiceCheckMode = node.as<int>();
    } catch (const std::exception&) {
      if (error) *error = QStringLiteral("perception_service_check_mode 必须是整数 0/1/2");
      return false;
    }
  }

  // 可选：publish 段声明允许客户端下行发布的话题（本期仅 std_msgs/String）。
  if (const YAML::Node publish = root["publish"]; publish && publish.IsSequence()) {
    for (const auto& item : publish) {
      try {
        // 支持两种写法：纯字符串，或 {name: /topic}
        if (item.IsScalar()) {
          config_.publishTopics.push_back(item.as<std::string>());
        } else if (item.IsMap()) {
          if (const YAML::Node name = item["name"]) {
            config_.publishTopics.push_back(name.as<std::string>());
          }
        }
      } catch (const std::exception&) {
        if (error) *error = QStringLiteral("publish 段存在非法取值");
        return false;
      }
    }
  }

  if (!validateBusConfig(config_, error)) return false;

  const YAML::Node topics = root["topics"];
  if (!topics || !topics.IsSequence()) {
    if (error) *error = QStringLiteral("topics 必须是列表");
    return false;
  }

  std::unordered_set<std::uint16_t> usedTids;
  std::unordered_set<std::string> usedNames;
  int index = 0;
  for (const auto& node : topics) {
    ++index;
    if (!node.IsMap()) {
      if (error) *error = QStringLiteral("topics[%1] 必须是映射").arg(index);
      return false;
    }
    TopicSpec spec;
    try {
      if (!node["tid"] || !node["name"]) {
        if (error) *error = QStringLiteral("topics[%1] 缺少 tid 或 name").arg(index);
        return false;
      }
      spec.tid = node["tid"].as<std::uint16_t>();
      spec.name = node["name"].as<std::string>();
      if (node["type"]) spec.type = node["type"].as<std::string>();
      if (node["rate_hz"]) spec.rateHz = node["rate_hz"].as<int>();
      if (node["retain"]) spec.retain = node["retain"].as<bool>();
      if (node["enabled"]) spec.enabled = node["enabled"].as<bool>();
      if (node["fields"]) spec.fields = node["fields"].as<std::vector<std::string>>();
      if (const YAML::Node nodeChannel = node["channel"]) {
        const int channel = nodeChannel.as<int>();
        if (channel != 1 && channel != 3) {
          if (error) *error = QStringLiteral("topics[%1].channel 必须是 1 或 3").arg(index);
          return false;
        }
        spec.cloudChannel = channel == 3;
      }
    } catch (const std::exception& exception) {
      if (error) {
        *error = QStringLiteral("topics[%1] 字段类型错误：%2")
                     .arg(index)
                     .arg(fromStd(exception.what()));
      }
      return false;
    }

    if (spec.tid == 0) {
      if (error) *error = QStringLiteral("topics[%1] tid 不能为 0（0 保留给控制帧）").arg(index);
      return false;
    }
    if (spec.name.empty() || spec.name.front() != '/') {
      if (error) {
        *error = QStringLiteral("topics[%1] name 必须是以 / 开头的绝对话题名").arg(index);
      }
      return false;
    }
    if (spec.rateHz <= 0 || spec.rateHz > 100) {
      if (error) *error = QStringLiteral("topics[%1] rate_hz 必须在 1..100 之间").arg(index);
      return false;
    }
    if (!usedTids.insert(spec.tid).second) {
      if (error) *error = QStringLiteral("topics[%1] tid %2 重复").arg(index).arg(spec.tid);
      return false;
    }
    if (!usedNames.insert(spec.name).second) {
      if (error) *error = QStringLiteral("topics[%1] 话题 %2 重复").arg(index).arg(fromStd(spec.name));
      return false;
    }
    if (spec.cloudChannel && (spec.type != "sensor_msgs/PointCloud2" ||
                              !spec.fields.empty())) {
      if (error) {
        *error = QStringLiteral("topics[%1] 通道 3 需要完整的 sensor_msgs/PointCloud2").arg(index);
      }
      return false;
    }
    if (!validateFieldPaths(spec.fields, error)) {
      if (error) *error = QStringLiteral("topics[%1]：%2").arg(index).arg(*error);
      return false;
    }
    topics_.push_back(std::move(spec));
  }

  if (topics_.empty()) {
    if (error) *error = QStringLiteral("topics 不能为空");
    return false;
  }
  return true;
}

bool TopicTable::loadFromFile(const std::string& path, QString* error) {
  std::ifstream stream(path);
  if (!stream) {
    if (error) *error = QStringLiteral("无法打开配置文件：%1").arg(fromStd(path));
    return false;
  }
  std::ostringstream buffer;
  buffer << stream.rdbuf();
  return loadFromText(buffer.str(), error);
}

std::string TopicTable::toYamlText() const {
  std::ostringstream out;
  out << "# 内嵌总线配置（由设置页生成）\n";
  out << "bus:\n";
  out << "  enabled: " << (config_.enabled ? "true" : "false") << "\n";
  out << "  bind: " << config_.bind << "\n";
  out << "  port: " << config_.port << "\n";
  out << "  max_clients: " << config_.maxClients << "\n";
  out << "  max_frame_bytes: " << config_.maxFrameBytes << "\n";
  out << "  drain_interval_ms: " << config_.drainIntervalMs << "\n";
  out << "  backpressure_bytes: " << config_.backpressureBytes << "\n";
  out << "\n# 点云（PointCloud2）不经过总线：RViz display 直接订阅 ROS 话题。\n";
  out << "\n# 感知桥接 Business 服务在线校验：0=全部 7 个服务在线，1=任一服务在线，2=不检查（调试）。\n";
  out << "perception_service_check_mode: " << config_.perceptionServiceCheckMode << "\n";
  out << "topics:\n";
  for (const auto& spec : topics_) {
    out << "  - {tid: " << spec.tid << ", name: " << spec.name
        << ", type: " << (spec.type.empty() ? std::string("auto") : spec.type)
        << ", rate_hz: " << spec.rateHz
        << ", retain: " << (spec.retain ? "true" : "false")
        << ", enabled: " << (spec.enabled ? "true" : "false");
    if (spec.cloudChannel) out << ", channel: 3";
    if (!spec.fields.empty()) {
      out << ", fields: [";
      for (std::size_t i = 0; i < spec.fields.size(); ++i) {
        if (i != 0) out << ", ";
        out << spec.fields[i];
      }
      out << "]";
    }
    out << "}\n";
  }
  return out.str();
}

const TopicSpec* TopicTable::findByTid(std::uint16_t tid) const {
  for (const auto& spec : topics_) {
    if (spec.tid == tid) return &spec;
  }
  return nullptr;
}

const TopicSpec* TopicTable::findByName(const std::string& name) const {
  for (const auto& spec : topics_) {
    if (spec.name == name) return &spec;
  }
  return nullptr;
}

}  // namespace bus
}  // namespace forklift_nav

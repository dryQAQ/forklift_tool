#include "windows_bus_gateway/topic_table.h"

#include <yaml-cpp/yaml.h>

#include <QSet>
#include <QStringList>

#include <fstream>
#include <sstream>
#include <unordered_set>
#include <utility>

namespace busgw {
namespace {

QString fromStd(const std::string& text) { return QString::fromStdString(text); }

/**
 * @brief 校验标准 IPv4 点分十进制字面量。
 *
 * 只做字面量校验：地址是否属于本机网卡由 gw check 提示，运行期不阻断
 * （DHCP 未就绪、NAT/映射地址都可能暂时不匹配）。
 * 拒绝前导 0（如 192.168.01.5）：那是歧义的八进制写法。
 */
bool isIpv4Literal(const std::string& text) {
  int parts = 0;
  std::size_t index = 0;
  while (true) {
    const std::size_t start = index;
    int value = 0;
    while (index < text.size() && text[index] >= '0' && text[index] <= '9') {
      // 最多 3 位；先判位数再累加，避免超长数字把 int 撑溢出。
      if (index - start >= 3) return false;
      value = value * 10 + (text[index] - '0');
      ++index;
    }
    const std::size_t digits = index - start;
    if (digits == 0) return false;
    if (digits > 1 && text[start] == '0') return false;
    if (value > 255) return false;
    ++parts;
    if (index == text.size()) break;
    if (text[index] != '.' || parts == 4) return false;
    ++index;
  }
  return parts == 4;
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
  // 自身 IP 只用于告知，语法必须严格：写错的地址会误导现场去连一个不存在的端点。
  if (!config.selfIp.empty()) {
    if (!isIpv4Literal(config.selfIp)) {
      if (error) {
        const QString message = QStringLiteral(
            "bus.self_ip 必须是标准 IPv4 点分十进制地址（如 192.168.1.185），当前：%1");
        *error = message.arg(fromStd(config.selfIp));
      }
      return false;
    }
    if (config.selfIp == "0.0.0.0") {
      if (error) *error = QStringLiteral("bus.self_ip 不能是 0.0.0.0：它不是某块网卡的地址");
      return false;
    }
    if (config.selfIp == "255.255.255.255") {
      if (error) *error = QStringLiteral("bus.self_ip 不能是广播地址 255.255.255.255");
      return false;
    }
  }
  // 与设置页保持一致：拒绝特权端口（<1024），普通用户绑定必然失败，
  // 提前在配置校验阶段报错，而不是等到启动时才失败。
  if (config.port < 1024) {
    if (error) *error = QStringLiteral("bus.port 必须在 1024..65535 之间（当前 %1）")
                            .arg(config.port);
    return false;
  }
  if (config.maxClients <= 0 || config.maxClients > 1024) {
    if (error) *error = QStringLiteral("bus.max_clients 必须在 1..1024 之间");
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
  if (config.firstFrameTimeoutMs < 0 || config.firstFrameTimeoutMs > 5000) {
    if (error) *error = QStringLiteral("bus.first_frame_timeout_ms 必须在 0..5000 之间（0=关闭）");
    return false;
  }
  if (config.perceptionServiceCheckMode < 0 || config.perceptionServiceCheckMode > 2) {
    if (error) {
      *error = QStringLiteral(
          "perception_service_check_mode 只能是 0（全部服务）、1（任一服务）或 2（不检查，仅调试）");
    }
    return false;
  }
  const std::size_t kMinChannelBytes = 1024;
  const std::size_t kMaxChannelBytes = 64u * 1024u * 1024u;
  if (config.realtimeBodyBytes < kMinChannelBytes ||
      config.realtimeBodyBytes > kMaxChannelBytes) {
    if (error) *error = QStringLiteral("bus.limits.realtime_body_bytes 必须在 1 KiB..64 MiB 之间");
    return false;
  }
  if (config.fileBodyBytes < kMinChannelBytes || config.fileBodyBytes > kMaxChannelBytes) {
    if (error) *error = QStringLiteral("bus.limits.file_body_bytes 必须在 1 KiB..64 MiB 之间");
    return false;
  }
  if (config.cloudBodyBytes < kMinChannelBytes || config.cloudBodyBytes > kMaxChannelBytes) {
    if (error) *error = QStringLiteral("bus.limits.cloud_body_bytes 必须在 1 KiB..64 MiB 之间");
    return false;
  }
  if (config.realtimeBodyBytes > config.fileBodyBytes ||
      config.fileBodyBytes > config.cloudBodyBytes) {
    if (error) {
      *error = QStringLiteral(
          "bus.limits 必须满足 realtime_body_bytes <= file_body_bytes <= cloud_body_bytes");
    }
    return false;
  }

  // ---- discovery 段（自动发现）----
  const DiscoveryConfig& discovery = config.discovery;
  if (discovery.intervalMs < 200 || discovery.intervalMs > 60000) {
    if (error) *error = QStringLiteral("discovery.interval_ms 必须在 200..60000 之间");
    return false;
  }
  if (discovery.defaultRateHz < 1 || discovery.defaultRateHz > 50) {
    if (error) *error = QStringLiteral("discovery.default_rate_hz 必须在 1..50 之间");
    return false;
  }
  if (discovery.maxTopics < 0 || discovery.maxTopics > 65535) {
    if (error) *error = QStringLiteral("discovery.max_topics 必须为 0（不限）或 1..65535");
    return false;
  }
  if (discovery.idleUnsubscribeMs < 0 || discovery.idleUnsubscribeMs > 600000) {
    if (error) *error = QStringLiteral("discovery.idle_unsubscribe_ms 必须在 0..600000 之间");
    return false;
  }
  if (discovery.budgetFps < 1 || discovery.budgetFps > 10000) {
    if (error) *error = QStringLiteral("discovery.budget_fps 必须在 1..10000 之间");
    return false;
  }
  if (discovery.budgetBytesPerSec < 1024 ||
      discovery.budgetBytesPerSec > 64u * 1024u * 1024u) {
    if (error) *error = QStringLiteral("discovery.budget_bytes_per_s 必须在 1 KiB..64 MiB 之间");
    return false;
  }
  for (const auto& prefix : discovery.allow) {
    if (prefix.empty() || prefix.front() != '/') {
      if (error) *error = QStringLiteral("discovery.allow 中的前缀必须以 / 开头");
      return false;
    }
  }
  for (const auto& prefix : discovery.deny) {
    if (prefix.empty() || prefix.front() != '/') {
      if (error) *error = QStringLiteral("discovery.deny 中的前缀必须以 / 开头");
      return false;
    }
  }

  // ---- topic_allowlist 段（话题通行白名单）----
  // 关闭时运行期不限制话题，因此不校验名单语义；打开后要求名单完整合法。
  const TopicAllowlistConfig& allowlist = config.topicAllowlist;
  if (allowlist.enabled) {
    if (allowlist.topics.empty()) {
      if (error) {
        *error = QStringLiteral("topic_allowlist.enabled=true 时 topic_allowlist.topics 不能为空");
      }
      return false;
    }
    std::unordered_set<std::string> names;
    for (const auto& name : allowlist.topics) {
      if (name.empty() || name.front() != '/' || name.find(' ') != std::string::npos ||
          name.size() > 255) {
        if (error) {
          *error = QStringLiteral(
                       "topic_allowlist.topics 中的条目必须是以 / 开头、无空格的话题名：%1")
                       .arg(fromStd(name));
        }
        return false;
      }
      if (name.find('*') != std::string::npos) {
        if (error) {
          *error = QStringLiteral("topic_allowlist.topics 不支持通配符 *（请写具体话题名）：%1")
                       .arg(fromStd(name));
        }
        return false;
      }
      if (!names.insert(name).second) {
        if (error) {
          *error = QStringLiteral("topic_allowlist.topics 存在重复话题：%1").arg(fromStd(name));
        }
        return false;
      }
    }
  }
  // ---- publish 段（下行白名单）----
  // 只做静态校验：话题名/类型/重复项；数值字段在收到 publish 帧时再校验。
  std::unordered_set<std::string> publishNames;
  for (const auto& spec : config.publishSpecs) {
    if (spec.name.empty() || spec.name.front() != '/' ||
        spec.name.find(' ') != std::string::npos || spec.name.size() > 255) {
      if (error) {
        *error = QStringLiteral("publish 的话题名必须是以 / 开头、无空格的名字：%1")
                     .arg(fromStd(spec.name));
      }
      return false;
    }
    if (!publishNames.insert(spec.name).second) {
      if (error) *error = QStringLiteral("publish 存在重复话题：%1").arg(fromStd(spec.name));
      return false;
    }
    if (spec.type != "std_msgs/String" &&
        spec.type != "geometry_msgs/TwistStamped" &&
        spec.type != "warehouse_msgs/KeyboardControl") {
      if (error) {
        *error = QStringLiteral(
                     "publish 话题 %1 的类型不支持：%2（仅 std_msgs/String、"
                     "geometry_msgs/TwistStamped、warehouse_msgs/KeyboardControl）")
                     .arg(fromStd(spec.name))
                     .arg(fromStd(spec.type));
      }
      return false;
    }
  }
  return true;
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
      if (const YAML::Node node = bus["self_ip"]) {
        // self_ip:（null）与 self_ip: "" 都表示“不指定”。
        config_.selfIp = node.IsNull()
                             ? std::string()
                             : fromStd(node.as<std::string>()).trimmed().toStdString();
      }
      if (const YAML::Node node = bus["port"]) {
        config_.port = static_cast<std::uint16_t>(node.as<unsigned int>());
      }
      if (const YAML::Node node = bus["max_clients"]) config_.maxClients = node.as<int>();
      if (const YAML::Node node = bus["max_frame_bytes"]) {
        config_.maxFrameBytes = static_cast<std::size_t>(node.as<unsigned long long>());
      }
      if (const YAML::Node node = bus["first_frame_timeout_ms"]) {
        config_.firstFrameTimeoutMs = node.as<int>();
      }
      if (const YAML::Node limits = bus["limits"]; limits && limits.IsMap()) {
        if (const YAML::Node node = limits["realtime_body_bytes"]) {
          config_.realtimeBodyBytes = static_cast<std::size_t>(node.as<unsigned long long>());
        }
        if (const YAML::Node node = limits["file_body_bytes"]) {
          config_.fileBodyBytes = static_cast<std::size_t>(node.as<unsigned long long>());
        }
        if (const YAML::Node node = limits["cloud_body_bytes"]) {
          config_.cloudBodyBytes = static_cast<std::size_t>(node.as<unsigned long long>());
        }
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
  // 可选：publish 段声明允许客户端下行发布的话题。
  // 支持纯字符串（std_msgs/String）与映射：
  //   {name: /twist_deploy, type: warehouse_msgs/KeyboardControl, frame_id: base_link}
  if (const YAML::Node publish = root["publish"]; publish && publish.IsSequence()) {
    for (const auto& item : publish) {
      PublishSpec spec;
      try {
        if (item.IsScalar()) {
          spec.name = item.as<std::string>();
        } else if (item.IsMap()) {
          const YAML::Node name = item["name"];
          if (!name) {
            if (error) *error = QStringLiteral("publish 条目缺少 name");
            return false;
          }
          spec.name = name.as<std::string>();
          if (const YAML::Node type = item["type"]) {
            spec.type = type.as<std::string>();
          }
          if (const YAML::Node frameId = item["frame_id"]) {
            const std::string value = frameId.as<std::string>();
            if (!value.empty()) spec.frameId = value;
          }
        } else {
          if (error) *error = QStringLiteral("publish 条目必须是字符串或映射");
          return false;
        }
      } catch (const std::exception&) {
        if (error) *error = QStringLiteral("publish 段存在非法取值");
        return false;
      }
      config_.publishSpecs.push_back(std::move(spec));
    }
  }

  // 可选：signal_config 段——车体上「声光输出 / 业务状态约束」两份 YAML 的路径。
  // 与 bus: 同级（客户端按 pong.content.signal_config 读取，字段名一致）。
  // 这里只做取值与去空白：~/ 展开、成对性、绝对路径由运行期校验，
  // 因为展开结果依赖运行用户的 $HOME，不应绑死在配置文件解析阶段。
  if (const YAML::Node signal = root["signal_config"]; signal && signal.IsMap()) {
    try {
      if (const YAML::Node node = signal["outputs"]) {
        config_.signalOutputs = fromStd(node.as<std::string>()).trimmed().toStdString();
      }
      if (const YAML::Node node = signal["constraints"]) {
        config_.signalConstraints = fromStd(node.as<std::string>()).trimmed().toStdString();
      }
    } catch (const std::exception&) {
      if (error) *error = QStringLiteral("signal_config 段存在非法取值");
      return false;
    }
  }

  // 可选：discovery 段——自动发现/订阅策略；缺省即"开启 + 保守限流"。
  if (const YAML::Node discovery = root["discovery"]; discovery && discovery.IsMap()) {
    try {
      if (const YAML::Node node = discovery["enabled"]) {
        config_.discovery.enabled = node.as<bool>();
      }
      if (const YAML::Node node = discovery["interval_ms"]) {
        config_.discovery.intervalMs = node.as<int>();
      }
      if (const YAML::Node node = discovery["default_rate_hz"]) {
        config_.discovery.defaultRateHz = node.as<int>();
      }
      if (const YAML::Node node = discovery["max_topics"]) {
        config_.discovery.maxTopics = node.as<int>();
      }
      if (const YAML::Node node = discovery["lazy"]) config_.discovery.lazy = node.as<bool>();
      if (const YAML::Node node = discovery["idle_unsubscribe_ms"]) {
        config_.discovery.idleUnsubscribeMs = node.as<int>();
      }
      if (const YAML::Node node = discovery["allow"]) {
        config_.discovery.allow = node.as<std::vector<std::string>>();
      }
      if (const YAML::Node node = discovery["deny"]) {
        config_.discovery.deny = node.as<std::vector<std::string>>();
      }
      if (const YAML::Node node = discovery["deny_types"]) {
        config_.discovery.denyTypes = node.as<std::vector<std::string>>();
      }
      if (const YAML::Node node = discovery["budget_fps"]) {
        config_.discovery.budgetFps = node.as<int>();
      }
      if (const YAML::Node node = discovery["budget_bytes_per_s"]) {
        config_.discovery.budgetBytesPerSec =
            static_cast<std::size_t>(node.as<unsigned long long>());
      }
    } catch (const std::exception&) {
      if (error) *error = QStringLiteral("discovery 段存在非法取值");
      return false;
    }
  }

  // 可选：topic_allowlist 段——话题通行白名单（静态与自动发现都受控）。
  // 与 bus: 同级；关闭时运行期不限制话题，也不校验名单语义；打开后才校验。
  if (const YAML::Node allowlist = root["topic_allowlist"]; allowlist && allowlist.IsMap()) {
    try {
      if (const YAML::Node node = allowlist["enabled"]) {
        config_.topicAllowlist.enabled = node.as<bool>();
      }
      if (const YAML::Node node = allowlist["topics"]; node && !node.IsNull()) {
        config_.topicAllowlist.topics = node.as<std::vector<std::string>>();
      }
    } catch (const std::exception&) {
      if (error) *error = QStringLiteral("topic_allowlist 段存在非法取值");
      return false;
    }
  }

  // 可选：感知桥接 Business 服务在线校验模式（顶层整数，0/1/2；缺省 0=严格全部到位）。
  if (const YAML::Node node = root["perception_service_check_mode"]) {
    try {
      config_.perceptionServiceCheckMode = node.as<int>();
    } catch (const std::exception&) {
      if (error) *error = QStringLiteral("perception_service_check_mode 必须是整数 0/1/2");
      return false;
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
    // 旧车体的静态标定条目没有 channel，按普通话题展开 PointCloud2 会阻塞心跳。
    // 仅迁移这七路，保留其它现场参数和启用开关，不写回车体配置文件。
    static const std::unordered_set<std::string> calibrationTopics{
        "/forklift_perception/debug/bleft/calibration",
        "/forklift_perception/debug/bright/calibration",
        "/forklift_perception/debug/main/calibration",
        "/forklift_perception/debug/top/calibration",
        "/forklift_perception/debug/left/calibration",
        "/forklift_perception/debug/right/calibration",
        "/forklift_perception/debug/points_fused"};
    if (!node["channel"] && calibrationTopics.count(spec.name) &&
        (spec.type == "sensor_msgs/PointCloud2" || spec.type == "auto")) {
      spec.type = "sensor_msgs/PointCloud2";
      spec.cloudChannel = true;
      spec.rateHz = 10;
      spec.retain = false;
      spec.fields.clear();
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
  out << "# 内嵌总线配置（由设置页/工具生成；可直接被 loadFromText 解析）\n";
  out << "bus:\n";
  out << "  enabled: " << (config_.enabled ? "true" : "false") << "\n";
  out << "  bind: " << config_.bind << "\n";
  out << "  self_ip: \"" << config_.selfIp << "\"\n";
  out << "  port: " << config_.port << "\n";
  out << "  max_clients: " << config_.maxClients << "\n";
  out << "  max_frame_bytes: " << config_.maxFrameBytes << "\n";
  out << "  first_frame_timeout_ms: " << config_.firstFrameTimeoutMs << "\n";
  out << "  limits: {realtime_body_bytes: " << config_.realtimeBodyBytes
      << ", file_body_bytes: " << config_.fileBodyBytes
      << ", cloud_body_bytes: " << config_.cloudBodyBytes << "}\n";
  out << "  drain_interval_ms: " << config_.drainIntervalMs << "\n";
  out << "  fs_root: \"" << config_.fsRoot << "\"\n";
  out << "  log_root: " << YAML::Dump(YAML::Node(config_.logRoot)) << "\n";
  out << "  backpressure_bytes: " << config_.backpressureBytes << "\n";

  out << "\n# 感知桥接 Business 服务在线校验：0=全部 7 个服务在线，1=任一服务在线，2=不检查（调试）。\n";
  out << "perception_service_check_mode: " << config_.perceptionServiceCheckMode << "\n";

  out << "\n# 车体配置（声光输出 / 业务状态约束）两份 YAML 在车体上的路径。\n";
  out << "signal_config:\n";
  out << "  outputs: \"" << config_.signalOutputs << "\"\n";
  out << "  constraints: \"" << config_.signalConstraints << "\"\n";

  out << "\n# 自动发现：网关发现并订阅 ROS 话题；客户端用 JSON 列表决定收哪些。\n";
  out << "discovery:\n";
  out << "  enabled: " << (config_.discovery.enabled ? "true" : "false") << "\n";
  out << "  interval_ms: " << config_.discovery.intervalMs << "\n";
  out << "  default_rate_hz: " << config_.discovery.defaultRateHz << "\n";
  out << "  max_topics: " << config_.discovery.maxTopics << "\n";
  out << "  lazy: " << (config_.discovery.lazy ? "true" : "false") << "\n";
  out << "  idle_unsubscribe_ms: " << config_.discovery.idleUnsubscribeMs << "\n";
  out << "  allow: [";
  for (std::size_t i = 0; i < config_.discovery.allow.size(); ++i) {
    if (i != 0) out << ", ";
    out << "\"" << config_.discovery.allow[i] << "\"";
  }
  out << "]\n";
  out << "  deny: [";
  for (std::size_t i = 0; i < config_.discovery.deny.size(); ++i) {
    if (i != 0) out << ", ";
    out << "\"" << config_.discovery.deny[i] << "\"";
  }
  out << "]\n";
  out << "  deny_types: [";
  for (std::size_t i = 0; i < config_.discovery.denyTypes.size(); ++i) {
    if (i != 0) out << ", ";
    out << "\"" << config_.discovery.denyTypes[i] << "\"";
  }
  out << "]\n";
  out << "  budget_fps: " << config_.discovery.budgetFps << "\n";
  out << "  budget_bytes_per_s: " << config_.discovery.budgetBytesPerSec << "\n";

  out << "\n# 点云默认不经总线（单帧上限 / deny_types）；外部点云走 /ant_ui/pointcloud 文件模式。\n";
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

  out << "\n# 话题通行白名单：enabled=true 时只允许 topics 名单中的上行话题通过。\n";
  out << "topic_allowlist:\n";
  out << "  enabled: " << (config_.topicAllowlist.enabled ? "true" : "false") << "\n";
  out << "  topics: [";
  for (std::size_t i = 0; i < config_.topicAllowlist.topics.size(); ++i) {
    if (i != 0) out << ", ";
    out << "\"" << config_.topicAllowlist.topics[i] << "\"";
  }
  out << "]\n";

  out << "\n# 允许客户端下行发布的话题（String / TwistStamped / KeyboardControl）。\n";
  if (config_.publishSpecs.empty()) {
    out << "publish: []\n";
  } else {
    out << "publish:\n";
    for (const auto& spec : config_.publishSpecs) {
      if (spec.type == "std_msgs/String") {
        out << "  - " << spec.name << "\n";
      } else {
        out << "  - {name: " << spec.name << ", type: " << spec.type;
        if (!spec.frameId.empty()) out << ", frame_id: " << spec.frameId;
        out << "}\n";
      }
    }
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

}  // namespace busgw

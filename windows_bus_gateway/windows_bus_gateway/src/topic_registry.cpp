#include "windows_bus_gateway/topic_registry.h"

#include <algorithm>

namespace busgw {
namespace {

/** @brief 前缀匹配：/task/ 命中 /task/a，但不命中 /taskx。 */
bool prefixMatches(const std::string& name, const std::string& prefix) {
  if (prefix.empty()) return true;
  if (name.compare(0, prefix.size(), prefix) != 0) return false;
  if (name.size() == prefix.size()) return true;
  if (prefix.back() == '/') return true;
  return name[prefix.size()] == '/';
}

bool containsType(const std::vector<std::string>& types, const std::string& type) {
  if (type.empty()) return false;
  return std::find(types.begin(), types.end(), type) != types.end();
}

}  // namespace

TopicRegistry::TopicRegistry() = default;

void TopicRegistry::reset(const std::vector<TopicSpec>& staticSpecs,
                          const DiscoveryConfig& discovery,
                          const TopicAllowlistConfig& allowlist) {
  discovery_ = discovery;
  allowlist_ = allowlist;
  staticSpecs_.clear();
  staticNames_.clear();
  staticTids_.clear();
  dynamic_.clear();
  dynamicTids_.clear();
  catalog_.clear();
  removed_.clear();
  downlinkNames_.clear();
  nextTid_ = 1000;

  for (const auto& spec : staticSpecs) {
    if (!spec.enabled) continue;
    // 被白名单挡掉的静态话题不进入目录：既不建槽，也不在 pong 里出现。
    if (!allowlist_.allows(spec.name)) continue;
    staticSpecs_.push_back(spec);
    staticNames_.insert(spec.name);
    staticTids_.insert(spec.tid);
  }
  rebuildCatalog();
  bumpRevision();
}

bool TopicRegistry::allowed(const std::string& name, const std::string& type,
                            std::string* reason) const {
  return allowedByPolicy(name, type, reason);
}

void TopicRegistry::setDownlinkTopics(const std::vector<std::string>& names) {
  downlinkNames_.clear();
  for (const auto& name : names) {
    if (!name.empty()) downlinkNames_.insert(name);
  }
}

bool TopicRegistry::allowedByPolicy(const std::string& name, const std::string& type,
                                    std::string* reason) const {
  if (name.empty() || name.front() != '/') {
    if (reason) *reason = "bad-topic";
    return false;
  }
  if (name.size() > 255 || name.find(' ') != std::string::npos) {
    if (reason) *reason = "bad-topic";
    return false;
  }
  // 网关自己 advertise 的下行话题不能被自动发现成上行话题（否则订阅自己）。
  if (downlinkNames_.count(name) != 0) {
    if (reason) *reason = "downlink-topic";
    return false;
  }
  // 全局通行白名单先于自动发现策略：关闭时恒为 true，不影响旧行为。
  if (!allowlist_.allows(name)) {
    if (reason) *reason = "not-allowed";
    return false;
  }
  if (!discovery_.enabled) {
    if (reason) *reason = "discovery-disabled";
    return false;
  }
  for (const auto& prefix : discovery_.deny) {
    if (prefixMatches(name, prefix)) {
      if (reason) *reason = "not-allowed";
      return false;
    }
  }
  if (!discovery_.allow.empty()) {
    bool hit = false;
    for (const auto& prefix : discovery_.allow) {
      if (prefixMatches(name, prefix)) {
        hit = true;
        break;
      }
    }
    if (!hit) {
      if (reason) *reason = "not-allowed";
      return false;
    }
  }
  if (containsType(discovery_.denyTypes, type)) {
    if (reason) *reason = "blocked-type";
    return false;
  }
  return true;
}

bool TopicRegistry::tidInUse(std::uint16_t tid) const {
  if (tid == 0) return true;
  return staticTids_.count(tid) != 0 || dynamicTids_.count(tid) != 0;
}

bool TopicRegistry::assign(const std::string& name, const std::string& type,
                           std::uint16_t* tid, std::string* error) {
  if (tid == nullptr) return false;

  for (const auto& spec : staticSpecs_) {
    if (spec.name == name) {
      *tid = spec.tid;
      return true;
    }
  }

  const auto it = dynamic_.find(name);
  if (it != dynamic_.end()) {
    *tid = it->second.tid;
    return true;
  }

  if (discovery_.maxTopics > 0 &&
      static_cast<int>(dynamic_.size()) >= discovery_.maxTopics) {
    if (error) *error = "too-many-topics";
    return false;
  }

  // 动态 tid 从 1000 起找空闲，到 65535 后回绕。
  constexpr std::uint16_t kFirst = 1000;
  std::uint16_t candidate = nextTid_ < kFirst ? kFirst : nextTid_;
  std::uint16_t found = 0;
  for (std::uint32_t step = 0; step < 65536; ++step) {
    if (!tidInUse(candidate) && candidate >= kFirst) {
      found = candidate;
      break;
    }
    candidate = (candidate == 65535) ? kFirst : static_cast<std::uint16_t>(candidate + 1);
  }
  if (found == 0) {
    if (error) *error = "tid-exhausted";
    return false;
  }

  nextTid_ = (found == 65535) ? kFirst : static_cast<std::uint16_t>(found + 1);
  DynamicTopic topic;
  topic.entry = CatalogEntry{name, type};
  topic.tid = found;
  dynamic_.emplace(name, topic);
  dynamicTids_.insert(found);
  *tid = found;
  rebuildCatalog();
  bumpRevision();
  return true;
}

void TopicRegistry::pin(const std::string& name) {
  const auto it = dynamic_.find(name);
  if (it != dynamic_.end()) it->second.pinned = true;
}

void TopicRegistry::release(const std::string& name) {
  if (isStatic(name)) return;
  const auto it = dynamic_.find(name);
  if (it == dynamic_.end()) return;
  dynamicTids_.erase(it->second.tid);
  dynamic_.erase(it);
  rebuildCatalog();
  bumpRevision();
}

void TopicRegistry::clearDynamic() {
  dynamic_.clear();
  dynamicTids_.clear();
  rebuildCatalog();
  bumpRevision();
}

std::vector<CatalogEntry> TopicRegistry::update(const std::vector<CatalogEntry>& published) {
  std::vector<CatalogEntry> added;
  std::set<std::string> seen;
  bool changed = false;

  for (const auto& entry : published) {
    std::string reason;
    if (!allowedByPolicy(entry.name, entry.type, &reason)) continue;
    if (isStatic(entry.name)) continue;
    seen.insert(entry.name);

    auto it = dynamic_.find(entry.name);
    if (it != dynamic_.end()) {
      if (it->second.entry.type != entry.type) {
        it->second.entry.type = entry.type;
        changed = true;
      }
      continue;
    }
    if (discovery_.maxTopics > 0 &&
        static_cast<int>(dynamic_.size()) >= discovery_.maxTopics) {
      continue;  // 超上限：跳过新话题，已订阅的不受影响
    }
    std::uint16_t tid = 0;
    std::string error;
    if (!assign(entry.name, entry.type, &tid, &error)) {
      continue;
    }
    added.push_back(CatalogEntry{entry.name, entry.type});
  }

  removed_.clear();
  for (auto it = dynamic_.begin(); it != dynamic_.end();) {
    if (seen.count(it->first) == 0 && !it->second.pinned) {
      removed_.push_back(it->first);
      dynamicTids_.erase(it->second.tid);
      it = dynamic_.erase(it);
      changed = true;
    } else {
      ++it;
    }
  }
  if (changed) {
    rebuildCatalog();
    bumpRevision();
  }
  return added;
}

std::vector<std::string> TopicRegistry::takeRemoved() {
  std::vector<std::string> out;
  out.swap(removed_);
  return out;
}

bool TopicRegistry::isStatic(const std::string& name) const {
  return staticNames_.count(name) != 0;
}

std::uint16_t TopicRegistry::tidOf(const std::string& name) const {
  for (const auto& spec : staticSpecs_) {
    if (spec.name == name) return spec.tid;
  }
  const auto it = dynamic_.find(name);
  return it != dynamic_.end() ? it->second.tid : 0;
}

void TopicRegistry::rebuildCatalog() {
  catalog_.clear();
  for (const auto& spec : staticSpecs_) {
    catalog_.push_back(CatalogEntry{spec.name, spec.type});
  }
  for (const auto& item : dynamic_) {
    catalog_.push_back(item.second.entry);
  }
}

bool TopicRegistry::isPattern(const std::string& entry) {
  return !entry.empty() && entry.back() == '*';
}

bool TopicRegistry::validatePattern(const std::string& entry, std::string* error) {
  if (entry.empty()) {
    if (error) *error = "empty";
    return false;
  }
  if (entry.front() != '/') {
    if (error) *error = "topic must start with /";
    return false;
  }
  if (entry.find("..") != std::string::npos || entry.find(' ') != std::string::npos) {
    if (error) *error = "invalid characters";
    return false;
  }
  const std::size_t star = entry.find('*');
  if (star == std::string::npos) return true;
  if (entry.find('*', star + 1) != std::string::npos) {
    if (error) *error = "only one * is allowed";
    return false;
  }
  if (star != entry.size() - 1) {
    if (error) *error = "* must be at the end";
    return false;
  }
  if (star == 0 || entry[star - 1] != '/') {
    if (error) *error = "pattern must end with / before * (e.g. /task/*)";
    return false;
  }
  return true;
}

bool TopicRegistry::matchesAny(const std::string& name,
                               const std::vector<std::string>& patterns) {
  for (const auto& entry : patterns) {
    if (isPattern(entry)) {
      const std::string prefix = entry.substr(0, entry.size() - 1);
      if (prefix.empty() || name.compare(0, prefix.size(), prefix) == 0) return true;
      continue;
    }
    if (name == entry) return true;
  }
  return false;
}

}  // namespace busgw

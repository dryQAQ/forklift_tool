/**
 * @file topic_registry.h
 * @brief 自动发现的话题目录：策略过滤、tid 分配、目录差分
 *
 * 只做纯逻辑（不依赖 ROS、不订阅），因此可以脱离 roscore 单测。
 * BusRuntime 负责把这里的结果落到 TopicSlot 与 RosBridge。
 */
#ifndef WINDOWS_BUS_GATEWAY_TOPIC_REGISTRY_H
#define WINDOWS_BUS_GATEWAY_TOPIC_REGISTRY_H

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "windows_bus_gateway/topic_spec.h"

namespace busgw {

/** @brief 目录里的一条：话题名 + 消息类型。 */
struct CatalogEntry {
  std::string name;
  std::string type;
};

class TopicRegistry {
 public:
  TopicRegistry();

  /** @brief 配置生效时重置：静态话题按 allowlist 过滤，动态话题全部清空。 */
  void reset(const std::vector<TopicSpec>& staticSpecs, const DiscoveryConfig& discovery,
             const TopicAllowlistConfig& allowlist = {});

  /**
   * @brief 登记只用于下行发布的话题名，自动发现不再把它们当上行话题。
   *
   * 网关自己 advertise 的 `/twist_deploy` 等话题会被 ROS master 看到；
   * 若不在发现阶段排除，网关会订阅自己发布的消息，造成无意义的回声流量。
   */
  void setDownlinkTopics(const std::vector<std::string>& names);

  const DiscoveryConfig& discovery() const { return discovery_; }

  /** @brief 名字/类型是否允许被网关接收；reason 返回拒绝原因（可空）。 */
  bool allowed(const std::string& name, const std::string& type, std::string* reason) const;

  /**
   * @brief 用 master 的最新目录刷新。
   * @param published master 返回的已发布话题（name/type）
   * @return 本次新增、且已经分到 tid 的动态话题
   */
  std::vector<CatalogEntry> update(const std::vector<CatalogEntry>& published);

  /** @brief 取走上一轮 update 判定消失的动态话题名（同时释放其 tid）。 */
  std::vector<std::string> takeRemoved();

  /** @brief 给动态话题分配 tid；已分配则返回原 tid。 */
  bool assign(const std::string& name, const std::string& type, std::uint16_t* tid,
              std::string* error);

  /** @brief 释放一个动态话题（不改变目录，目录由 update 维护）。 */
  void release(const std::string& name);

  /**
   * @brief 钉住一个动态话题：客户端点名要的话题即使暂时没有发布者，
   *        也不能在下一轮目录刷新里被当成"已消失"删掉。
   */
  void pin(const std::string& name);

  void clearDynamic();

  bool isStatic(const std::string& name) const;
  /** @brief 静态或动态话题的 tid；找不到返回 0。 */
  std::uint16_t tidOf(const std::string& name) const;
  std::size_t dynamicCount() const { return dynamic_.size(); }
  std::uint64_t revision() const { return revision_; }
  const std::vector<CatalogEntry>& catalog() const { return catalog_; }

  /** @brief 名单条目是否是前缀模式（尾部 '*'）。 */
  static bool isPattern(const std::string& entry);
  /** @brief 校验客户端条目：精确名，或 `/x/` 后接 `*` 的前缀模式。 */
  static bool validatePattern(const std::string& entry, std::string* error);
  /** @brief 名字是否命中任一模式（精确比较或前缀）。 */
  static bool matchesAny(const std::string& name, const std::vector<std::string>& patterns);

 private:
  struct DynamicTopic {
    CatalogEntry entry;
    std::uint16_t tid{0};
    bool pinned{false};  // 客户端点名要的：目录里暂时没有也保留
  };

  bool allowedByPolicy(const std::string& name, const std::string& type,
                       std::string* reason) const;
  void rebuildCatalog();
  void bumpRevision() { ++revision_; }
  bool tidInUse(std::uint16_t tid) const;

  DiscoveryConfig discovery_;
  TopicAllowlistConfig allowlist_;
  std::set<std::string> downlinkNames_;
  std::vector<TopicSpec> staticSpecs_;
  std::set<std::string> staticNames_;
  std::set<std::uint16_t> staticTids_;
  std::map<std::string, DynamicTopic> dynamic_;
  std::set<std::uint16_t> dynamicTids_;
  std::vector<CatalogEntry> catalog_;
  std::vector<std::string> removed_;
  std::uint16_t nextTid_{1000};
  std::uint64_t revision_{0};
};

}  // namespace busgw

#endif  // WINDOWS_BUS_GATEWAY_TOPIC_REGISTRY_H

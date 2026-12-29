/**
 * @file topic_slot.h
 * @brief 每话题只保留最新值，并按频率节流
 */
#ifndef FORKLIFT_NAV_DEPLOY_BUS_TOPIC_SLOT_H
#define FORKLIFT_NAV_DEPLOY_BUS_TOPIC_SLOT_H

#include <cstdint>
#include <mutex>
#include <string>

#include "forklift_nav_deploy/bus/topic_spec.h"

namespace forklift_nav {
namespace bus {

/** @brief 内部快照标记：snapshot() 通过 flags 返回，不参与线缆编码。 */
constexpr std::uint8_t kFlagRetain = 0x04;

class TopicSlot {
 public:
  void configure(const TopicSpec& spec);
  const TopicSpec& spec() const { return spec_; }

  /** @brief 覆盖最新值；payload 为已编码的 JSON 文本。 */
  void update(std::string payload);

  bool hasValue() const;

  /**
   * @brief 到达推送时刻则取走当前值。
   * @param nowNs 单调时钟纳秒
   * @return true 表示 payload/seq/flags 有效
   */
  bool poll(std::int64_t nowNs, std::int64_t periodNs, std::string* payload,
            std::uint32_t* seq, std::uint8_t* flags);

  /** @brief 取最新值快照（不改 seq、不影响节流）；当前网关未使用首帧回放。 */
  bool snapshot(std::string* payload, std::uint32_t* seq, std::uint8_t* flags) const;

  std::uint32_t lastSeq() const;
  std::uint64_t publishedCount() const;

  /** @brief 最近一次收到数据的墙上时钟毫秒；未收到返回 0。 */
  std::int64_t lastUpdateMs() const;

  /** @brief 最新 payload 的字节数；未收到返回 0。 */
  std::size_t lastBytes() const;

  /** @brief 复制最新 payload 原文，供设置页“查看”展示。 */
  bool latestPayload(std::string* out) const;

 private:
  mutable std::mutex mutex_;
  TopicSpec spec_;
  std::string latest_;
  bool hasValue_{false};
  bool hasUnpublishedValue_{false};
  std::uint32_t seq_{0};
  std::uint64_t published_{0};
  std::int64_t lastPublishNs_{0};
  bool hasPublished_{false};
  std::int64_t lastUpdateMs_{0};
};

}  // namespace bus
}  // namespace forklift_nav

#endif  // FORKLIFT_NAV_DEPLOY_BUS_TOPIC_SLOT_H

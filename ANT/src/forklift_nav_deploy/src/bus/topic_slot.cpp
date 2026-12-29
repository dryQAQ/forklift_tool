#include "forklift_nav_deploy/bus/topic_slot.h"

#include <QDateTime>

namespace forklift_nav {
namespace bus {

void TopicSlot::configure(const TopicSpec& spec) {
  std::lock_guard<std::mutex> lock(mutex_);
  spec_ = spec;
  latest_.clear();
  hasValue_ = false;
  hasUnpublishedValue_ = false;
  seq_ = 0;
  published_ = 0;
  lastPublishNs_ = 0;
  hasPublished_ = false;
  lastUpdateMs_ = 0;
}

void TopicSlot::update(std::string payload) {
  std::lock_guard<std::mutex> lock(mutex_);
  latest_ = std::move(payload);
  hasValue_ = true;
  hasUnpublishedValue_ = true;
  lastUpdateMs_ = static_cast<std::int64_t>(QDateTime::currentMSecsSinceEpoch());
}

bool TopicSlot::hasValue() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return hasValue_;
}

bool TopicSlot::poll(std::int64_t nowNs, std::int64_t periodNs, std::string* payload,
                     std::uint32_t* seq, std::uint8_t* flags) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (!hasValue_ || (spec_.cloudChannel && !hasUnpublishedValue_)) return false;
  if (hasPublished_ && periodNs > 0 && nowNs - lastPublishNs_ < periodNs) return false;

  if (payload != nullptr) *payload = latest_;
  ++seq_;
  if (seq == 0) seq_ = 1;  // 0 保留给“尚无数据”，避免回绕后客户端误判
  ++published_;
  hasUnpublishedValue_ = false;
  lastPublishNs_ = nowNs;
  hasPublished_ = true;
  if (seq != nullptr) *seq = seq_;
  if (flags != nullptr) *flags = 0;  // 信封不带 flags；保留参数供测试与后续快照区分
  return true;
}

bool TopicSlot::snapshot(std::string* payload, std::uint32_t* seq,
                         std::uint8_t* flags) const {
  std::lock_guard<std::mutex> lock(mutex_);
  if (!hasValue_) return false;
  if (payload != nullptr) *payload = latest_;
  if (seq != nullptr) *seq = seq_;
  if (flags != nullptr) *flags = kFlagRetain;
  return true;
}

std::uint32_t TopicSlot::lastSeq() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return seq_;
}

std::uint64_t TopicSlot::publishedCount() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return published_;
}

std::int64_t TopicSlot::lastUpdateMs() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return lastUpdateMs_;
}

std::size_t TopicSlot::lastBytes() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return latest_.size();
}

bool TopicSlot::latestPayload(std::string* out) const {
  std::lock_guard<std::mutex> lock(mutex_);
  if (!hasValue_) return false;
  if (out != nullptr) *out = latest_;
  return true;
}

}  // namespace bus
}  // namespace forklift_nav

/**
 * @file request_id.h
 * @brief 文件服务 request_id 分配器。
 *
 * 旧实现用 QDateTime::currentMSecsSinceEpoch() 拼 request_id，同一毫秒内并发
 * 请求会撞号；v2 三连接/并行文件服务必须使用原子分配器。
 *
 * 取值限制在 1..INT32_MAX，便于网关用 QJsonValue::toInt() 读取；回绕后从头
 * 分配。实际现场远达不到 21 亿次请求，回绕只保证不死锁/不返回 0。
 */
#ifndef ANT_UI_PROTOCOL_REQUEST_ID_H
#define ANT_UI_PROTOCOL_REQUEST_ID_H

#include <atomic>
#include <cstdint>

namespace ant_ui
{
namespace protocol
{

constexpr std::uint32_t kMaxRequestId = 0x7FFFFFFFu;

inline std::uint32_t nextRequestId()
{
  static std::atomic<std::uint32_t> counter{1};
  std::uint32_t id = counter.fetch_add(1, std::memory_order_relaxed);
  if (id == 0 || id > kMaxRequestId)
  {
    counter.store(2, std::memory_order_relaxed);
    id = 1;
  }
  return id;
}

}  // namespace protocol
}  // namespace ant_ui

#endif  // ANT_UI_PROTOCOL_REQUEST_ID_H

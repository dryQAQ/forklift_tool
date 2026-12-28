/**
 * @file frame.h
 * @brief 总线 TCP 帧编解码：v1 8 字节头 / v2 16 字节头 + JSON body
 *
 * 默认标准是 v2（16 字节头）；v1（8 字节头）仅作旧客户端兼容保留。
 *
 * v1:
 *   0..1 magic AA 55 | 2..5 length(uint32 BE) | 6..7 reserved(uint16)
 * v2:
 *   0..1 magic AA 55 | 2..5 length(uint32 BE) | 6 channel(1B) | 7..15 全 0
 *
 * 同端口按首帧判定：byte6 == 0 = v1，byte6 ∈ {1,2,3} = v2。
 * 一条连接只允许一种版本/通道；切换由上层（BusRuntime）拒绝。
 *
 * body 结构（统一信封）：
 *   {"topic":"/x","op":"publish",
 *    "msg_type":"pkg/Type","content":{...}}
 */
#ifndef WINDOWS_BUS_GATEWAY_FRAME_H
#define WINDOWS_BUS_GATEWAY_FRAME_H

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

namespace busgw {

constexpr std::uint8_t kMagic = 0xAA;   // 帧头识别第 1 字节
constexpr std::uint8_t kMagic2 = 0x55;  // 帧头识别第 2 字节
constexpr std::size_t kHeaderSizeV1 = 8;
constexpr std::size_t kHeaderSizeV2 = 16;
/** v1 兼容常量：旧代码/测试默认使用 8 字节头。 */
constexpr std::size_t kHeaderSize = kHeaderSizeV1;
constexpr std::size_t kDefaultMaxFrameBytes = 4u * 1024u * 1024u;

/** @brief v2 各通道默认单帧 body 上限（与 ant_ui 的 limits 默认值一致）。 */
constexpr std::size_t kMaxRealtimeBodyBytes = 64u * 1024u;
constexpr std::size_t kMaxFileBodyBytes = 1024u * 1024u;
constexpr std::size_t kMaxCloudBodyBytes = 4u * 1024u * 1024u;

enum class ProtocolVersion : std::uint8_t {
  V1 = 1,
  V2 = 2,
};

enum class Channel : std::uint8_t {
  None = 0,
  Realtime = 1,
  File = 2,
  Cloud = 3,
};

inline bool isValidChannel(Channel channel) {
  return channel == Channel::Realtime || channel == Channel::File ||
         channel == Channel::Cloud;
}

inline std::size_t maxBodyBytesForChannel(Channel channel) {
  switch (channel) {
    case Channel::Realtime: return kMaxRealtimeBodyBytes;
    case Channel::File: return kMaxFileBodyBytes;
    case Channel::Cloud: return kMaxCloudBodyBytes;
    default: return kDefaultMaxFrameBytes;
  }
}

/** @brief 一帧的版本/通道信息；v1 的 channel 恒为 None。 */
struct FrameMeta {
  ProtocolVersion version{ProtocolVersion::V1};
  Channel channel{Channel::None};
};

/**
 * @brief 按 v1 协议拼一整帧（8 字节头 + body）。
 *
 * reserved 恒为 0；长度只统计 body。
 */
std::string encodeFrame(std::string_view body);

/**
 * @brief 按 v2 协议拼一整帧（16 字节头 + body）。
 *
 * 帧头：AA 55 | body_length(uint32 BE) | channel(1B) | 9 字节全 0。
 * channel 非法时返回空串。
 */
std::string encodeFrameV2(std::string_view body, Channel channel);

/**
 * @brief 从 TCP 字节流中切出完整帧。
 *
 * 首次 feed 自动判定 v1/v2，之后固定版本（一连接只允许一种版本）。
 * 支持粘包/半包：每次 feed 可能产出 0..N 帧。magic 失配时向后寻找下一个
 * AA 55 双字节重新对齐，避免一次错位导致永久失步。
 *
 * 单帧上限：v1 用 maxFrameBytes；v2 用各 channel 上限（可经
 * setChannelLimits 覆盖）。超限返回 false，调用方应断开连接。
 */
class FrameReader {
 public:
  using Handler = std::function<void(const FrameMeta&, std::string_view body)>;

  void setMaxFrameBytes(std::size_t bytes);
  std::size_t maxFrameBytes() const { return maxFrameBytes_; }

  /** @brief 覆盖 v2 三通道的单帧 body 上限；0 表示沿用默认常量。 */
  void setChannelLimits(std::size_t realtimeBytes, std::size_t fileBytes,
                        std::size_t cloudBytes);
  std::size_t channelLimit(Channel channel) const;

  /** @brief 显式指定版本（测试/已协商连接）；不调用则按首帧自动判定。 */
  void setVersion(ProtocolVersion version);
  ProtocolVersion version() const { return version_; }
  bool versionKnown() const { return versionKnown_; }

  /**
   * @return false 表示不可恢复错误（帧超限/非法通道/预留非 0），调用方应断开连接；
   *         error 返回错误码字符串。
   */
  bool feed(const char* data, std::size_t size, const Handler& handler,
            std::string* error);

  std::size_t bufferedBytes() const { return buffer_.size() - offset_; }
  void reset();

 private:
  void compact();

  std::string buffer_;
  std::size_t offset_{0};
  std::size_t maxFrameBytes_{kDefaultMaxFrameBytes};
  std::size_t realtimeLimit_{kMaxRealtimeBodyBytes};
  std::size_t fileLimit_{kMaxFileBodyBytes};
  std::size_t cloudLimit_{kMaxCloudBodyBytes};
  ProtocolVersion version_{ProtocolVersion::V1};
  bool versionKnown_{false};
};

}  // namespace busgw

#endif  // WINDOWS_BUS_GATEWAY_FRAME_H

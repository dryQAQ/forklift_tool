/**
 * @file frame.h
 * @brief 总线 TCP 帧编解码：v1 8 字节头 / v2 16 字节头 + JSON body
 *
 * v1:
 *   0..1 magic AA 55 | 2..5 length(uint32) | 6..7 reserved(uint16)
 * v2:
 *   0..1 magic AA 55 | 2..5 length(uint32) | 6 channel(1B) | 7..15 全 0
 *
 * 同端口按首帧 byte6 判定：0 = v1，1/2/3 = v2。一连接只允许一种版本。
 */
#ifndef FORKLIFT_NAV_DEPLOY_BUS_FRAME_H
#define FORKLIFT_NAV_DEPLOY_BUS_FRAME_H

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

namespace forklift_nav {
namespace bus {

constexpr std::uint8_t kMagic = 0xAA;
constexpr std::uint8_t kMagic2 = 0x55;
constexpr std::size_t kHeaderSizeV1 = 8;
constexpr std::size_t kHeaderSizeV2 = 16;
constexpr std::size_t kHeaderSize = kHeaderSizeV1;
constexpr std::size_t kDefaultMaxFrameBytes = 4u * 1024u * 1024u;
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

struct FrameMeta {
  ProtocolVersion version{ProtocolVersion::V1};
  Channel channel{Channel::None};
};

/** @brief v1 编码（8 字节头，reserved 恒 0）。 */
std::string encodeFrame(std::string_view body);
/** @brief v2 编码（16 字节头；channel 非法返回空串）。 */
std::string encodeFrameV2(std::string_view body, Channel channel);

/**
 * @brief 从 TCP 字节流中切出完整帧。
 *
 * 首次 feed 自动判定 v1/v2；之后固定版本。magic 失配时向后寻找 AA 55 重同步。
 */
class FrameReader {
 public:
  using Handler = std::function<void(const FrameMeta&, std::string_view body)>;

  void setMaxFrameBytes(std::size_t bytes);
  std::size_t maxFrameBytes() const { return maxFrameBytes_; }

  /** @brief 显式指定版本（测试/已协商连接）；不调用则首帧自动判定。 */
  void setVersion(ProtocolVersion version);
  ProtocolVersion version() const { return version_; }
  bool versionKnown() const { return versionKnown_; }

  bool feed(const char* data, std::size_t size, const Handler& handler,
            std::string* error);

  std::size_t bufferedBytes() const { return buffer_.size() - offset_; }
  void reset();

 private:
  void compact();

  std::string buffer_;
  std::size_t offset_{0};
  std::size_t maxFrameBytes_{kDefaultMaxFrameBytes};
  ProtocolVersion version_{ProtocolVersion::V1};
  bool versionKnown_{false};
};

}  // namespace bus
}  // namespace forklift_nav

#endif  // FORKLIFT_NAV_DEPLOY_BUS_FRAME_H

/**
 * @file frame_codec.h
 * @brief 协议 v1 帧编解码：8 字节头 + JSON body
 *
 * 帧头（大端）：
 *   0..1  magic   = 0xAA 0x55（帧头识别 2 字节）
 *   2..5  length  = body 字节数，uint32
 *   6..7  reserved= 预留字段，uint16
 *
 * length 只统计 body，不含 8 字节头。
 */
#ifndef ANT_UI_PROTOCOL_FRAME_CODEC_H
#define ANT_UI_PROTOCOL_FRAME_CODEC_H

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

namespace ant_ui
{
namespace protocol
{

constexpr std::uint8_t kMagic0 = 0xAA;
constexpr std::uint8_t kMagic1 = 0x55;
constexpr std::size_t kHeaderSizeV1 = 8;
constexpr std::size_t kHeaderSizeV2 = 16;
/** v1 兼容常量：旧代码/测试默认使用 8 字节头。 */
constexpr std::size_t kHeaderSize = kHeaderSizeV1;
constexpr std::size_t kDefaultMaxBodyBytes = 4u * 1024u * 1024u;
constexpr std::size_t kMaxRealtimeBodyBytes = 64u * 1024u;
constexpr std::size_t kMaxFileBodyBytes = 1024u * 1024u;
constexpr std::size_t kMaxCloudBodyBytes = 4u * 1024u * 1024u;

enum class ProtocolVersion : std::uint8_t
{
  V1 = 1,
  V2 = 2,
};

enum class Channel : std::uint8_t
{
  None = 0,
  Realtime = 1,
  File = 2,
  Cloud = 3,
};

inline bool isValidChannel(Channel channel)
{
  return channel == Channel::Realtime || channel == Channel::File || channel == Channel::Cloud;
}

inline std::size_t maxBodyBytesForChannel(Channel channel)
{
  switch (channel)
  {
    case Channel::Realtime: return kMaxRealtimeBodyBytes;
    case Channel::File: return kMaxFileBodyBytes;
    case Channel::Cloud: return kMaxCloudBodyBytes;
    default: return kDefaultMaxBodyBytes;
  }
}

struct Frame
{
  /** 整帧原始字节：帧头 + body，供“原始数据”视图使用。 */
  std::string raw;
  std::string body;
  std::uint16_t reserved{0};
  int frameBytes{0};
  ProtocolVersion version{ProtocolVersion::V1};
  Channel channel{Channel::None};
};

/** @brief 按 v1 协议拼一整帧（8 字节头 + body）。 */
std::string encodeFrame(const std::string& body, std::uint16_t reserved = 0);

/**
 * @brief 按 v2 协议拼一整帧（16 字节头 + body）。
 *
 * 帧头：AA 55 | body_length(uint32 BE) | channel(1B) | 9 字节全 0。
 * channel 非法时返回空串。
 */
std::string encodeFrameV2(const std::string& body, Channel channel);

/**
 * @brief 根据首帧前 8/16 字节判断 v1/v2。
 *
 * v1：byte6 == 0（byte7 为 v1 reserved，忽略）；
 * v2：byte6 ∈ {1,2,3}，且 size >= 16 时 byte7..15 必须为 0。
 *
 * @return false 表示无法判断或非法；error 给出原因。
 */
bool detectProtocolVersion(const unsigned char* header, std::size_t size,
                           ProtocolVersion* version, std::string* error = nullptr);

/**
 * @brief 从 TCP 字节流中切出完整帧。
 *
 * 支持半包、粘包与丢字节后的重新同步；body 超过上限时返回 false 并写入
 * error="PAYLOAD_TOO_LARGE"，调用方应断开连接。
 */
class FrameDecoder
{
public:
  using Handler = std::function<void(const Frame&)>;
  // 可选点云快路径。body 指针仅在回调期间有效。
  using CloudHandler = std::function<void(const char* body, std::size_t length)>;

  explicit FrameDecoder(std::size_t maxBodyBytes = kDefaultMaxBodyBytes);

  /**
   * @brief 设置本连接使用的协议版本。
   *
   * 一连接只允许一种版本；切换版本会清空未消费缓冲，避免把两种头混在一起。
   */
  void setVersion(ProtocolVersion version);
  ProtocolVersion version() const { return version_; }

  bool feed(const char* data, std::size_t size, const Handler& handler, std::string* error,
            const CloudHandler& onCloud = {});

  std::size_t bufferedBytes() const { return buffer_.size() - offset_; }
  std::size_t maxBodyBytes() const { return maxBodyBytes_; }
  void reset();

private:
  void compact();

  std::string buffer_;
  std::size_t offset_{0};
  std::size_t maxBodyBytes_{kDefaultMaxBodyBytes};
  ProtocolVersion version_{ProtocolVersion::V1};
};

}  // namespace protocol
}  // namespace ant_ui

#endif  // ANT_UI_PROTOCOL_FRAME_CODEC_H

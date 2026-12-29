#include "ant_ui/protocol/frame_codec.h"

#include <cstring>

namespace ant_ui
{
namespace protocol
{
namespace
{

std::uint32_t readBigEndian32(const std::uint8_t* p)
{
  return (static_cast<std::uint32_t>(p[0]) << 24) |
         (static_cast<std::uint32_t>(p[1]) << 16) |
         (static_cast<std::uint32_t>(p[2]) << 8) |
         static_cast<std::uint32_t>(p[3]);
}

std::uint16_t readBigEndian16(const std::uint8_t* p)
{
  return static_cast<std::uint16_t>((p[0] << 8) | p[1]);
}

std::size_t headerSizeFor(ProtocolVersion version)
{
  return version == ProtocolVersion::V2 ? kHeaderSizeV2 : kHeaderSizeV1;
}

}  // namespace

std::string encodeFrame(const std::string& body, std::uint16_t reserved)
{
  std::string out;
  out.resize(kHeaderSizeV1 + body.size());
  auto* p = reinterpret_cast<std::uint8_t*>(&out[0]);
  p[0] = kMagic0;
  p[1] = kMagic1;

  const std::uint32_t length = static_cast<std::uint32_t>(body.size());
  p[2] = static_cast<std::uint8_t>(length >> 24);
  p[3] = static_cast<std::uint8_t>(length >> 16);
  p[4] = static_cast<std::uint8_t>(length >> 8);
  p[5] = static_cast<std::uint8_t>(length);
  p[6] = static_cast<std::uint8_t>(reserved >> 8);
  p[7] = static_cast<std::uint8_t>(reserved);

  if (!body.empty())
  {
    std::memcpy(p + kHeaderSizeV1, body.data(), body.size());
  }
  return out;
}

std::string encodeFrameV2(const std::string& body, Channel channel)
{
  if (!isValidChannel(channel))
  {
    return {};
  }

  std::string out(kHeaderSizeV2 + body.size(), '\0');
  auto* p = reinterpret_cast<std::uint8_t*>(&out[0]);
  p[0] = kMagic0;
  p[1] = kMagic1;

  const std::uint32_t length = static_cast<std::uint32_t>(body.size());
  p[2] = static_cast<std::uint8_t>(length >> 24);
  p[3] = static_cast<std::uint8_t>(length >> 16);
  p[4] = static_cast<std::uint8_t>(length >> 8);
  p[5] = static_cast<std::uint8_t>(length);
  p[6] = static_cast<std::uint8_t>(channel);
  // p[7]..p[15] 保持 0：v2 的 9 字节预留必须全 0。

  if (!body.empty())
  {
    std::memcpy(p + kHeaderSizeV2, body.data(), body.size());
  }
  return out;
}

bool detectProtocolVersion(const unsigned char* header, std::size_t size,
                           ProtocolVersion* version, std::string* error)
{
  if (version == nullptr)
  {
    if (error != nullptr) *error = "NO_OUTPUT";
    return false;
  }
  if (header == nullptr || size < kHeaderSizeV1)
  {
    if (error != nullptr) *error = "NEED_MORE";
    return false;
  }
  if (header[0] != kMagic0 || header[1] != kMagic1)
  {
    if (error != nullptr) *error = "BAD_MAGIC";
    return false;
  }

  const std::uint8_t channel = header[6];
  if (channel == 0)
  {
    // v1：bytes 6..7 是 reserved；byte7 允许旧版本写入非 0 值。
    *version = ProtocolVersion::V1;
    return true;
  }
  if (channel < 1 || channel > 3)
  {
    if (error != nullptr) *error = "INVALID_CHANNEL";
    return false;
  }

  if (size >= kHeaderSizeV2)
  {
    for (std::size_t i = 7; i < kHeaderSizeV2; ++i)
    {
      if (header[i] != 0)
      {
        if (error != nullptr) *error = "RESERVED_NONZERO";
        return false;
      }
    }
  }

  *version = ProtocolVersion::V2;
  return true;
}

FrameDecoder::FrameDecoder(std::size_t maxBodyBytes)
  : maxBodyBytes_(maxBodyBytes == 0 ? kDefaultMaxBodyBytes : maxBodyBytes)
{
}

void FrameDecoder::setVersion(ProtocolVersion version)
{
  if (version_ == version)
  {
    return;
  }
  version_ = version;
  reset();
}

void FrameDecoder::reset()
{
  buffer_.clear();
  offset_ = 0;
}

void FrameDecoder::compact()
{
  if (offset_ == 0)
  {
    return;
  }
  buffer_.erase(0, offset_);
  offset_ = 0;
}

bool FrameDecoder::feed(const char* data, std::size_t size, const Handler& handler,
                        std::string* error, const CloudHandler& onCloud)
{
  if (data != nullptr && size > 0)
  {
    buffer_.append(data, size);
  }

  const std::size_t headerSize = headerSizeFor(version_);

  while (true)
  {
    const std::size_t available = buffer_.size() - offset_;
    if (available < headerSize)
    {
      compact();
      return true;
    }

    std::uint8_t raw[kHeaderSizeV2] = {0};
    std::memcpy(raw, buffer_.data() + offset_, headerSize);

    if (raw[0] != kMagic0 || raw[1] != kMagic1)
    {
      // 帧头失配：向后寻找下一个 AA 55 重新对齐。
      std::size_t next = std::string::npos;
      for (std::size_t i = offset_ + 1; i + 1 < buffer_.size(); ++i)
      {
        if (static_cast<std::uint8_t>(buffer_[i]) == kMagic0 &&
            static_cast<std::uint8_t>(buffer_[i + 1]) == kMagic1)
        {
          next = i;
          break;
        }
      }
      offset_ = (next == std::string::npos) ? buffer_.size() : next;
      compact();
      continue;
    }

    Channel channel = Channel::None;
    if (version_ == ProtocolVersion::V2)
    {
      channel = static_cast<Channel>(raw[6]);
      if (!isValidChannel(channel))
      {
        if (error != nullptr) *error = "INVALID_CHANNEL";
        return false;
      }
      for (std::size_t i = 7; i < kHeaderSizeV2; ++i)
      {
        if (raw[i] != 0)
        {
          if (error != nullptr) *error = "RESERVED_NONZERO";
          return false;
        }
      }
    }

    const std::uint32_t length = readBigEndian32(raw + 2);
    if (length > maxBodyBytes_)
    {
      if (error != nullptr)
      {
        *error = "PAYLOAD_TOO_LARGE";
      }
      return false;
    }

    const std::size_t frameBytes = headerSize + static_cast<std::size_t>(length);
    if (available < frameBytes)
    {
      compact();
      return true;
    }

    const char* body = buffer_.data() + offset_ + headerSize;
    if (onCloud && channel == Channel::Cloud && length >= 8 &&
        std::memcmp(body, "ANTROS1\n", 8) == 0)
    {
      // 直接使用收包缓冲区，关闭显示时不复制点云，也不生成 raw 调试副本。
      onCloud(body, length);
      offset_ += frameBytes;
      continue;
    }

    Frame frame;
    frame.version = version_;
    frame.channel = channel;
    frame.reserved = version_ == ProtocolVersion::V1 ? readBigEndian16(raw + 6) : 0;
    frame.frameBytes = static_cast<int>(frameBytes);
    frame.raw.assign(buffer_.data() + offset_, frameBytes);
    frame.body.assign(body, length);

    if (handler)
    {
      handler(frame);
    }
    offset_ += frameBytes;
  }
}

}  // namespace protocol
}  // namespace ant_ui

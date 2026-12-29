#include "windows_bus_gateway/frame.h"

#include <cstring>

namespace busgw {
namespace {

std::uint32_t readBigEndian32(const std::uint8_t* p) {
  return (static_cast<std::uint32_t>(p[0]) << 24) |
         (static_cast<std::uint32_t>(p[1]) << 16) |
         (static_cast<std::uint32_t>(p[2]) << 8) |
         static_cast<std::uint32_t>(p[3]);
}

std::size_t headerSizeFor(ProtocolVersion version) {
  return version == ProtocolVersion::V2 ? kHeaderSizeV2 : kHeaderSizeV1;
}

}  // namespace

std::string encodeFrame(std::string_view body) {
  std::string out;
  out.resize(kHeaderSizeV1 + body.size());
  auto* p = reinterpret_cast<std::uint8_t*>(&out[0]);
  // 8 字节头：AA 55 | length(4) | reserved(2)
  p[0] = kMagic;
  p[1] = kMagic2;
  const std::uint32_t length = static_cast<std::uint32_t>(body.size());
  p[2] = static_cast<std::uint8_t>(length >> 24);
  p[3] = static_cast<std::uint8_t>(length >> 16);
  p[4] = static_cast<std::uint8_t>(length >> 8);
  p[5] = static_cast<std::uint8_t>(length);
  // reserved 固定 0：tid 只在 bus.yaml 与客户端本地过滤中使用，不上线缆。
  p[6] = 0;
  p[7] = 0;
  if (!body.empty()) std::memcpy(p + kHeaderSizeV1, body.data(), body.size());
  return out;
}

std::string encodeFrameV2(std::string_view body, Channel channel) {
  if (!isValidChannel(channel)) return {};
  std::string out(kHeaderSizeV2 + body.size(), '\0');
  auto* p = reinterpret_cast<std::uint8_t*>(&out[0]);
  p[0] = kMagic;
  p[1] = kMagic2;
  const std::uint32_t length = static_cast<std::uint32_t>(body.size());
  p[2] = static_cast<std::uint8_t>(length >> 24);
  p[3] = static_cast<std::uint8_t>(length >> 16);
  p[4] = static_cast<std::uint8_t>(length >> 8);
  p[5] = static_cast<std::uint8_t>(length);
  p[6] = static_cast<std::uint8_t>(channel);
  // p[7]..p[15] 保持 0：v2 的 9 字节预留必须全 0。
  if (!body.empty()) std::memcpy(p + kHeaderSizeV2, body.data(), body.size());
  return out;
}

void FrameReader::setMaxFrameBytes(std::size_t bytes) {
  maxFrameBytes_ = bytes == 0 ? kDefaultMaxFrameBytes : bytes;
}

void FrameReader::setChannelLimits(std::size_t realtimeBytes, std::size_t fileBytes,
                                   std::size_t cloudBytes) {
  realtimeLimit_ = realtimeBytes == 0 ? kMaxRealtimeBodyBytes : realtimeBytes;
  fileLimit_ = fileBytes == 0 ? kMaxFileBodyBytes : fileBytes;
  cloudLimit_ = cloudBytes == 0 ? kMaxCloudBodyBytes : cloudBytes;
}

std::size_t FrameReader::channelLimit(Channel channel) const {
  switch (channel) {
    case Channel::Realtime: return realtimeLimit_;
    case Channel::File: return fileLimit_;
    case Channel::Cloud: return cloudLimit_;
    default: return maxFrameBytes_;
  }
}

void FrameReader::setVersion(ProtocolVersion version) {
  version_ = version;
  versionKnown_ = true;
  reset();
}

void FrameReader::reset() {
  buffer_.clear();
  offset_ = 0;
}

void FrameReader::compact() {
  if (offset_ == 0) return;
  buffer_.erase(0, offset_);
  offset_ = 0;
}

bool FrameReader::feed(const char* data, std::size_t size,
                       const Handler& handler, std::string* error) {
  if (data != nullptr && size > 0) buffer_.append(data, size);

  while (true) {
    const std::size_t available = buffer_.size() - offset_;
    if (available < kHeaderSizeV1) {
      compact();
      return true;
    }

    // 用 memcpy 取头，避免未对齐读取（ARM 上 reinterpret_cast 可能触发 SIGBUS）。
    std::uint8_t raw[kHeaderSizeV2] = {0};
    std::memcpy(raw, buffer_.data() + offset_, kHeaderSizeV1);

    if (raw[0] != kMagic || raw[1] != kMagic2) {
      // 寻找下一个 AA 55 双字节重新对齐。
      // 只找单字节 0xAA 会在 AA AA 55 这类序列上多绕一圈。
      std::size_t next = std::string::npos;
      for (std::size_t i = offset_ + 1; i + 1 < buffer_.size(); ++i) {
        if (static_cast<std::uint8_t>(buffer_[i]) == kMagic &&
            static_cast<std::uint8_t>(buffer_[i + 1]) == kMagic2) {
          next = i;
          break;
        }
      }
      offset_ = (next == std::string::npos) ? buffer_.size() : next;
      compact();
      continue;
    }

    if (!versionKnown_) {
      const std::uint8_t channelByte = raw[6];
      if (channelByte == 0) {
        // v1：bytes 6..7 是 reserved；旧版本可能写非 0 值，忽略。
        version_ = ProtocolVersion::V1;
        versionKnown_ = true;
      } else if (channelByte >= 1 && channelByte <= 3) {
        // v2：必须看满 16 字节才能校验 9 字节预留。
        if (available < kHeaderSizeV2) {
          compact();
          return true;
        }
        std::memcpy(raw, buffer_.data() + offset_, kHeaderSizeV2);
        for (std::size_t i = 7; i < kHeaderSizeV2; ++i) {
          if (raw[i] != 0) {
            if (error != nullptr) *error = "RESERVED_NONZERO";
            return false;
          }
        }
        version_ = ProtocolVersion::V2;
        versionKnown_ = true;
      } else {
        if (error != nullptr) *error = "INVALID_CHANNEL";
        return false;
      }
    }

    // 已绑定 v1 的连接里出现 v2 帧（byte6 != 0）：版本不允许中途切换，直接报错。
    if (versionKnown_ && version_ == ProtocolVersion::V1 && raw[6] != 0) {
      if (error != nullptr) *error = "INVALID_CHANNEL";
      return false;
    }

    const std::size_t headerSize = headerSizeFor(version_);
    if (available < headerSize) {
      compact();
      return true;
    }
    if (version_ == ProtocolVersion::V2) {
      std::memcpy(raw, buffer_.data() + offset_, kHeaderSizeV2);
      const Channel channel = static_cast<Channel>(raw[6]);
      if (!isValidChannel(channel)) {
        if (error != nullptr) *error = "INVALID_CHANNEL";
        return false;
      }
      for (std::size_t i = 7; i < kHeaderSizeV2; ++i) {
        if (raw[i] != 0) {
          if (error != nullptr) *error = "RESERVED_NONZERO";
          return false;
        }
      }
    }

    const std::uint32_t length = readBigEndian32(raw + 2);
    if (version_ == ProtocolVersion::V2) {
      const Channel channel = static_cast<Channel>(raw[6]);
      if (length > channelLimit(channel)) {
        if (error != nullptr) *error = "CHANNEL_FRAME_TOO_LARGE";
        return false;
      }
    } else if (length > maxFrameBytes_) {
      if (error != nullptr) *error = "PAYLOAD_TOO_LARGE";
      return false;
    }

    const std::size_t frameBytes = headerSize + static_cast<std::size_t>(length);
    if (available < frameBytes) {
      compact();
      return true;
    }

    FrameMeta meta;
    meta.version = version_;
    meta.channel = version_ == ProtocolVersion::V2
                       ? static_cast<Channel>(raw[6])
                       : Channel::None;
    if (handler) {
      handler(meta, std::string_view(buffer_.data() + offset_ + headerSize, length));
    }
    offset_ += frameBytes;
  }
}

}  // namespace busgw

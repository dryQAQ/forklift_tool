/**
 * @file frame_test.cpp
 * @brief 分帧回归：v1/v2 拼帧、首帧判定、半包、粘包、magic 重同步、通道上限。
 *
 * 只用本包的 frame.cpp（无 ROS / Qt 依赖），可在任何机器上跑。
 * 这些性质是「Windows 端能稳定收数」的地基：错一个就会表现为
 * 掉帧、乱码或连上就断。
 */
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "windows_bus_gateway/frame.h"

namespace
{

struct Captured
{
  busgw::FrameMeta meta;
  std::string body;
};

std::vector<Captured> readAll(busgw::FrameReader* reader, const std::string& bytes,
                              bool* ok, std::string* error = nullptr)
{
  std::vector<Captured> frames;
  *ok = reader->feed(
      bytes.data(), bytes.size(),
      [&frames](const busgw::FrameMeta& meta, std::string_view body) {
        frames.push_back(Captured{meta, std::string(body)});
      },
      error);
  return frames;
}

std::string makeV1Frame(const std::string& body, std::uint8_t reservedLow = 0)
{
  std::string out;
  out.push_back(static_cast<char>(busgw::kMagic));
  out.push_back(static_cast<char>(busgw::kMagic2));
  const std::uint32_t length = static_cast<std::uint32_t>(body.size());
  out.push_back(static_cast<char>(length >> 24));
  out.push_back(static_cast<char>(length >> 16));
  out.push_back(static_cast<char>(length >> 8));
  out.push_back(static_cast<char>(length));
  // byte6 是 v1/v2 判定字节，必须为 0；byte7 是旧 reserved 的低字节，允许非 0。
  out.push_back(0);
  out.push_back(static_cast<char>(reservedLow));
  out += body;
  return out;
}

}  // namespace

TEST(Frame, EncodesHeaderAndBody)
{
  const std::string frame = busgw::encodeFrame("{\"a\":1}");
  ASSERT_EQ(frame.size(), busgw::kHeaderSizeV1 + 7);
  EXPECT_EQ(static_cast<unsigned char>(frame[0]), busgw::kMagic);
  EXPECT_EQ(static_cast<unsigned char>(frame[1]), busgw::kMagic2);
  // 大端长度
  EXPECT_EQ(static_cast<unsigned char>(frame[2]), 0);
  EXPECT_EQ(static_cast<unsigned char>(frame[5]), 7);
  EXPECT_EQ(frame.substr(busgw::kHeaderSizeV1), "{\"a\":1}");
}

TEST(Frame, SplitsTwoFramesInOneFeed)
{
  busgw::FrameReader reader;
  bool ok = false;
  const std::string bytes = busgw::encodeFrame("one") + busgw::encodeFrame("two");
  const auto frames = readAll(&reader, bytes, &ok);
  ASSERT_TRUE(ok);
  ASSERT_EQ(frames.size(), 2u);
  EXPECT_EQ(frames[0].body, "one");
  EXPECT_EQ(frames[1].body, "two");
  EXPECT_EQ(frames[0].meta.version, busgw::ProtocolVersion::V1);
  EXPECT_EQ(frames[0].meta.channel, busgw::Channel::None);
  EXPECT_EQ(reader.bufferedBytes(), 0u);
}

TEST(Frame, HandlesHalfPackets)
{
  busgw::FrameReader reader;
  const std::string frame = busgw::encodeFrame("battery");

  bool ok = false;
  auto frames = readAll(&reader, frame.substr(0, 3), &ok);
  ASSERT_TRUE(ok);
  EXPECT_TRUE(frames.empty());
  EXPECT_EQ(reader.bufferedBytes(), 3u);

  frames = readAll(&reader, frame.substr(3), &ok);
  ASSERT_TRUE(ok);
  ASSERT_EQ(frames.size(), 1u);
  EXPECT_EQ(frames[0].body, "battery");
}

TEST(Frame, ByteByByteFeedYieldsSameFrame)
{
  busgw::FrameReader reader;
  const std::string frame = busgw::encodeFrame("tiny");
  std::vector<Captured> frames;
  for (char ch : frame)
  {
    bool ok = reader.feed(
        &ch, 1,
        [&frames](const busgw::FrameMeta& meta, std::string_view body) {
          frames.push_back(Captured{meta, std::string(body)});
        },
        nullptr);
    ASSERT_TRUE(ok);
  }
  ASSERT_EQ(frames.size(), 1u);
  EXPECT_EQ(frames[0].body, "tiny");
}

TEST(Frame, ResyncsAfterGarbage)
{
  busgw::FrameReader reader;
  // 头部中间插入垃圾字节（模拟错位/噪声）
  const std::string bytes = std::string("\x00\x01garbage") + busgw::encodeFrame("after");
  bool ok = false;
  const auto frames = readAll(&reader, bytes, &ok);
  ASSERT_TRUE(ok);
  ASSERT_EQ(frames.size(), 1u);
  EXPECT_EQ(frames[0].body, "after");
}

TEST(Frame, RejectsOversizeV1Frame)
{
  busgw::FrameReader reader;
  reader.setMaxFrameBytes(16);

  // 手工构造一个声明长度 100 的 v1 帧头
  std::string bytes;
  bytes.push_back(static_cast<char>(busgw::kMagic));
  bytes.push_back(static_cast<char>(busgw::kMagic2));
  bytes.append({0, 0, 0, 100});
  bytes.push_back(0);
  bytes.push_back(0);

  std::string error;
  bool ok = false;
  readAll(&reader, bytes, &ok, &error);
  EXPECT_FALSE(ok);
  EXPECT_EQ(error, "PAYLOAD_TOO_LARGE");
}

TEST(Frame, ResetDropsBufferedBytes)
{
  busgw::FrameReader reader;
  bool ok = false;
  readAll(&reader, busgw::encodeFrame("abc").substr(0, 4), &ok);
  ASSERT_TRUE(ok);
  EXPECT_GT(reader.bufferedBytes(), 0u);
  reader.reset();
  EXPECT_EQ(reader.bufferedBytes(), 0u);
}

TEST(Frame, EncodesV2Header)
{
  const std::string frame = busgw::encodeFrameV2("xyz", busgw::Channel::File);
  ASSERT_EQ(frame.size(), busgw::kHeaderSizeV2 + 3);
  EXPECT_EQ(static_cast<unsigned char>(frame[0]), busgw::kMagic);
  EXPECT_EQ(static_cast<unsigned char>(frame[1]), busgw::kMagic2);
  EXPECT_EQ(static_cast<unsigned char>(frame[5]), 3);
  EXPECT_EQ(static_cast<unsigned char>(frame[6]),
            static_cast<unsigned char>(busgw::Channel::File));
  for (std::size_t i = 7; i < busgw::kHeaderSizeV2; ++i)
  {
    EXPECT_EQ(static_cast<unsigned char>(frame[i]), 0) << "byte " << i;
  }
  EXPECT_EQ(frame.substr(busgw::kHeaderSizeV2), "xyz");
}

TEST(Frame, RejectsInvalidV2ChannelForEncoding)
{
  EXPECT_TRUE(busgw::encodeFrameV2("x", busgw::Channel::None).empty());
}

TEST(Frame, DetectsV2OnFirstFrameAndReportsChannel)
{
  busgw::FrameReader reader;
  bool ok = false;
  const auto frames = readAll(
      &reader, busgw::encodeFrameV2("hello", busgw::Channel::Cloud), &ok);
  ASSERT_TRUE(ok);
  ASSERT_EQ(frames.size(), 1u);
  EXPECT_EQ(frames[0].body, "hello");
  EXPECT_EQ(frames[0].meta.version, busgw::ProtocolVersion::V2);
  EXPECT_EQ(frames[0].meta.channel, busgw::Channel::Cloud);
  EXPECT_TRUE(reader.versionKnown());
  EXPECT_EQ(reader.version(), busgw::ProtocolVersion::V2);
}

TEST(Frame, HandlesV2HalfPacketsAndStickyFrames)
{
  busgw::FrameReader reader;
  const std::string frames =
      busgw::encodeFrameV2("one", busgw::Channel::Realtime) +
      busgw::encodeFrameV2("two", busgw::Channel::Realtime);

  bool ok = false;
  auto got = readAll(&reader, frames.substr(0, 10), &ok);
  ASSERT_TRUE(ok);
  EXPECT_TRUE(got.empty());

  got = readAll(&reader, frames.substr(10), &ok);
  ASSERT_TRUE(ok);
  ASSERT_EQ(got.size(), 2u);
  EXPECT_EQ(got[0].body, "one");
  EXPECT_EQ(got[1].body, "two");
}

TEST(Frame, RejectsV2ReservedNonZero)
{
  std::string bytes = busgw::encodeFrameV2("abc", busgw::Channel::Realtime);
  ASSERT_FALSE(bytes.empty());
  bytes[7] = 1;

  busgw::FrameReader reader;
  bool ok = false;
  std::string error;
  const auto frames = readAll(&reader, bytes, &ok, &error);
  EXPECT_FALSE(ok);
  EXPECT_TRUE(frames.empty());
  EXPECT_EQ(error, "RESERVED_NONZERO");
}

TEST(Frame, RejectsInvalidChannelByte)
{
  std::string bytes = busgw::encodeFrameV2("abc", busgw::Channel::Realtime);
  ASSERT_FALSE(bytes.empty());
  bytes[6] = 4;

  busgw::FrameReader reader;
  bool ok = false;
  std::string error;
  readAll(&reader, bytes, &ok, &error);
  EXPECT_FALSE(ok);
  EXPECT_EQ(error, "INVALID_CHANNEL");
}

TEST(Frame, EnforcesPerChannelLimits)
{
  busgw::FrameReader reader;
  reader.setChannelLimits(16, 32, 64);

  const std::string body(17, 'x');
  bool ok = true;
  std::string error;
  readAll(&reader, busgw::encodeFrameV2(body, busgw::Channel::Realtime), &ok, &error);
  EXPECT_FALSE(ok);
  EXPECT_EQ(error, "CHANNEL_FRAME_TOO_LARGE");

  // 同一条流里已经绑定了版本；换一个 reader 验证 file/cloud 能过。
  busgw::FrameReader fileReader;
  fileReader.setChannelLimits(16, 32, 64);
  ok = false;
  const auto fileFrames = readAll(
      &fileReader, busgw::encodeFrameV2(body, busgw::Channel::File), &ok);
  EXPECT_TRUE(ok);
  EXPECT_EQ(fileFrames.size(), 1u);
}

TEST(Frame, V1DetectionIgnoresReservedLowByte)
{
  busgw::FrameReader reader;
  bool ok = false;
  // byte6 是 v1 判定字节；byte7 是旧 reserved 的低字节，允许非 0。
  const auto frames = readAll(&reader, makeV1Frame("legacy", 0x7), &ok);
  ASSERT_TRUE(ok);
  ASSERT_EQ(frames.size(), 1u);
  EXPECT_EQ(frames[0].body, "legacy");
  EXPECT_EQ(frames[0].meta.version, busgw::ProtocolVersion::V1);
}

TEST(Frame, KeepsFirstDetectedVersionForConnection)
{
  busgw::FrameReader reader;
  bool ok = false;
  readAll(&reader, busgw::encodeFrame("v1"), &ok);
  ASSERT_TRUE(ok);
  EXPECT_EQ(reader.version(), busgw::ProtocolVersion::V1);

  // 同一连接后续再发 v2 帧：版本不允许中途切换，直接报错并保持已判定版本。
  std::string error;
  readAll(&reader, busgw::encodeFrameV2("v2", busgw::Channel::Realtime), &ok, &error);
  EXPECT_FALSE(ok);
  EXPECT_EQ(error, "INVALID_CHANNEL");
  EXPECT_EQ(reader.version(), busgw::ProtocolVersion::V1);
}

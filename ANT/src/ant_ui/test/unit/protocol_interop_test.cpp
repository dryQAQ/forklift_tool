/**
 * @file protocol_interop_test.cpp
 * @brief 协议 v1 跨语言黄金样例：C++ 侧验证
 *
 * 与 `tools/test_protocol_interop.py` 读**同一份** `test/data/protocol_golden.json`：
 *   - C++ 编码 → 必须与样例里的 frame_hex 逐字节相同
 *   - C++ 解码样例帧 → body 必须与样例里的 body 完全相同
 *
 * 这样两套实现不再"各自都能过"，而是"对同一字节序列的理解一致"。
 */
#include <gtest/gtest.h>

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>

#include <string>
#include <vector>

#include "ant_ui/protocol/frame_codec.h"

namespace
{

struct GoldenCase
{
  std::string name;
  std::string body;
  std::uint16_t reserved{0};
  std::string frameHex;
};

std::vector<GoldenCase> loadGolden()
{
  std::vector<GoldenCase> cases;

  QFile file(QStringLiteral(ANT_UI_GOLDEN_JSON));
  if (!file.open(QIODevice::ReadOnly))
  {
    return cases;
  }

  QJsonParseError error{};
  const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &error);
  if (error.error != QJsonParseError::NoError || !document.isArray())
  {
    return cases;
  }

  for (const QJsonValue& value : document.array())
  {
    const QJsonObject object = value.toObject();
    GoldenCase item;
    item.name = object.value(QStringLiteral("name")).toString().toStdString();
    item.body = object.value(QStringLiteral("body")).toString().toStdString();
    item.reserved = static_cast<std::uint16_t>(object.value(QStringLiteral("reserved")).toInt());
    item.frameHex = object.value(QStringLiteral("frame_hex")).toString().toStdString();
    cases.push_back(item);
  }
  return cases;
}

std::string toHex(const std::string& bytes)
{
  static const char* kDigits = "0123456789ABCDEF";
  std::string hex;
  hex.reserve(bytes.size() * 2);
  for (const unsigned char ch : bytes)
  {
    hex.push_back(kDigits[ch >> 4]);
    hex.push_back(kDigits[ch & 0x0F]);
  }
  return hex;
}

std::string fromHex(const std::string& hex)
{
  std::string bytes;
  bytes.reserve(hex.size() / 2);
  for (std::size_t i = 0; i + 1 < hex.size(); i += 2)
  {
    bytes.push_back(static_cast<char>(std::stoi(hex.substr(i, 2), nullptr, 16)));
  }
  return bytes;
}

}  // namespace

TEST(ProtocolInterop, GoldenFileIsPresent)
{
  const auto cases = loadGolden();
  ASSERT_FALSE(cases.empty()) << "缺少或无法解析 " ANT_UI_GOLDEN_JSON
                              << "（用 tools/gen_protocol_golden.py 重新生成）";
  EXPECT_GE(cases.size(), 8u);
}

TEST(ProtocolInterop, EncodeMatchesPythonBytes)
{
  const auto cases = loadGolden();
  ASSERT_FALSE(cases.empty());

  for (const auto& item : cases)
  {
    const std::string frame = ant_ui::protocol::encodeFrame(item.body, item.reserved);
    EXPECT_EQ(toHex(frame), item.frameHex) << "用例：" << item.name;
  }
}

TEST(ProtocolInterop, DecodeReproducesBody)
{
  const auto cases = loadGolden();
  ASSERT_FALSE(cases.empty());

  for (const auto& item : cases)
  {
    const std::string raw = fromHex(item.frameHex);
    ant_ui::protocol::FrameDecoder decoder;

    std::vector<ant_ui::protocol::Frame> frames;
    std::string error;
    const bool ok = decoder.feed(
        raw.data(), raw.size(), [&frames](const ant_ui::protocol::Frame& frame) {
          frames.push_back(frame);
        },
        &error);

    ASSERT_TRUE(ok) << "用例 " << item.name << " 解码失败：" << error;
    ASSERT_EQ(frames.size(), 1u) << "用例 " << item.name;
    EXPECT_EQ(frames[0].body, item.body) << "用例 " << item.name;
    EXPECT_EQ(frames[0].reserved, item.reserved) << "用例 " << item.name;
  }
}

TEST(ProtocolInterop, ResyncAfterGarbageBytes)
{
  const auto cases = loadGolden();
  ASSERT_FALSE(cases.empty());
  const GoldenCase& item = cases.front();

  // 帧头前塞垃圾：解码器必须找到 AA55 并正确解出唯一一帧。
  std::string garbage = "\x01\x02\xAA\x00garbage";
  const std::string raw = garbage + fromHex(item.frameHex);

  ant_ui::protocol::FrameDecoder decoder;
  int frameCount = 0;
  std::string recovered;
  std::string error;
  ASSERT_TRUE(decoder.feed(
      raw.data(), raw.size(),
      [&](const ant_ui::protocol::Frame& frame) {
        ++frameCount;
        recovered = frame.body;
      },
      &error))
      << error;

  EXPECT_EQ(frameCount, 1);
  EXPECT_EQ(recovered, item.body);
}

TEST(ProtocolInterop, ByteByByteFeedProducesSameFrame)
{
  const auto cases = loadGolden();
  ASSERT_FALSE(cases.empty());
  const GoldenCase& item = cases.back();

  // 模拟 TCP 最坏情况：一次只到一个字节。
  const std::string raw = fromHex(item.frameHex);
  ant_ui::protocol::FrameDecoder decoder;
  std::vector<std::string> bodies;
  std::string error;

  for (const char ch : raw)
  {
    ASSERT_TRUE(decoder.feed(&ch, 1,
                             [&bodies](const ant_ui::protocol::Frame& frame) {
                               bodies.push_back(frame.body);
                             },
                             &error))
        << error;
  }

  ASSERT_EQ(bodies.size(), 1u);
  EXPECT_EQ(bodies.front(), item.body);
}

TEST(ProtocolInterop, RejectsOversizeFrame)
{
  ant_ui::protocol::FrameDecoder decoder(1024);  // 故意把上限压到 1 KiB

  // 声明 2000 字节但只给 8 字节头：必须报 PAYLOAD_TOO_LARGE 而不是继续缓冲。
  std::string header("\xAA\x55", 2);
  const std::uint32_t length = 2000;
  header.push_back(static_cast<char>((length >> 24) & 0xFF));
  header.push_back(static_cast<char>((length >> 16) & 0xFF));
  header.push_back(static_cast<char>((length >> 8) & 0xFF));
  header.push_back(static_cast<char>(length & 0xFF));
  header.push_back('\0');
  header.push_back('\0');

  std::string error;
  EXPECT_FALSE(decoder.feed(header.data(), header.size(),
                            [](const ant_ui::protocol::Frame&) {}, &error));
  EXPECT_EQ(error, "PAYLOAD_TOO_LARGE");
}

int main(int argc, char** argv)
{
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}

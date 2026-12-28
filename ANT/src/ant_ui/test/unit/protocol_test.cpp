// 协议 v1 帧编解码与路由单测。
#include <gtest/gtest.h>

#include <QByteArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QTemporaryDir>
#include <QFile>

#include <string>
#include <vector>

#include "ant_ui/protocol/frame_codec.h"
#include "ant_ui/protocol/message_dispatcher.h"
#include "ant_ui/protocol/topic_router.h"

using ant_ui::protocol::Frame;
using ant_ui::protocol::MessageDispatcher;
using ant_ui::protocol::FrameDecoder;
using ant_ui::protocol::encodeFrame;
using ant_ui::protocol::kHeaderSize;
using ant_ui::protocol::Module;
using ant_ui::protocol::Operation;
using ant_ui::protocol::PayloadMode;
using ant_ui::protocol::TopicRouter;

namespace
{

std::vector<Frame> decodeAll(FrameDecoder* decoder, const std::string& bytes, bool* ok = nullptr,
                             std::string* error = nullptr)
{
  std::vector<Frame> frames;
  const bool result = decoder->feed(bytes.data(), bytes.size(),
                                    [&frames](const Frame& frame) { frames.push_back(frame); },
                                    error);
  if (ok != nullptr)
  {
    *ok = result;
  }
  return frames;
}

QByteArray makeBody(const QString& topic, const QString& op, const QString& msgType,
                    const QJsonValue& content)
{
  QJsonObject object;
  object.insert(QStringLiteral("topic"), topic);
  object.insert(QStringLiteral("op"), op);
  object.insert(QStringLiteral("msg_type"), msgType);
  object.insert(QStringLiteral("content"), content);
  return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

QByteArray makeDataBody(const QString& topic, const QString& op, const QString& msgType,
                        QJsonObject content)
{
  content.insert(QStringLiteral("mode"), QStringLiteral("data"));
  return makeBody(topic, op, msgType, content);
}

QByteArray makeFileBody(const QString& topic, const QString& op, const QString& msgType,
                        const QString& filepath)
{
  QJsonObject content;
  content.insert(QStringLiteral("mode"), QStringLiteral("file"));
  content.insert(QStringLiteral("filepath"), filepath);
  return makeBody(topic, op, msgType, content);
}

}  // namespace

TEST(FrameCodec, HeaderLayoutIsBigEndian)
{
  const std::string body = "{\"a\":1}";
  const std::string frame = encodeFrame(body);
  ASSERT_EQ(frame.size(), kHeaderSize + body.size());
  const auto* p = reinterpret_cast<const unsigned char*>(frame.data());
  EXPECT_EQ(p[0], 0xAA);
  EXPECT_EQ(p[1], 0x55);
  EXPECT_EQ(p[2], 0x00);
  EXPECT_EQ(p[3], 0x00);
  EXPECT_EQ(p[4], 0x00);
  EXPECT_EQ(p[5], static_cast<unsigned char>(body.size()));
  EXPECT_EQ(p[6], 0x00);
  EXPECT_EQ(p[7], 0x00);
}

TEST(FrameCodec, EmptyBodyAllowed)
{
  const std::string frame = encodeFrame("");
  EXPECT_EQ(frame.size(), kHeaderSize);
  FrameDecoder decoder;
  bool ok = false;
  const auto frames = decodeAll(&decoder, frame, &ok);
  EXPECT_TRUE(ok);
  ASSERT_EQ(frames.size(), 1u);
  EXPECT_TRUE(frames.front().body.empty());
}

TEST(FrameCodec, HalfPacketThenRest)
{
  const std::string frame = encodeFrame("{\"topic\":\"/chassis/battery\"}");
  FrameDecoder decoder;
  bool ok = true;

  auto first = decodeAll(&decoder, frame.substr(0, 5), &ok);
  EXPECT_TRUE(ok);
  EXPECT_TRUE(first.empty());
  EXPECT_EQ(decoder.bufferedBytes(), 5u);

  auto second = decodeAll(&decoder, frame.substr(5), &ok);
  EXPECT_TRUE(ok);
  ASSERT_EQ(second.size(), 1u);
  EXPECT_EQ(second.front().body, "{\"topic\":\"/chassis/battery\"}");
}

TEST(FrameCodec, StickyPacketsYieldMultipleFrames)
{
  const std::string bytes = encodeFrame("{\"n\":1}") + encodeFrame("{\"n\":2}") +
                            encodeFrame("{\"n\":3}");
  FrameDecoder decoder;
  bool ok = false;
  const auto frames = decodeAll(&decoder, bytes, &ok);
  EXPECT_TRUE(ok);
  ASSERT_EQ(frames.size(), 3u);
  EXPECT_EQ(frames[0].body, "{\"n\":1}");
  EXPECT_EQ(frames[2].body, "{\"n\":3}");
}

TEST(FrameCodec, ResyncAfterGarbage)
{
  const std::string good = encodeFrame("{\"ok\":true}");
  const std::string bytes = std::string("garbage") + good;
  FrameDecoder decoder;
  bool ok = false;
  const auto frames = decodeAll(&decoder, bytes, &ok);
  EXPECT_TRUE(ok);
  ASSERT_EQ(frames.size(), 1u);
  EXPECT_EQ(frames.front().body, "{\"ok\":true}");
}

TEST(FrameCodec, OversizeBodyIsRejected)
{
  FrameDecoder decoder(16);
  const std::string frame = encodeFrame(std::string(64, 'x'));
  std::string error;
  bool ok = true;
  const auto frames = decodeAll(&decoder, frame, &ok, &error);
  EXPECT_FALSE(ok);
  EXPECT_EQ(error, "PAYLOAD_TOO_LARGE");
  EXPECT_TRUE(frames.empty());
}

TEST(FrameCodec, ReservedFieldIsPreserved)
{
  const std::string frame = encodeFrame("{}", 0x1234);
  FrameDecoder decoder;
  const auto frames = decodeAll(&decoder, frame);
  ASSERT_EQ(frames.size(), 1u);
  EXPECT_EQ(frames.front().reserved, 0x1234);
}

TEST(TopicRouter, RoutesChassisTopicToDebugPage)
{
  TopicRouter router;
  const QByteArray body = makeDataBody(
      QStringLiteral("/chassis/battery"), QStringLiteral("publish"),
      QStringLiteral("custom_msgs/BatteryState"),
      QJsonObject{{QStringLiteral("voltage"), 48.2}, {QStringLiteral("percent"), 86}});
  const auto result = router.route(body);
  ASSERT_TRUE(result.valid) << result.error.toStdString();
  EXPECT_EQ(result.message.topic.toStdString(), "/chassis/battery");
  EXPECT_EQ(result.message.op, Operation::Publish);
  EXPECT_EQ(result.message.mode, PayloadMode::Data);
  EXPECT_EQ(result.module, Module::Debug);
  EXPECT_TRUE(result.routed);
}

TEST(TopicRouter, RoutesKnownPrefixes)
{
  TopicRouter router;
  struct Case
  {
    const char* topic;
    Module module;
  };
  const Case cases[] = {
    {"/calib/board", Module::Calibration},
    {"/tool1/x", Module::Tool1},
    {"/tool2/x", Module::Tool2},
  };
  for (const Case& item : cases)
  {
    const QByteArray body = makeBody(QString::fromUtf8(item.topic), QStringLiteral("subscribe"),
                                     QStringLiteral("std_msgs/String"), QJsonObject{});
    const auto result = router.route(body);
    ASSERT_TRUE(result.valid) << result.error.toStdString();
    EXPECT_EQ(result.module, item.module) << item.topic;
    EXPECT_TRUE(result.routed);
  }
}

TEST(TopicRouter, UnknownPrefixFallsBackToDebugPage)
{
  TopicRouter router;
  const QByteArray body = makeDataBody(QStringLiteral("/unknown/x"), QStringLiteral("publish"),
                                       QStringLiteral("std_msgs/String"), QJsonObject{});
  const auto result = router.route(body);
  ASSERT_TRUE(result.valid);
  EXPECT_EQ(result.module, Module::Debug);
  EXPECT_FALSE(result.routed);
  EXPECT_FALSE(result.note.isEmpty());
}

TEST(TopicRouter, RuntimePrefixCanBeAdded)
{
  TopicRouter router;
  router.addPrefix(QStringLiteral("/vendor/"), Module::Tool2);
  const QByteArray body = makeDataBody(QStringLiteral("/vendor/data"), QStringLiteral("publish"),
                                       QStringLiteral("std_msgs/String"), QJsonObject{});
  const auto result = router.route(body);
  ASSERT_TRUE(result.valid);
  EXPECT_EQ(result.module, Module::Tool2);
}

TEST(TopicRouter, RejectsInvalidFieldValues)
{
  TopicRouter router;
  const QList<QByteArray> invalid = {
    makeDataBody(QStringLiteral("chassis/battery"), QStringLiteral("publish"),
                 QStringLiteral("x/Y"), QJsonObject{}),
    makeBody(QStringLiteral("/chassis/battery"), QStringLiteral("delete"),
             QStringLiteral("x/Y"), QJsonObject{}),
    makeDataBody(QStringLiteral("/chassis/battery"), QStringLiteral("publish"),
                 QStringLiteral("x"), QJsonObject{}),
    makeBody(QStringLiteral("/chassis/battery"), QStringLiteral("publish"),
             QStringLiteral("std_msgs/String"), QJsonValue(QStringLiteral("plain string"))),
    makeBody(QStringLiteral("/map/current"), QStringLiteral("publish"),
             QStringLiteral("nav_msgs/OccupancyGrid"),
             QJsonObject{{QStringLiteral("mode"), QStringLiteral("file")}}),
    QByteArray("not json"),
    QByteArray("[]"),
  };
  for (const QByteArray& body : invalid)
  {
    const auto result = router.route(body);
    EXPECT_FALSE(result.valid) << body.constData();
    EXPECT_FALSE(result.error.isEmpty());
  }
}

TEST(TopicRouter, FileModeRequiresFilepath)
{
  TopicRouter router;
  const QByteArray body =
      makeFileBody(QStringLiteral("/map/current"), QStringLiteral("publish"),
                   QStringLiteral("nav_msgs/OccupancyGrid"), QStringLiteral("/tmp/map.json"));

  const auto result = router.route(body);
  ASSERT_TRUE(result.valid) << result.error.toStdString();
  EXPECT_EQ(result.message.mode, PayloadMode::File);
  EXPECT_EQ(result.message.contentPath.toStdString(), "/tmp/map.json");
}

TEST(TopicRouter, FileModeAcceptsVehicleAbsolutePath)
{
  TopicRouter router;
  const QByteArray body =
      makeFileBody(QStringLiteral("/ant_ui/pointcloud"), QStringLiteral("publish"),
                   QStringLiteral("ant_ui/PointCloud"),
                   QStringLiteral("/home/robot/work/MAPS/a.pcd"));

  const auto result = router.route(body);
  ASSERT_TRUE(result.valid) << result.error.toStdString();
  EXPECT_EQ(result.message.mode, PayloadMode::File);
  EXPECT_FALSE(result.message.inlinePayload);
  EXPECT_EQ(result.message.contentPath.toStdString(), "/home/robot/work/MAPS/a.pcd");
}

TEST(TopicRouter, FileModeWithoutFilepathIsRejected)
{
  TopicRouter router;
  const QByteArray body = makeBody(
      QStringLiteral("/map/current"), QStringLiteral("publish"),
      QStringLiteral("nav_msgs/OccupancyGrid"),
      QJsonObject{{QStringLiteral("mode"), QStringLiteral("file")}});
  const auto result = router.route(body);
  EXPECT_FALSE(result.valid);
  EXPECT_TRUE(result.error.contains(QStringLiteral("filepath")));
}

TEST(TopicRouter, MissingContentModeDefaultsToData)
{
  TopicRouter router;
  const QByteArray body = makeBody(
      QStringLiteral("/chassis/status"), QStringLiteral("publish"),
      QStringLiteral("std_msgs/String"),
      QJsonObject{{QStringLiteral("percent"), 86}});
  const auto result = router.route(body);
  ASSERT_TRUE(result.valid) << result.error.toStdString();
  EXPECT_EQ(result.message.mode, PayloadMode::Data);
}

TEST(TopicRouter, DataModeRequiresStructuredContent)
{
  TopicRouter router;
  const QByteArray body = makeBody(
      QStringLiteral("/chassis/status"), QStringLiteral("publish"),
      QStringLiteral("std_msgs/String"), QJsonValue(QStringLiteral("plain string")));
  const auto result = router.route(body);
  EXPECT_FALSE(result.valid);
}

TEST(MessageDispatcher, DataModeReturnsStructuredContent)
{
  TopicRouter router;
  MessageDispatcher dispatcher(&router);
  const QByteArray body = makeDataBody(
      QStringLiteral("/chassis/battery"), QStringLiteral("publish"),
      QStringLiteral("custom_msgs/BatteryState"),
      QJsonObject{{QStringLiteral("voltage"), 48.2}, {QStringLiteral("percent"), 86}});
  const auto result = dispatcher.dispatch(body);
  ASSERT_TRUE(result.valid) << result.error.toStdString();
  EXPECT_EQ(result.route.module, Module::Debug);
  ASSERT_TRUE(result.content.isObject());
  EXPECT_DOUBLE_EQ(result.content.toObject().value(QStringLiteral("percent")).toDouble(), 86.0);
  EXPECT_TRUE(result.fileData.isEmpty());
}

TEST(MessageDispatcher, FileModeReadsContentPath)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = dir.filePath(QStringLiteral("payload.json"));
  QFile file(path);
  ASSERT_TRUE(file.open(QIODevice::WriteOnly));
  file.write("{\"nodes\":[{\"id\":\"N001\"}]}");
  file.close();

  TopicRouter router;
  MessageDispatcher dispatcher(&router);
  const QByteArray body =
      makeFileBody(QStringLiteral("/map/current"), QStringLiteral("publish"),
                   QStringLiteral("nav_msgs/OccupancyGrid"), path);

  const auto result = dispatcher.dispatch(body);
  ASSERT_TRUE(result.valid) << result.error.toStdString();
  EXPECT_TRUE(result.error.isEmpty()) << result.error.toStdString();
  EXPECT_EQ(result.route.module, Module::Debug);
  EXPECT_EQ(result.fileData, QByteArray("{\"nodes\":[{\"id\":\"N001\"}]}"));
  EXPECT_EQ(result.fileSize, result.fileData.size());
  EXPECT_FALSE(result.fileTruncated);
  EXPECT_TRUE(result.fileText.contains(QStringLiteral("[FILE]")));
}

TEST(MessageDispatcher, FileModeMissingFileReportsError)
{
  TopicRouter router;
  MessageDispatcher dispatcher(&router);
  const QByteArray body =
      makeFileBody(QStringLiteral("/map/current"), QStringLiteral("publish"),
                   QStringLiteral("nav_msgs/OccupancyGrid"),
                   QStringLiteral("/nonexistent/ant_ui/map.json"));

  const auto result = dispatcher.dispatch(body);
  ASSERT_TRUE(result.valid);
  EXPECT_FALSE(result.error.isEmpty());
  EXPECT_TRUE(result.fileData.isEmpty());
  EXPECT_TRUE(result.fileText.contains(QStringLiteral("读取失败")));
}

int main(int argc, char** argv)
{
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}

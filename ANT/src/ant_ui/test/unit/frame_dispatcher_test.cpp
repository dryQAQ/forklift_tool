#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QJsonObject>
#include <QStringList>
#include <QThread>

#include <functional>
#include <memory>

#include "ant_ui/protocol/frame_dispatcher.h"
#include "ant_ui/protocol/frame_queue.h"
#include "ant_ui/protocol/topic_router.h"
#include "ant_ui/ui/debug_mailbox.h"
#include "ant_ui/ui/ui_mailbox.h"

namespace
{

bool waitUntil(const std::function<bool()>& predicate, int timeoutMs = 2000)
{
  QElapsedTimer timer;
  timer.start();
  while (!predicate() && timer.elapsed() < timeoutMs)
  {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
  }
  return predicate();
}

ant_ui::protocol::InboundFrame makeFrame(const QByteArray& body, bool fromClient = true)
{
  ant_ui::protocol::InboundFrame frame;
  frame.body = body;
  frame.rawPreview = body.left(256);
  frame.frameBytes = body.size() + 8;
  frame.fromClient = fromClient;
  return frame;
}

}  // namespace

TEST(FrameDispatcher, ParsesControlBusinessAndFsOnce)
{
  auto queue = std::make_shared<ant_ui::protocol::FrameQueue>();
  auto uiMailbox = std::make_shared<ant_ui::ui::UiMailbox>();
  auto debugMailbox = std::make_shared<ant_ui::ui::DebugMailbox>();
  ant_ui::protocol::TopicRouter router;

  ant_ui::protocol::FrameDispatcher dispatcher;
  dispatcher.setQueue(queue);
  dispatcher.setMailboxes(uiMailbox, debugMailbox);
  dispatcher.setRouter(&router);

  QVector<QJsonObject> controls;
  QVector<QByteArray> fsData;
  QObject::connect(&dispatcher, &ant_ui::protocol::FrameDispatcher::controlFrame,
                   [&controls](const QJsonObject& envelope, qint64) { controls.append(envelope); });
  QObject::connect(&dispatcher, &ant_ui::protocol::FrameDispatcher::fsResponseDecoded,
                   [&fsData](const QJsonObject&, const QByteArray& binary) {
                     fsData.append(binary);
                   });

  dispatcher.start();

  EXPECT_TRUE(queue->push(makeFrame(
      QByteArrayLiteral("{\"topic\":\"/ant_ui/link\",\"op\":\"pong\",\"msg_type\":\"ant_ui/Pong\","
                        "\"content\":{\"seq\":1}}"))));
  EXPECT_TRUE(queue->push(makeFrame(
      QByteArrayLiteral("{\"topic\":\"/chassis/battery\",\"op\":\"publish\","
                        "\"msg_type\":\"custom_msgs/BatteryState\","
                        "\"content\":{\"mode\":\"data\",\"percent\":86}}"))));
  EXPECT_TRUE(queue->push(makeFrame(
      QByteArrayLiteral("{\"topic\":\"/ant_ui/fs\",\"op\":\"fs\","
                        "\"msg_type\":\"ant_ui/FsResponse\","
                        "\"content\":{\"request_id\":7,\"ok\":true,\"data\":\"YWJj\"}}"))));

  ASSERT_TRUE(waitUntil([&controls, &fsData]() {
    return controls.size() == 1 && fsData.size() == 1;
  }));

  EXPECT_EQ(controls.first().value(QStringLiteral("op")).toString(), QStringLiteral("pong"));
  EXPECT_EQ(fsData.first(), QByteArray("abc"));

  QVector<ant_ui::protocol::UiFrame> frames;
  uiMailbox->drain(&frames, 16, 8);
  ASSERT_EQ(frames.size(), 1);
  EXPECT_EQ(frames.first().topic, QStringLiteral("/chassis/battery"));

  QVector<ant_ui::debug::DebugFrame> debugFrames;
  debugMailbox->drain(&debugFrames, 16);
  EXPECT_EQ(debugFrames.size(), 3);

  dispatcher.stop();
}

TEST(FrameDispatcher, DisabledTool1SkipsDebugDecode)
{
  auto queue = std::make_shared<ant_ui::protocol::FrameQueue>();
  auto uiMailbox = std::make_shared<ant_ui::ui::UiMailbox>();
  auto debugMailbox = std::make_shared<ant_ui::ui::DebugMailbox>();
  ant_ui::protocol::TopicRouter router;

  ant_ui::protocol::FrameDispatcher dispatcher;
  dispatcher.setQueue(queue);
  dispatcher.setMailboxes(uiMailbox, debugMailbox);
  dispatcher.setRouter(&router);
  dispatcher.setDebugCaptureEnabled(false);

  QVector<QJsonObject> controls;
  QObject::connect(&dispatcher, &ant_ui::protocol::FrameDispatcher::controlFrame,
                   [&controls](const QJsonObject& envelope, qint64) { controls.append(envelope); });
  dispatcher.start();

  ASSERT_TRUE(queue->push(makeFrame(
      QByteArrayLiteral("{\"topic\":\"/ant_ui/link\",\"op\":\"pong\",\"msg_type\":\"ant_ui/Pong\","
                        "\"content\":{\"seq\":1}}"))));
  ASSERT_TRUE(queue->push(makeFrame(
      QByteArrayLiteral("{\"topic\":\"/chassis/battery\",\"op\":\"publish\","
                        "\"msg_type\":\"custom_msgs/BatteryState\","
                        "\"content\":{\"mode\":\"data\",\"percent\":86}}"))));

  ASSERT_TRUE(waitUntil([&controls, &uiMailbox]() {
    return controls.size() == 1 && uiMailbox->pendingFrames() > 0;
  }));

  QVector<ant_ui::debug::DebugFrame> debugFrames;
  debugMailbox->drain(&debugFrames, 16);
  EXPECT_TRUE(debugFrames.isEmpty()) << "工具1 禁用时不应再解析/缓存调试帧";

  dispatcher.stop();
}

TEST(FrameDispatcher, DisabledModulesDropBusinessFrames)
{
  auto queue = std::make_shared<ant_ui::protocol::FrameQueue>();
  auto uiMailbox = std::make_shared<ant_ui::ui::UiMailbox>();
  auto debugMailbox = std::make_shared<ant_ui::ui::DebugMailbox>();
  ant_ui::protocol::TopicRouter router;

  ant_ui::protocol::FrameDispatcher dispatcher;
  dispatcher.setQueue(queue);
  dispatcher.setMailboxes(uiMailbox, debugMailbox);
  dispatcher.setRouter(&router);
  dispatcher.setModuleEnabled(ant_ui::protocol::Module::Debug, false);
  dispatcher.setModuleEnabled(ant_ui::protocol::Module::Calibration, false);
  dispatcher.setModuleEnabled(ant_ui::protocol::Module::Tool1, false);
  dispatcher.setModuleEnabled(ant_ui::protocol::Module::Tool2, false);
  dispatcher.setDebugCaptureEnabled(false);
  dispatcher.start();

  const QByteArray publish = QByteArrayLiteral(
      "\"op\":\"publish\",\"msg_type\":\"custom_msgs/State\","
      "\"content\":{\"mode\":\"data\",\"value\":1}");
  ASSERT_TRUE(queue->push(makeFrame(QByteArrayLiteral("{\"topic\":\"/chassis/a\",") + publish + "}")));
  ASSERT_TRUE(queue->push(makeFrame(QByteArrayLiteral("{\"topic\":\"/calib/a\",") + publish + "}")));
  ASSERT_TRUE(queue->push(makeFrame(QByteArrayLiteral("{\"topic\":\"/tool1/a\",") + publish + "}")));
  ASSERT_TRUE(queue->push(makeFrame(QByteArrayLiteral("{\"topic\":\"/tool2/a\",") + publish + "}")));
  // 主窗口状态栏话题不属于任何页面，必须绕过模块闸门。
  ASSERT_TRUE(queue->push(makeFrame(
      QByteArrayLiteral("{\"topic\":\"/signal_controller/active_code\",\"op\":\"publish\","
                        "\"msg_type\":\"std_msgs/String\","
                        "\"content\":{\"mode\":\"data\",\"data\":\"E01\"}}"))));

  ASSERT_TRUE(waitUntil([&uiMailbox]() { return uiMailbox->pendingFrames() > 0; }));
  QVector<ant_ui::protocol::UiFrame> frames;
  uiMailbox->drain(&frames, 32, 8);
  ASSERT_EQ(frames.size(), 1);
  EXPECT_EQ(frames.first().topic, QStringLiteral("/signal_controller/active_code"));
  EXPECT_GE(dispatcher.stats().framesGated, 4u);

  dispatcher.stop();
}

TEST(FrameDispatcher, DisabledCloudSkipsDecode)
{
  auto queue = std::make_shared<ant_ui::protocol::FrameQueue>();
  auto uiMailbox = std::make_shared<ant_ui::ui::UiMailbox>();
  auto debugMailbox = std::make_shared<ant_ui::ui::DebugMailbox>();
  ant_ui::protocol::TopicRouter router;

  ant_ui::protocol::FrameDispatcher dispatcher;
  dispatcher.setQueue(queue);
  dispatcher.setMailboxes(uiMailbox, debugMailbox);
  dispatcher.setRouter(&router);
  dispatcher.setCloudIngestEnabled(false);
  dispatcher.setDebugCaptureEnabled(false);

  int cloudSignals = 0;
  QObject::connect(&dispatcher, &ant_ui::protocol::FrameDispatcher::inlineCloudBytes,
                   [&cloudSignals](const QByteArray&, const QString&) { ++cloudSignals; });
  QVector<QJsonObject> controls;
  QObject::connect(&dispatcher, &ant_ui::protocol::FrameDispatcher::controlFrame,
                   [&controls](const QJsonObject& envelope, qint64) { controls.append(envelope); });
  dispatcher.start();

  ASSERT_TRUE(queue->push(makeFrame(
      QByteArrayLiteral("{\"topic\":\"/ant_ui/pointcloud\",\"op\":\"publish\","
                        "\"msg_type\":\"sensor_msgs/PointCloud2\","
                        "\"content\":{\"mode\":\"cloud\",\"points\":[[1,2,3]]}}"))));
  ASSERT_TRUE(queue->push(makeFrame(
      QByteArrayLiteral("{\"topic\":\"/ant_ui/link\",\"op\":\"pong\",\"msg_type\":\"ant_ui/Pong\","
                        "\"content\":{\"seq\":1}}"))));

  ASSERT_TRUE(waitUntil([&controls]() { return controls.size() == 1; }));
  EXPECT_EQ(cloudSignals, 0);
  EXPECT_GE(dispatcher.stats().framesGated, 1u);
  EXPECT_EQ(uiMailbox->pendingFrames(), 0);

  dispatcher.stop();
}

TEST(FrameDispatcher, RosPointCloudTopicRequiresCloudChannel)
{
  auto queue = std::make_shared<ant_ui::protocol::FrameQueue>();
  ant_ui::protocol::FrameDispatcher dispatcher;
  dispatcher.setQueue(queue);
  dispatcher.setCloudIngestEnabled(false);

  QString receivedTopic;
  QVector<QByteArray> received;
  QObject::connect(&dispatcher, &ant_ui::protocol::FrameDispatcher::pointCloudTopicFrame,
                   [&](const QString& topic, const QByteArray& body, qint64) {
                     receivedTopic = topic;
                     received.append(body);
                   });
  dispatcher.start();

  const QString topic = QStringLiteral("/forklift_perception/points_fused");
  const QByteArray message(1024 * 1024, '\0');
  const QByteArray body = QByteArrayLiteral("ANTROS1\n") + topic.toUtf8() + '\0' + message;
  auto wrongChannel = makeFrame(body);
  wrongChannel.channel = 1;
  auto cloudChannel = makeFrame(body);
  cloudChannel.channel = 3;
  ASSERT_TRUE(queue->push(wrongChannel));
  ASSERT_TRUE(queue->push(cloudChannel));
  ASSERT_TRUE(waitUntil([&dispatcher, &received]() {
    return dispatcher.stats().parseErrors == 1 && received.size() == 1;
  }));
  EXPECT_EQ(receivedTopic, topic);
  EXPECT_EQ(received.first(), message);
  dispatcher.stop();
}

TEST(FrameDispatcher, RoutesBinaryPreviewFromVehicle)
{
  auto queue = std::make_shared<ant_ui::protocol::FrameQueue>();
  ant_ui::protocol::FrameDispatcher dispatcher;
  dispatcher.setQueue(queue);
  dispatcher.setPerceptionEnabled(true);

  QVector<QByteArray> received;
  QStringList issues;
  QObject::connect(&dispatcher, &ant_ui::protocol::FrameDispatcher::perceptionCloudFrame,
                   [&](const QByteArray& body, int channel, qint64) {
                     EXPECT_EQ(channel, 3);
                     received.append(body);
                   });
  QObject::connect(&dispatcher, &ant_ui::protocol::FrameDispatcher::protocolIssue,
                   [&](const QString& issue) { issues.append(issue); });
  dispatcher.start();

  const QByteArray body = QByteArrayLiteral("ANTPC1\r\n") + QByteArray(32, '\0');
  auto preview = makeFrame(body);
  preview.channel = 3;
  ASSERT_TRUE(queue->push(preview));
  ASSERT_TRUE(waitUntil([&received, &issues]() { return !received.isEmpty() || !issues.isEmpty(); }));
  EXPECT_EQ(received, QVector<QByteArray>{body});
  EXPECT_EQ(dispatcher.stats().parseErrors, 0u);

  dispatcher.setPerceptionEnabled(false);
  ASSERT_TRUE(queue->push(preview));
  preview.channel = 1;
  ASSERT_TRUE(queue->push(preview));
  ASSERT_TRUE(waitUntil([&issues]() { return !issues.isEmpty(); }));
  EXPECT_EQ(received.size(), 1);
  ASSERT_EQ(issues.size(), 1);
  EXPECT_EQ(issues.first(), QStringLiteral("感知预览点云帧必须使用通道 3"));
  dispatcher.stop();
}

int main(int argc, char** argv)
{
  ::testing::InitGoogleTest(&argc, argv);
  QCoreApplication app(argc, argv);
  return RUN_ALL_TESTS();
}

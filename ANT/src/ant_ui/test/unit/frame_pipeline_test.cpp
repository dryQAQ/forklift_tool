#include <gtest/gtest.h>

#include <QByteArray>
#include <QJsonObject>

#include "ant_ui/protocol/frame_queue.h"
#include "ant_ui/protocol/frame_types.h"
#include "ant_ui/protocol/topic_router.h"
#include "ant_ui/ui/ui_mailbox.h"
#include "ant_ui/ui/ui_router.h"

namespace
{

ant_ui::protocol::InboundFrame makeFrame(const QByteArray& body, int channel = 1)
{
  ant_ui::protocol::InboundFrame frame;
  frame.body = body;
  frame.rawPreview = body.left(64);
  frame.frameBytes = body.size() + 8;
  frame.channel = channel;
  return frame;
}

ant_ui::protocol::UiFrame makeUiFrame(const QString& topic, ant_ui::protocol::Module module,
                                     const QJsonObject& content = QJsonObject())
{
  ant_ui::protocol::UiFrame frame;
  frame.topic = topic;
  frame.op = QStringLiteral("publish");
  frame.msgType = QStringLiteral("std_msgs/String");
  frame.content = content;
  frame.module = module;
  frame.frameBytes = 128;
  frame.receivedAtMs = 1;
  return frame;
}

}  // namespace

TEST(FrameQueue, BoundsMemoryAndDropsOldest)
{
  ant_ui::protocol::FrameQueue::Limits limits;
  limits.maxBytesPerQueue = 1024;
  limits.maxFramesPerQueue = 100;
  ant_ui::protocol::FrameQueue queue(limits);

  for (int i = 0; i < 20; ++i)
  {
    queue.push(makeFrame(QByteArray(200, 'x')));
  }

  EXPECT_LE(queue.bytes(), 1024);
  EXPECT_LE(queue.size(), 4);
  EXPECT_EQ(queue.pushedFrames(), 20u);
  EXPECT_GT(queue.droppedFrames(), 0u);
}

TEST(FrameQueue, PrioritizesFileAndCloudChannels)
{
  ant_ui::protocol::FrameQueue queue;
  EXPECT_TRUE(queue.push(makeFrame(QByteArray("normal"), 1)));
  EXPECT_TRUE(queue.push(makeFrame(QByteArray("file"), 2)));
  EXPECT_TRUE(queue.push(makeFrame(QByteArray("cloud"), 3)));

  ant_ui::protocol::InboundFrame frame;
  ASSERT_TRUE(queue.pop(&frame));
  EXPECT_EQ(frame.body, QByteArray("file"));
  ASSERT_TRUE(queue.pop(&frame));
  EXPECT_EQ(frame.body, QByteArray("cloud"));
  ASSERT_TRUE(queue.pop(&frame));
  EXPECT_EQ(frame.body, QByteArray("normal"));
  EXPECT_FALSE(queue.pop(&frame));
}

TEST(UiMailbox, LatestKeepsOnlyNewestPerTopic)
{
  ant_ui::ui::UiMailbox mailbox;
  QJsonObject first;
  first.insert(QStringLiteral("v"), 1);
  QJsonObject second;
  second.insert(QStringLiteral("v"), 2);
  mailbox.post(makeUiFrame(QStringLiteral("/current_pose"), ant_ui::protocol::Module::Debug, first),
               ant_ui::ui::UiMailbox::Policy::Latest);
  mailbox.post(makeUiFrame(QStringLiteral("/current_pose"), ant_ui::protocol::Module::Debug, second),
               ant_ui::ui::UiMailbox::Policy::Latest);

  QVector<ant_ui::protocol::UiFrame> frames;
  mailbox.drain(&frames, 16, 8);
  ASSERT_EQ(frames.size(), 1);
  EXPECT_EQ(frames.first().content.toObject().value(QStringLiteral("v")).toInt(), 2);
}

TEST(UiMailbox, QueueDropsOldestWhenFull)
{
  ant_ui::ui::UiMailbox::Limits limits;
  limits.maxFrames = 2;
  limits.maxBytes = 1024 * 1024;
  ant_ui::ui::UiMailbox mailbox(limits);
  mailbox.post(makeUiFrame(QStringLiteral("/a"), ant_ui::protocol::Module::Tool1),
               ant_ui::ui::UiMailbox::Policy::Queue);
  mailbox.post(makeUiFrame(QStringLiteral("/b"), ant_ui::protocol::Module::Tool1),
               ant_ui::ui::UiMailbox::Policy::Queue);
  mailbox.post(makeUiFrame(QStringLiteral("/c"), ant_ui::protocol::Module::Tool1),
               ant_ui::ui::UiMailbox::Policy::Queue);

  QVector<ant_ui::protocol::UiFrame> frames;
  mailbox.drain(&frames, 16, 8);
  ASSERT_EQ(frames.size(), 2);
  EXPECT_EQ(frames.at(0).topic, QStringLiteral("/b"));
  EXPECT_EQ(frames.at(1).topic, QStringLiteral("/c"));
  EXPECT_GT(mailbox.droppedFrames(), 0u);
}

TEST(UiRouter, GroupsByModuleAndUsesFallback)
{
  ant_ui::ui::UiRouter router;
  QVector<QString> tool1Topics;
  QVector<QString> fallbackTopics;
  router.registerSink(ant_ui::protocol::Module::Tool1,
                      [&tool1Topics](const QVector<ant_ui::protocol::UiFrame>& frames) {
                        for (const auto& frame : frames) tool1Topics.append(frame.topic);
                      });
  router.setFallback([&fallbackTopics](const QVector<ant_ui::protocol::UiFrame>& frames) {
    for (const auto& frame : frames) fallbackTopics.append(frame.topic);
  });

  QVector<ant_ui::protocol::UiFrame> frames;
  frames.append(makeUiFrame(QStringLiteral("/tool1/a"), ant_ui::protocol::Module::Tool1));
  frames.append(makeUiFrame(QStringLiteral("/tool1/b"), ant_ui::protocol::Module::Tool1));
  frames.append(makeUiFrame(QStringLiteral("/tool2/a"), ant_ui::protocol::Module::Tool2));
  router.dispatch(frames);

  EXPECT_EQ(tool1Topics.size(), 2);
  EXPECT_EQ(fallbackTopics.size(), 1);
}

int main(int argc, char** argv)
{
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}

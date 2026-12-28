// 工具1 协议调试台页面冒烟：分区/过滤/暂停/清空/网关状态。
#include <gtest/gtest.h>

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTableWidget>

#include "ant_ui/debug/debug_frame_store.h"
#include "ant_ui/ui/tool1_debug_page.h"

using ant_ui::debug::DebugFrameStore;
using ant_ui::debug::IncomingFrame;
using ant_ui::ui::Tool1DebugPage;

namespace
{

QByteArray publishBody(const QString& topic, const QString& marker, bool routeValid = true)
{
  Q_UNUSED(routeValid);
  QJsonObject object;
  object.insert(QStringLiteral("topic"), topic);
  object.insert(QStringLiteral("op"), QStringLiteral("publish"));
  object.insert(QStringLiteral("msg_type"), QStringLiteral("custom_msgs/ObjectArray"));
  object.insert(QStringLiteral("content"),
                QJsonObject{{QStringLiteral("mode"), QStringLiteral("data")},
                            {QStringLiteral("marker"), marker}});
  return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

QByteArray pongBody()
{
  QJsonObject content;
  content.insert(QStringLiteral("seq"), 3);
  content.insert(QStringLiteral("rx_frames"), 42);
  content.insert(QStringLiteral("dropped"), 0);
  content.insert(QStringLiteral("topics"), QJsonArray{QJsonObject{{QStringLiteral("topic"),
                                                                    QStringLiteral("/current_pose")},
                                                                   {QStringLiteral("tid"), 1},
                                                                   {QStringLiteral("rate_hz"), 10}}});
  QJsonObject object;
  object.insert(QStringLiteral("topic"), QStringLiteral("/ant_ui/link"));
  object.insert(QStringLiteral("op"), QStringLiteral("pong"));
  object.insert(QStringLiteral("msg_type"), QStringLiteral("ant_ui/Pong"));
  object.insert(QStringLiteral("content"), content);
  return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

IncomingFrame incoming(const QByteArray& body, bool routeValid = true)
{
  IncomingFrame frame;
  frame.body = body;
  frame.raw = QByteArrayLiteral("\xAA\x55\x00\x00\x00\x00\x00\x00") + body;
  frame.frameBytes = frame.raw.size();
  frame.routeValid = routeValid;
  frame.routed = routeValid;
  if (routeValid)
  {
    frame.routeModule = QStringLiteral("工具1");
  }
  return frame;
}

template <typename T>
T* find(QWidget& page, const char* name)
{
  T* widget = page.findChild<T*>(QString::fromLatin1(name));
  EXPECT_NE(widget, nullptr) << "缺少控件：" << name;
  return widget;
}

void feedStandardSet(Tool1DebugPage& page)
{
  page.recordIncomingFrame(
      incoming(publishBody(QStringLiteral("/perception/a"), QStringLiteral("A"))));
  page.recordIncomingFrame(
      incoming(publishBody(QStringLiteral("/perception/b"), QStringLiteral("B"))));
  page.recordIncomingFrame(incoming(pongBody(), false));
  page.recordIncomingFrame(incoming(QByteArrayLiteral("{bad json")));
  page.refreshViews();
}

}  // namespace

TEST(Tool1DebugPage, ShowsRosAndIntegrationInSeparateTables)
{
  Tool1DebugPage page;
  feedStandardSet(page);

  QTableWidget* topics = find<QTableWidget>(page, "tool1TopicTable");
  QTableWidget* events = find<QTableWidget>(page, "tool1EventTable");
  ASSERT_NE(topics, nullptr);
  ASSERT_NE(events, nullptr);
  EXPECT_EQ(topics->rowCount(), 2);
  EXPECT_EQ(events->rowCount(), 2);

  QPlainTextEdit* content = find<QPlainTextEdit>(page, "tool1ContentView");
  QPlainTextEdit* raw = find<QPlainTextEdit>(page, "tool1RawView");
  ASSERT_NE(content, nullptr);
  ASSERT_NE(raw, nullptr);
  EXPECT_TRUE(content->toPlainText().contains(QStringLiteral("marker")));
  EXPECT_TRUE(raw->toPlainText().contains(QStringLiteral("AA 55")));

  const QLabel* counters = find<QLabel>(page, "tool1Counters");
  ASSERT_NE(counters, nullptr);
  EXPECT_TRUE(counters->text().contains(QStringLiteral("已收 4")));
  EXPECT_TRUE(counters->text().contains(QStringLiteral("ROS 2")));
  EXPECT_TRUE(counters->text().contains(QStringLiteral("整合 2")));
  EXPECT_TRUE(counters->text().contains(QStringLiteral("异常 1")));
}

TEST(Tool1DebugPage, FiltersApplyToBothTables)
{
  Tool1DebugPage page;
  feedStandardSet(page);

  QComboBox* topicFilter = find<QComboBox>(page, "tool1TopicFilter");
  QLineEdit* keyword = find<QLineEdit>(page, "tool1KeywordFilter");
  QCheckBox* problems = find<QCheckBox>(page, "tool1ProblemsOnly");
  QTableWidget* topics = find<QTableWidget>(page, "tool1TopicTable");
  QTableWidget* events = find<QTableWidget>(page, "tool1EventTable");

  const int index = topicFilter->findData(QStringLiteral("/perception/a"));
  ASSERT_GE(index, 0);
  topicFilter->setCurrentIndex(index);
  page.refreshViews();
  EXPECT_EQ(topics->rowCount(), 1);
  EXPECT_EQ(events->rowCount(), 0);

  topicFilter->setCurrentIndex(0);
  keyword->setText(QStringLiteral("pong"));
  page.refreshViews();
  EXPECT_EQ(topics->rowCount(), 0);
  EXPECT_EQ(events->rowCount(), 1);

  keyword->clear();
  problems->setChecked(true);
  page.refreshViews();
  EXPECT_EQ(topics->rowCount(), 0);
  EXPECT_EQ(events->rowCount(), 1);
}

TEST(Tool1DebugPage, DefaultPausedHidesBufferedFramesUntilContinue)
{
  Tool1DebugPage page;
  QPushButton* pause = find<QPushButton>(page, "tool1PauseButton");
  QLabel* paused = find<QLabel>(page, "tool1PausedHint");
  QLabel* counters = find<QLabel>(page, "tool1Counters");
  QTableWidget* topics = find<QTableWidget>(page, "tool1TopicTable");
  ASSERT_NE(pause, nullptr);
  ASSERT_NE(paused, nullptr);
  ASSERT_NE(counters, nullptr);
  ASSERT_NE(topics, nullptr);

  // 默认就是暂停态：按钮显示「继续」且处于按下状态。
  EXPECT_TRUE(pause->isChecked());
  EXPECT_TRUE(pause->text().contains(QStringLiteral("继续")));
  EXPECT_FALSE(paused->text().isEmpty());

  page.recordIncomingFrame(
      incoming(publishBody(QStringLiteral("/perception/a"), QStringLiteral("A"))));
  EXPECT_EQ(topics->rowCount(), 0);

  // 首次显示也不铺暂停期间缓冲的历史帧，只更新链路/计数。
  page.show();
  QApplication::processEvents();
  EXPECT_EQ(topics->rowCount(), 0);
  EXPECT_TRUE(counters->text().contains(QStringLiteral("已收 1")));
  EXPECT_TRUE(paused->text().contains(QStringLiteral("1")));

  pause->click();
  EXPECT_FALSE(pause->isChecked());
  EXPECT_TRUE(pause->text().contains(QStringLiteral("暂停")));
  EXPECT_TRUE(paused->text().isEmpty());
  EXPECT_EQ(topics->rowCount(), 1);
  EXPECT_TRUE(counters->text().contains(QStringLiteral("已收 1")));
}

TEST(Tool1DebugPage, PauseKeepsReceivingAndClearResetsCounters)
{
  Tool1DebugPage page;
  QPushButton* pause = find<QPushButton>(page, "tool1PauseButton");
  QPushButton* clear = find<QPushButton>(page, "tool1ClearButton");
  QLabel* counters = find<QLabel>(page, "tool1Counters");
  QLabel* paused = find<QLabel>(page, "tool1PausedHint");
  QTableWidget* topics = find<QTableWidget>(page, "tool1TopicTable");

  ASSERT_NE(pause, nullptr);
  ASSERT_TRUE(pause->isChecked());
  page.show();
  QApplication::processEvents();
  pause->click();  // 默认暂停 → 继续
  ASSERT_FALSE(pause->isChecked());

  page.recordIncomingFrame(
      incoming(publishBody(QStringLiteral("/perception/a"), QStringLiteral("A"))));
  page.refreshViews();
  EXPECT_EQ(topics->rowCount(), 1);

  pause->click();
  EXPECT_TRUE(pause->text().contains(QStringLiteral("继续")));
  page.recordIncomingFrame(
      incoming(publishBody(QStringLiteral("/perception/b"), QStringLiteral("B"))));
  EXPECT_FALSE(paused->text().isEmpty());

  pause->click();
  page.refreshViews();
  EXPECT_TRUE(counters->text().contains(QStringLiteral("已收 2")));

  clear->click();
  page.refreshViews();
  EXPECT_TRUE(counters->text().contains(QStringLiteral("已收 0")));
  EXPECT_EQ(topics->rowCount(), 0);
}

TEST(Tool1DebugPage, GatewayPongUpdatesStatusAndTopicTable)
{
  Tool1DebugPage page;
  QJsonObject discovery;
  discovery.insert(QStringLiteral("enabled"), true);
  discovery.insert(QStringLiteral("active"), 6);
  discovery.insert(QStringLiteral("max_topics"), 64);
  discovery.insert(QStringLiteral("oversized_dropped"), 1);

  QJsonArray topics;
  QJsonObject topic;
  topic.insert(QStringLiteral("topic"), QStringLiteral("/current_pose"));
  topic.insert(QStringLiteral("tid"), 1);
  topic.insert(QStringLiteral("rate_hz"), 10);
  topic.insert(QStringLiteral("dynamic"), true);
  topics.append(topic);

  QJsonObject content;
  content.insert(QStringLiteral("capabilities"),
                 QJsonArray{QStringLiteral("dynamic-topics"),
                            QStringLiteral("file-service")});
  content.insert(QStringLiteral("discovery"), discovery);
  content.insert(QStringLiteral("topics"), topics);
  content.insert(QStringLiteral("rx_frames"), 42);
  content.insert(QStringLiteral("dropped"), 2);
  content.insert(QStringLiteral("uptime_ms"), 61000);
  content.insert(QStringLiteral("clients"), 1);
  content.insert(QStringLiteral("fs_root"), QStringLiteral("/home/robot/MAPS"));

  page.setClientState(QStringLiteral("192.168.1.100:9100"), true, true,
                      QStringLiteral("正常"), 3, 0);
  page.setGatewayPong(content);
  page.refreshViews();

  QTableWidget* gatewayTopics =
      find<QTableWidget>(page, "tool1GatewayTopicTable");
  QLabel* capabilities = find<QLabel>(page, "tool1Capabilities");
  QLabel* stats = find<QLabel>(page, "tool1GatewayStats");
  ASSERT_NE(gatewayTopics, nullptr);
  ASSERT_NE(capabilities, nullptr);
  ASSERT_NE(stats, nullptr);
  EXPECT_EQ(gatewayTopics->rowCount(), 1);
  EXPECT_EQ(gatewayTopics->item(0, 0)->text(), QStringLiteral("/current_pose"));
  EXPECT_TRUE(capabilities->text().contains(QStringLiteral("dynamic-topics")));
  EXPECT_TRUE(stats->text().contains(QStringLiteral("rx_frames 42")));
  EXPECT_TRUE(stats->text().contains(QStringLiteral("fs_root")));

  page.resetGateway();
  page.refreshViews();
  EXPECT_EQ(gatewayTopics->rowCount(), 0);
  EXPECT_TRUE(capabilities->text().contains(QStringLiteral("未收到网关 pong")));
}

TEST(Tool1DebugPage, ServerAndClientStateLabels)
{
  Tool1DebugPage page;
  page.setServerState(QStringLiteral("监听 0.0.0.0:9201"), true, 2);
  page.setClientState(QStringLiteral("192.168.1.100:9100"), true, true,
                      QStringLiteral("正常"), 3, 0);
  page.setSubscriptionInfo(QStringLiteral("/tmp/topics.json"), true, 3, true);
  page.refreshViews();

  const QLabel* server = find<QLabel>(page, "tool1ServerStatus");
  const QLabel* client = find<QLabel>(page, "tool1ClientStatus");
  const QLabel* subscription = find<QLabel>(page, "tool1Subscription");
  ASSERT_NE(server, nullptr);
  ASSERT_NE(client, nullptr);
  ASSERT_NE(subscription, nullptr);
  EXPECT_TRUE(server->text().contains(QStringLiteral("9201")));
  EXPECT_TRUE(server->text().contains(QStringLiteral("连接 2")));
  EXPECT_TRUE(client->text().contains(QStringLiteral("RTT 3")));
  EXPECT_TRUE(subscription->text().contains(QStringLiteral("list，3 条")));
  EXPECT_TRUE(subscription->text().contains(QStringLiteral("已下发")));
}

int main(int argc, char** argv)
{
  qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));
  QApplication app(argc, argv);
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}

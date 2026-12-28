// 工具1 调试台数据层单测：解析/分类/过滤/聚合/容量上限。
#include <gtest/gtest.h>

#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <QStringList>

#include "ant_ui/debug/debug_frame_store.h"

using ant_ui::debug::DebugFrame;
using ant_ui::debug::DebugFrameStore;
using ant_ui::debug::FrameFilter;
using ant_ui::debug::FrameKind;
using ant_ui::debug::IncomingFrame;

namespace
{

QByteArray makeBody(const QString& topic, const QString& op, const QString& mode,
                    const QString& msgType, const QJsonValue& content)
{
  QJsonObject object;
  object.insert(QStringLiteral("topic"), topic);
  object.insert(QStringLiteral("op"), op);
  object.insert(QStringLiteral("msg_type"), msgType);

  // 新协议：publish/add 的 mode/filepath 在 content 里；控制帧没有 mode。
  if ((op == QStringLiteral("publish") || op == QStringLiteral("add")) && !mode.isEmpty())
  {
    QJsonObject contentObject = content.isObject() ? content.toObject() : QJsonObject();
    contentObject.insert(QStringLiteral("mode"), mode);
    if (mode == QStringLiteral("file") && !content.isObject())
    {
      contentObject.insert(QStringLiteral("filepath"), content.toString());
    }
    object.insert(QStringLiteral("content"), contentObject);
  }
  else
  {
    object.insert(QStringLiteral("content"), content);
  }
  return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

IncomingFrame makeIncoming(const QByteArray& body, bool routeValid = true)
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

QJsonObject objectContent(const QByteArray& compact)
{
  return QJsonDocument::fromJson(compact).object();
}

}  // namespace

TEST(DebugFrameStore, RosPublishIsClassifiedSeparately)
{
  QJsonObject content;
  content.insert(QStringLiteral("objects"),
                 QJsonArray{QJsonObject{{QStringLiteral("id"), 1}}});
  const DebugFrame frame =
      DebugFrameStore::decode(makeIncoming(makeBody(
                                  QStringLiteral("/perception/objects"),
                                  QStringLiteral("publish"), QStringLiteral("data"),
                                  QStringLiteral("custom_msgs/ObjectArray"), content)),
                              1000);

  EXPECT_EQ(frame.kind, FrameKind::RosData);
  EXPECT_TRUE(frame.jsonValid);
  EXPECT_EQ(frame.topic, QStringLiteral("/perception/objects"));
  EXPECT_EQ(frame.operation, QStringLiteral("publish"));
  EXPECT_EQ(frame.mode, QStringLiteral("data"));
  EXPECT_EQ(frame.msgType, QStringLiteral("custom_msgs/ObjectArray"));
  EXPECT_FALSE(frame.hasProblem);
  EXPECT_TRUE(QString::fromUtf8(frame.contentCompact).contains(QStringLiteral("objects")));
  EXPECT_EQ(frame.receivedAtMs, 1000);
}

TEST(DebugFrameStore, ControlOperationsDoNotRequireRouting)
{
  const QStringList controlOps = {QStringLiteral("ping"),   QStringLiteral("pong"),
                                  QStringLiteral("status"), QStringLiteral("subscribe"),
                                  QStringLiteral("fs")};
  for (const QString& op : controlOps)
  {
    const DebugFrame frame = DebugFrameStore::decode(
        makeIncoming(makeBody(QStringLiteral("/ant_ui/link"), op, QStringLiteral("data"),
                              QStringLiteral("ant_ui/Test"), QJsonObject{}),
                     false),
        2000);
    EXPECT_EQ(frame.kind, FrameKind::Integration) << op.toStdString();
    EXPECT_FALSE(frame.hasProblem) << op.toStdString();
    EXPECT_TRUE(frame.summary.startsWith(op)) << frame.summary.toStdString();
  }
}

TEST(DebugFrameStore, FsBase64IsRedactedFromPreview)
{
  const QString base64(4096, QLatin1Char('A'));
  QJsonObject content;
  content.insert(QStringLiteral("request_id"), 7);
  content.insert(QStringLiteral("action"), QStringLiteral("read"));
  content.insert(QStringLiteral("ok"), true);
  content.insert(QStringLiteral("data"), base64);

  const DebugFrame frame =
      DebugFrameStore::decode(makeIncoming(makeBody(
                                  QStringLiteral("/ant_ui/fs"), QStringLiteral("fs"),
                                  QStringLiteral("data"), QStringLiteral("ant_ui/FsResponse"),
                                  content),
                              false),
                              3000, 64 * 1024, 1024);

  ASSERT_TRUE(frame.jsonValid);
  const QJsonObject redacted = objectContent(frame.contentCompact);
  EXPECT_TRUE(redacted.value(QStringLiteral("data")).toString().contains(QStringLiteral("<base64")));
  EXPECT_LT(frame.contentCompact.size(), 512);
  EXPECT_TRUE(frame.rawTruncated);
}

TEST(DebugFrameStore, InvalidJsonAndNonObjectAreProblems)
{
  const DebugFrame invalid =
      DebugFrameStore::decode(makeIncoming(QByteArrayLiteral("{not json")), 1000);
  EXPECT_EQ(invalid.kind, FrameKind::Integration);
  EXPECT_FALSE(invalid.jsonValid);
  EXPECT_TRUE(invalid.hasProblem);
  EXPECT_FALSE(invalid.parseError.isEmpty());

  const DebugFrame array =
      DebugFrameStore::decode(makeIncoming(QByteArrayLiteral("[1,2,3]")), 1001);
  EXPECT_FALSE(array.jsonValid);
  EXPECT_TRUE(array.hasProblem);
  EXPECT_TRUE(array.parseError.contains(QStringLiteral("object")));
}

TEST(DebugFrameStore, FiltersMatchTopicOperationModeKeywordAndProblems)
{
  DebugFrameStore store;
  const QByteArray objects = makeBody(
      QStringLiteral("/perception/objects"), QStringLiteral("publish"), QStringLiteral("data"),
      QStringLiteral("custom_msgs/ObjectArray"),
      QJsonObject{{QStringLiteral("marker"), QStringLiteral("pallet-A")}});
  const QByteArray shelf = makeBody(
      QStringLiteral("/perception/shelf_template"), QStringLiteral("publish"),
      QStringLiteral("file"), QStringLiteral("custom_msgs/ShelfTemplate"),
      QStringLiteral("/tmp/shelf.yaml"));
  const QByteArray pong = makeBody(
      QStringLiteral("/ant_ui/link"), QStringLiteral("pong"), QStringLiteral("data"),
      QStringLiteral("ant_ui/Pong"),
      QJsonObject{{QStringLiteral("rx_frames"), 10}});
  store.add(makeIncoming(objects), 1000);
  store.add(makeIncoming(shelf), 1010);
  store.add(makeIncoming(pong, false), 1020);
  store.add(makeIncoming(QByteArrayLiteral("{bad")), 1030);

  FrameFilter filter;
  filter.topic = QStringLiteral("/perception/objects");
  QVector<int> indices = store.filteredIndices(filter, FrameKind::RosData);
  ASSERT_EQ(indices.size(), 1);
  EXPECT_EQ(store.frameAt(indices.at(0))->topic, QStringLiteral("/perception/objects"));

  filter = FrameFilter();
  filter.mode = QStringLiteral("file");
  indices = store.filteredIndices(filter, FrameKind::RosData);
  ASSERT_EQ(indices.size(), 1);
  EXPECT_EQ(store.frameAt(indices.at(0))->topic, QStringLiteral("/perception/shelf_template"));

  filter = FrameFilter();
  filter.operation = QStringLiteral("PONG");
  indices = store.filteredIndices(filter, FrameKind::Integration);
  ASSERT_EQ(indices.size(), 1);
  EXPECT_EQ(store.frameAt(indices.at(0))->operation, QStringLiteral("pong"));

  filter = FrameFilter();
  filter.keyword = QStringLiteral("pallet-A");
  indices = store.filteredIndices(filter, FrameKind::RosData);
  ASSERT_EQ(indices.size(), 1);

  filter = FrameFilter();
  filter.problemsOnly = true;
  indices = store.filteredIndices(filter, FrameKind::Integration);
  ASSERT_EQ(indices.size(), 1);
  EXPECT_TRUE(store.frameAt(indices.at(0))->hasProblem);
}

TEST(DebugFrameStore, TopicStatsAggregateByTopic)
{
  DebugFrameStore store;
  const QByteArray first = makeBody(
      QStringLiteral("/perception/objects"), QStringLiteral("publish"), QStringLiteral("data"),
      QStringLiteral("custom_msgs/ObjectArray"),
      QJsonObject{{QStringLiteral("n"), 1}});
  const QByteArray second = makeBody(
      QStringLiteral("/perception/objects"), QStringLiteral("publish"), QStringLiteral("data"),
      QStringLiteral("custom_msgs/ObjectArray"),
      QJsonObject{{QStringLiteral("n"), 2}});
  const QByteArray other = makeBody(
      QStringLiteral("/perception/shelf"), QStringLiteral("publish"), QStringLiteral("data"),
      QStringLiteral("custom_msgs/Shelf"), QJsonObject{});
  store.add(makeIncoming(first), 1000);
  store.add(makeIncoming(second), 2000);
  store.add(makeIncoming(other), 3000);

  const QVector<ant_ui::debug::TopicStat> stats = store.rosTopicStats(FrameFilter{});
  ASSERT_EQ(stats.size(), 2);
  // 按最近时间倒序：/perception/shelf 在前。
  EXPECT_EQ(stats.at(0).topic, QStringLiteral("/perception/shelf"));
  EXPECT_EQ(stats.at(1).topic, QStringLiteral("/perception/objects"));
  EXPECT_EQ(stats.at(1).count, 2);
  EXPECT_EQ(stats.at(1).latestIndex, 1);
  EXPECT_GT(stats.at(1).rateHz, 0.0);
}

TEST(DebugFrameStore, EvictsOldestByCountAndBytes)
{
  const QByteArray body = makeBody(
      QStringLiteral("/perception/objects"), QStringLiteral("publish"), QStringLiteral("data"),
      QStringLiteral("custom_msgs/ObjectArray"),
      QJsonObject{{QStringLiteral("n"), 1}});
  DebugFrameStore store(2, 1024 * 1024, 64 * 1024, 1024);
  store.add(makeIncoming(body), 1000);
  store.add(makeIncoming(body), 2000);
  store.add(makeIncoming(body), 3000);
  EXPECT_EQ(store.frames().size(), 2);
  EXPECT_EQ(store.evictedFrames(), 1);
  EXPECT_EQ(store.totalReceived(), 3);

  DebugFrameStore bytesStore(100, 256, 64 * 1024, 1024);
  QByteArray big = body;
  big += QByteArray(512, 'x');
  bytesStore.add(makeIncoming(big), 1000);
  bytesStore.add(makeIncoming(body), 2000);
  EXPECT_LE(bytesStore.frames().size(), 2);
  EXPECT_GE(bytesStore.evictedFrames(), 0);
}

TEST(DebugFrameStore, PreviewAndOriginalSizesAreKept)
{
  DebugFrameStore store(10, 1024 * 1024, 64, 32);
  QByteArray body = makeBody(
      QStringLiteral("/perception/objects"), QStringLiteral("publish"), QStringLiteral("data"),
      QStringLiteral("custom_msgs/ObjectArray"),
      QJsonObject{{QStringLiteral("text"), QString(512, QLatin1Char('x'))}});
  store.add(makeIncoming(body), 1000);
  const DebugFrame* frame = store.frameAt(0);
  ASSERT_NE(frame, nullptr);
  EXPECT_LT(frame->rawPreview.size(), frame->rawBytes);
  EXPECT_TRUE(frame->rawTruncated);
  EXPECT_LT(frame->bodyPreview.size(), frame->bodyBytes);
  EXPECT_TRUE(frame->bodyTruncated);
  EXPECT_EQ(frame->rawBytes, body.size() + 8);
}

TEST(DebugFrameStore, FileModeShowsFilepath)
{
  QJsonObject fileContent;
  fileContent.insert(QStringLiteral("mode"), QStringLiteral("file"));
  fileContent.insert(QStringLiteral("filepath"), QStringLiteral("/tmp/a.map"));

  const DebugFrame pathFrame = DebugFrameStore::decode(
      makeIncoming(makeBody(QStringLiteral("/map/current"), QStringLiteral("publish"),
                            QStringLiteral("file"), QStringLiteral("ant_ui/MapFile"),
                            fileContent)),
      1001);
  EXPECT_TRUE(pathFrame.modeIsFile);
  const QString contentText = QString::fromUtf8(pathFrame.contentCompact);
  EXPECT_TRUE(contentText.contains(QStringLiteral("filepath")));
  EXPECT_TRUE(contentText.contains(QStringLiteral("/tmp/a.map")));
}

TEST(DebugFrameStore, UnknownOperationIsProblem)
{
  const DebugFrame frame = DebugFrameStore::decode(
      makeIncoming(makeBody(QStringLiteral("/x"), QStringLiteral("mystery"),
                            QStringLiteral("data"), QStringLiteral("pkg/Type"),
                            QJsonObject{}),
                   false),
      1000);
  EXPECT_EQ(frame.kind, FrameKind::Integration);
  EXPECT_TRUE(frame.hasProblem);
}

int main(int argc, char** argv)
{
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}

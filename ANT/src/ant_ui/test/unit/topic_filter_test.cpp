/**
 * @file topic_filter_test.cpp
 * @brief 软件侧话题订阅配置（ant_ui.json 的 topics 段）解析与校验
 */
#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include "ant_ui/protocol/topic_filter.h"

using ant_ui::protocol::TopicFilter;

namespace {

TopicFilter parse(const QByteArray& json, QString* error = nullptr) {
  TopicFilter filter;
  QString localError;
  const bool ok = TopicFilter::parseJson(json, &filter, &localError);
  if (error != nullptr) *error = localError;
  if (!ok) {
    // 解析失败时返回一个空对象，调用方用 error 判断
    return TopicFilter();
  }
  return filter;
}

/** @brief 把内容写进临时目录；失败返回空。 */
QString writeFile(const QDir& dir, const QString& name, const QByteArray& content) {
  const QString path = dir.filePath(name);
  QFile file(path);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return QString();
  file.write(content);
  file.close();
  return path;
}

}  // namespace

TEST(TopicFilter, ParsesListMode) {
  const QByteArray json = R"({
    "version": 1,
    "mode": "list",
    "topics": [
      {"name": "/task/*", "rate_hz": 5},
      {"name": "/current_pose"},
      "/chassis/*"
    ]
  })";

  QString error;
  const TopicFilter filter = parse(json, &error);
  ASSERT_TRUE(error.isEmpty()) << error.toStdString();
  EXPECT_TRUE(filter.isList());
  ASSERT_EQ(filter.rules().size(), 3);
  EXPECT_EQ(filter.rules()[0].name, QString::fromLatin1("/task/*"));
  EXPECT_EQ(filter.rules()[0].rateHz, 5);
  EXPECT_EQ(filter.rules()[2].name, QString::fromLatin1("/chassis/*"));

  const QStringList entries = filter.entries();
  EXPECT_EQ(entries.size(), 3);
  const QHash<QString, int> rates = filter.rates();
  EXPECT_EQ(rates.size(), 1);
  EXPECT_EQ(rates.value(QString::fromLatin1("/task/*")), 5);
}

TEST(TopicFilter, ModeAllSkipsTopics) {
  const QByteArray json = R"({"version": 1, "mode": "all"})";
  QString error;
  const TopicFilter filter = parse(json, &error);
  ASSERT_TRUE(error.isEmpty()) << error.toStdString();
  EXPECT_FALSE(filter.isList());
  EXPECT_TRUE(filter.rules().isEmpty());
}

TEST(TopicFilter, EmptyListMeansNothing) {
  const QByteArray json = R"({"version": 1, "mode": "list", "topics": []})";
  QString error;
  const TopicFilter filter = parse(json, &error);
  ASSERT_TRUE(error.isEmpty()) << error.toStdString();
  ASSERT_EQ(filter.rules().size(), 1);
  // 用永远匹配不到的模式表达"一条都不收"，而不是被网关当成全收。
  EXPECT_EQ(filter.rules()[0].name, QString::fromLatin1("/__ant_ui_no_topics__/*"));
}

TEST(TopicFilter, Deduplicates) {
  const QByteArray json = R"({
    "version": 1,
    "topics": ["/a", {"name": "/a", "rate_hz": 3}]
  })";
  QString error;
  const TopicFilter filter = parse(json, &error);
  ASSERT_TRUE(error.isEmpty()) << error.toStdString();
  EXPECT_EQ(filter.rules().size(), 1);
}

TEST(TopicFilter, RejectsBadVersion) {
  QString error;
  parse(R"({"version": 2, "mode": "all"})", &error);
  EXPECT_FALSE(error.isEmpty());
  EXPECT_TRUE(error.contains(QString::fromLatin1("version")));

  error.clear();
  parse(R"({"mode": "all"})", &error);
  EXPECT_TRUE(error.contains(QString::fromLatin1("version")));
}

TEST(TopicFilter, RejectsBadMode) {
  QString error;
  parse(R"({"version": 1, "mode": "some", "topics": []})", &error);
  EXPECT_TRUE(error.contains(QString::fromLatin1("mode")));
}

TEST(TopicFilter, RejectsBadTopics) {
  QString error;
  parse(R"({"version": 1, "mode": "list"})", &error);
  EXPECT_TRUE(error.contains(QString::fromLatin1("topics")));

  error.clear();
  parse(R"({"version": 1, "topics": [42]})", &error);
  EXPECT_TRUE(error.contains(QString::fromLatin1("topics[0]")));
}

TEST(TopicFilter, RejectsBadRates) {
  QString error;
  parse(R"({"version": 1, "topics": [{"name": "/a", "rate_hz": 0}]})", &error);
  EXPECT_TRUE(error.contains(QString::fromLatin1("rate_hz")));

  error.clear();
  parse(R"({"version": 1, "topics": [{"name": "/a", "rate_hz": 99}]})", &error);
  EXPECT_TRUE(error.contains(QString::fromLatin1("rate_hz")));

  error.clear();
  parse(R"({"version": 1, "topics": [{"name": "/a", "rate_hz": "5"}]})", &error);
  EXPECT_TRUE(error.contains(QString::fromLatin1("rate_hz")));
}

TEST(TopicFilter, ValidatesPatterns) {
  QString error;
  EXPECT_TRUE(ant_ui::protocol::validateTopicPattern(QString::fromLatin1("/task/state"), &error));
  EXPECT_TRUE(ant_ui::protocol::validateTopicPattern(QString::fromLatin1("/task/*"), &error));
  EXPECT_FALSE(ant_ui::protocol::validateTopicPattern(QString::fromLatin1("task/*"), &error));
  EXPECT_FALSE(ant_ui::protocol::validateTopicPattern(QString::fromLatin1("/task*"), &error));
  EXPECT_FALSE(ant_ui::protocol::validateTopicPattern(QString::fromLatin1("/task/**"), &error));
  EXPECT_FALSE(ant_ui::protocol::validateTopicPattern(QString::fromLatin1("/task/*/x"), &error));
  EXPECT_FALSE(ant_ui::protocol::validateTopicPattern(QString::fromLatin1("/a b"), &error));
  EXPECT_FALSE(ant_ui::protocol::validateTopicPattern(QString::fromLatin1("/a/../b"), &error));
}

TEST(TopicFilter, RejectsBadPatternInTopics) {
  QString error;
  parse(R"({"version": 1, "topics": ["/task*"]})", &error);
  EXPECT_TRUE(error.contains(QString::fromLatin1("topics[0]")));
}

TEST(TopicFilter, LoadsUnifiedTopicsSection) {
  // 统一配置文件：只取 topics 段，其它模块和注释都不影响解析。
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = writeFile(QDir(dir.path()), QString::fromLatin1("ant_ui.json"), R"({
    // ===== 统一配置 =====
    "version": 1,
    "protocol": { "mode": "auto" },
    "display": { "pointcloud_decimation": 2 },
    "topics": {
      "version": 1,
      "mode": "list",
      "topics": [
        { "name": "/task/*", "rate_hz": 5 },
        "/current_pose"   // 纯字符串也可以
      ]
    }
  })");
  ASSERT_FALSE(path.isEmpty());

  TopicFilter filter;
  QString error;
  ASSERT_TRUE(TopicFilter::loadFile(path, &filter, &error)) << error.toStdString();
  EXPECT_TRUE(filter.isList());
  ASSERT_EQ(filter.rules().size(), 2);
  EXPECT_EQ(filter.rules()[0].name, QString::fromLatin1("/task/*"));
  EXPECT_EQ(filter.rules()[0].rateHz, 5);
  EXPECT_EQ(filter.rules()[1].name, QString::fromLatin1("/current_pose"));
  EXPECT_EQ(filter.sourcePath(), path);
}

TEST(TopicFilter, UnifiedFileWithoutTopicsSectionIsReported) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = writeFile(QDir(dir.path()), QString::fromLatin1("ant_ui.json"),
                                 R"({"version": 1, "display": {"font_size": 12}})");
  ASSERT_FALSE(path.isEmpty());

  TopicFilter filter;
  QString error;
  EXPECT_FALSE(TopicFilter::loadFile(path, &filter, &error));
  EXPECT_TRUE(error.contains(QString::fromLatin1("topics"))) << error.toStdString();
}

TEST(TopicFilter, LegacyTopicsFileIsRejected) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  // 旧格式：整份就是一个订阅配置，没有 topics 段 —— 已不再支持。
  const QString path = writeFile(QDir(dir.path()), QString::fromLatin1("topics.json"), R"({
    "version": 1,
    "mode": "list",
    "topics": [ { "name": "/nav/*" } ]
  })");
  ASSERT_FALSE(path.isEmpty());

  TopicFilter filter;
  QString error;
  EXPECT_FALSE(TopicFilter::loadFile(path, &filter, &error));
  EXPECT_TRUE(error.contains(QStringLiteral("统一配置"))) << error.toStdString();
  EXPECT_FALSE(filter.isList());
}

TEST(TopicFilter, ResolvePathIgnoresLegacyTopicsFile) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  ASSERT_FALSE(writeFile(QDir(dir.path()), QString::fromLatin1("topics.json"),
                         R"({"version": 1, "mode": "list", "topics": ["/nav/*"]})")
                   .isEmpty());

  const QString previous = QDir::currentPath();
  ASSERT_TRUE(QDir::setCurrent(dir.path()));
  const QString resolved = TopicFilter::resolvePath(QStringList{QString::fromLatin1("ant_ui_test")});
  QDir::setCurrent(previous);

  EXPECT_TRUE(resolved.isEmpty()) << "旧 topics.json 不再参与自动查找";
}

TEST(TopicFilter, ResolvePathFindsUnifiedConfigInWorkingDirectory) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = writeFile(QDir(dir.path()), QString::fromLatin1("ant_ui.json"), R"({
    "version": 1,
    "topics": { "version": 1, "mode": "list", "topics": ["/nav/*"] }
  })");
  ASSERT_FALSE(path.isEmpty());

  const QString previous = QDir::currentPath();
  ASSERT_TRUE(QDir::setCurrent(dir.path()));
  const QString resolved = TopicFilter::resolvePath(QStringList{QString::fromLatin1("ant_ui_test")});
  QDir::setCurrent(previous);

  EXPECT_EQ(resolved, path);
}

TEST(TopicFilter, FilteredKeepsRatesAndOrder) {
  const QByteArray json = R"({
    "version": 1,
    "mode": "list",
    "topics": [
      {"name": "/keep/*", "rate_hz": 5},
      {"name": "/drop/*"},
      {"name": "/signal_controller/active_code"}
    ]
  })";
  QString error;
  const TopicFilter filter = parse(json, &error);
  ASSERT_TRUE(error.isEmpty()) << error.toStdString();

  const TopicFilter kept = filter.filtered([](const ant_ui::protocol::TopicRule& rule) {
    return !rule.name.startsWith(QString::fromLatin1("/drop/"));
  });
  ASSERT_EQ(kept.rules().size(), 2);
  EXPECT_EQ(kept.rules()[0].name, QString::fromLatin1("/keep/*"));
  EXPECT_EQ(kept.rules()[0].rateHz, 5);
  EXPECT_EQ(kept.rules()[1].name, QString::fromLatin1("/signal_controller/active_code"));
  EXPECT_EQ(kept.rates().value(QString::fromLatin1("/keep/*")), 5);
  EXPECT_TRUE(kept.isList());
}

TEST(TopicFilter, FilteredAllOutUsesNoTopicsPlaceholder) {
  const QByteArray json = R"({
    "version": 1,
    "mode": "list",
    "topics": ["/calib/*", "/tool1/*"]
  })";
  QString error;
  const TopicFilter filter = parse(json, &error);
  ASSERT_TRUE(error.isEmpty()) << error.toStdString();

  const TopicFilter kept = filter.filtered([](const ant_ui::protocol::TopicRule&) {
    return false;
  });
  ASSERT_EQ(kept.rules().size(), 1);
  EXPECT_EQ(kept.rules()[0].name, QString::fromLatin1("/__ant_ui_no_topics__/*"));
  EXPECT_TRUE(kept.rates().isEmpty());
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  QCoreApplication app(argc, argv);
  return RUN_ALL_TESTS();
}


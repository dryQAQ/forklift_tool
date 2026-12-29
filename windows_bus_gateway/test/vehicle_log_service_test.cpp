#include "windows_bus_gateway/vehicle_log_service.h"

#include <gtest/gtest.h>
#include <sqlite3.h>

#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QUuid>

#include <chrono>
#include <future>
#include <memory>

namespace {

class VehicleLogTest : public ::testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(root.isValid());
    service.setRoot(root.path());
    ASSERT_TRUE(service.ready());
  }

  QByteArray request(const QString& action, QJsonObject body) {
    body.insert("action", action);
    body.insert("id", id);
    body.insert("request", ++sequence);
    body.insert("max_body", 1024 * 1024);
    auto reply = std::make_shared<std::promise<QByteArray>>();
    auto result = reply->get_future();
    service.request(1, "VLG1J" + QJsonDocument(body).toJson(QJsonDocument::Compact),
                    1024 * 1024, [reply](const QByteArray& frame) {
                      reply->set_value(frame);
                      return true;
                    });
    if (result.wait_for(std::chrono::seconds(5)) != std::future_status::ready) {
      ADD_FAILURE() << "Timed out waiting for " << action.toStdString();
      return {};
    }
    return result.get();
  }

  QJsonObject control(const QString& action, QJsonObject body = {}) {
    const auto frame = request(action, body);
    EXPECT_TRUE(frame.startsWith("VLG1J"));
    const auto reply = QJsonDocument::fromJson(frame.mid(5)).object();
    EXPECT_TRUE(reply["ok"].toBool()) << frame.constData();
    return reply;
  }

  QTemporaryDir root;
  ant_vehicle_logs::Service service;
  const QString id = QUuid::createUuid().toString();
  int sequence = 0;
};

TEST_F(VehicleLogTest, ActiveDatabaseSurvivesWalTruncation) {
  const QString name = "control.sqlite";
  const QString file = root.filePath(name);
  sqlite3* handle = nullptr;
  ASSERT_EQ(SQLITE_OK, sqlite3_open(file.toUtf8().constData(), &handle));
  std::unique_ptr<sqlite3, decltype(&sqlite3_close)> writer(handle, sqlite3_close);
  ASSERT_EQ(SQLITE_OK, sqlite3_exec(writer.get(),
      "PRAGMA journal_mode=WAL; PRAGMA wal_autocheckpoint=0;"
      "CREATE TABLE log(value INTEGER); INSERT INTO log VALUES(42);", nullptr, nullptr, nullptr));
  ASSERT_GT(QFile(file + "-wal").size(), 0);
  QFile other(root.filePath("other-wal"));
  ASSERT_TRUE(other.open(QIODevice::WriteOnly));
  other.close();
  const auto files = control("list", {{"path", ""}})["entries"].toArray();
  ASSERT_EQ(2, files.size());
  EXPECT_EQ(name, files.at(0).toObject()["name"].toString());
  EXPECT_EQ("other-wal", files.at(1).toObject()["name"].toString());

  const auto begin = control("begin", {{"path", ""}});
  const int total = begin["total"].toString().toInt();
  ASSERT_GT(total, 0);
  ASSERT_LE(total, begin["chunk"].toInt());
  const auto entries = control("manifest", {{"index", 0}})["entries"].toArray();
  ASSERT_EQ(2, entries.size());
  EXPECT_EQ(name, entries.at(0).toObject()["path"].toString());
  EXPECT_EQ(total, entries.at(0).toObject()["size"].toString().toInt());

  // Rotate the WAL after listing the sizes, before the client reads its first byte.
  ASSERT_EQ(SQLITE_OK, sqlite3_exec(writer.get(),
      "UPDATE log SET value=99; PRAGMA wal_checkpoint(TRUNCATE);", nullptr, nullptr, nullptr));
  ASSERT_EQ(0, QFile(file + "-wal").size());
  const auto data = request("read", {{"offset", "0"}, {"length", total}});
  ASSERT_TRUE(data.startsWith("VLG1D"));
  ASSERT_EQ(total, data.size() - 33);
  control("finish");

  QFile copy(root.filePath("copy.sqlite"));
  ASSERT_TRUE(copy.open(QIODevice::WriteOnly));
  ASSERT_EQ(total, copy.write(data.mid(33)));
  copy.close();
  ASSERT_EQ(SQLITE_OK, sqlite3_open_v2(copy.fileName().toUtf8().constData(), &handle,
                                       SQLITE_OPEN_READONLY, nullptr));
  std::unique_ptr<sqlite3, decltype(&sqlite3_close)> reader(handle, sqlite3_close);
  sqlite3_stmt* statement = nullptr;
  ASSERT_EQ(SQLITE_OK, sqlite3_prepare_v2(reader.get(), "SELECT value FROM log", -1,
                                         &statement, nullptr));
  std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> row(statement, sqlite3_finalize);
  ASSERT_EQ(SQLITE_ROW, sqlite3_step(row.get()));
  EXPECT_EQ(42, sqlite3_column_int(row.get(), 0));
}

TEST_F(VehicleLogTest, RejectsGenuineTruncationOfOrdinaryFile) {
  QFile log(root.filePath("driving.log"));
  ASSERT_TRUE(log.open(QIODevice::WriteOnly));
  ASSERT_EQ(4, log.write("data"));
  log.close();
  control("begin", {{"path", "driving.log"}});
  ASSERT_TRUE(log.resize(1));
  const auto data = request("read", {{"offset", "0"}, {"length", 4}});
  ASSERT_TRUE(data.startsWith("VLG1J"));
  const auto reply = QJsonDocument::fromJson(data.mid(5)).object();
  EXPECT_FALSE(reply["ok"].toBool(true));
  EXPECT_TRUE(reply["error"].toString().contains("driving.log"));
}

}  // namespace

int main(int argc, char** argv) {
  QCoreApplication app(argc, argv);
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}

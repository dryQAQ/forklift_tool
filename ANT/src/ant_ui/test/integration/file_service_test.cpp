/**
 * @file file_service_test.cpp
 * @brief B2：网关侧文件服务（沙箱 / 分块 / 校验 / 备份 / 冲突）
 *
 * 直接链接工具的 `bus/file_service.cpp`（纯 Qt，无 ROS 依赖），
 * 因此可在无 ROS 环境验证"跨机器读写"的安全边界。
 */
#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QTemporaryDir>

#include "forklift_nav_deploy/bus/file_service.h"
#include "forklift_nav_deploy/bus/topic_table.h"

using forklift_nav::bus::FileService;
using forklift_nav::bus::TopicTable;

namespace
{

QJsonObject request(const QString& action, const QString& path, int requestId = 1)
{
  QJsonObject content;
  content.insert(QStringLiteral("request_id"), requestId);
  content.insert(QStringLiteral("action"), action);
  content.insert(QStringLiteral("path"), path);
  return content;
}

QString sha256Hex(const QByteArray& data)
{
  return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
}

bool writeLocal(const QString& path, const QByteArray& data)
{
  QFile file(path);
  if (!file.open(QIODevice::WriteOnly))
  {
    return false;
  }
  file.write(data);
  return true;
}

QJsonObject writeRequest(const QString& path, const QByteArray& payload,
                         const QString& expectSha = QString(), int requestId = 1)
{
  QJsonObject content = request(QStringLiteral("write"), path, requestId);
  content.insert(QStringLiteral("offset"), 0);
  content.insert(QStringLiteral("total"), payload.size());
  content.insert(QStringLiteral("data"), QString::fromLatin1(payload.toBase64()));
  content.insert(QStringLiteral("sha256"), sha256Hex(payload));
  if (!expectSha.isEmpty())
  {
    content.insert(QStringLiteral("expect_sha256"), expectSha);
  }
  return content;
}

}  // namespace

TEST(FileService, RejectsWhenRootMissing)
{
  FileService service;
  const QJsonObject response = service.handle(request(QStringLiteral("list"), QString()));
  EXPECT_FALSE(response.value(QStringLiteral("ok")).toBool(true));
  EXPECT_EQ(response.value(QStringLiteral("error")).toString(),
            QStringLiteral("fs-not-configured"));
}

TEST(FileService, ListsAndStats)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  ASSERT_TRUE(writeLocal(root.filePath(QStringLiteral("nodes.json")), "[]"));
  ASSERT_TRUE(QDir(root.path()).mkpath(QStringLiteral("load")));

  FileService service(root.path());

  const QJsonObject list = service.handle(request(QStringLiteral("list"), QString()));
  ASSERT_TRUE(list.value(QStringLiteral("ok")).toBool()) << list.value(QStringLiteral("error")).toString().toStdString();
  QStringList names;
  for (const QJsonValue& value : list.value(QStringLiteral("entries")).toArray())
  {
    names.append(value.toObject().value(QStringLiteral("name")).toString());
  }
  EXPECT_TRUE(names.contains(QStringLiteral("nodes.json")));
  EXPECT_TRUE(names.contains(QStringLiteral("load")));

  const QJsonObject stat = service.handle(request(QStringLiteral("stat"), QStringLiteral("nodes.json")));
  ASSERT_TRUE(stat.value(QStringLiteral("ok")).toBool());
  EXPECT_EQ(stat.value(QStringLiteral("size")).toInt(), 2);
  EXPECT_EQ(stat.value(QStringLiteral("sha256")).toString(), sha256Hex("[]"));
}

TEST(FileService, SandboxBlocksEscapeAttempts)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  FileService service(root.path());

  const QStringList attempts = {QStringLiteral("../outside.txt"), QStringLiteral("/etc/passwd"),
                                QStringLiteral("a/../../b"), QStringLiteral("..")};
  for (const QString& attempt : attempts)
  {
    const QJsonObject response = service.handle(request(QStringLiteral("stat"), attempt));
    EXPECT_FALSE(response.value(QStringLiteral("ok")).toBool(true)) << attempt.toStdString();
    EXPECT_EQ(response.value(QStringLiteral("error")).toString(),
              QStringLiteral("sandbox-violation"))
        << attempt.toStdString();
  }
}

TEST(FileService, ChunkedWriteVerifiesHashAndCreatesFile)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  FileService service(root.path());

  const QByteArray payload = QByteArray("0123456789").repeated(100);  // 1000 字节
  const int chunk = 300;
  const QString hash = sha256Hex(payload);

  int offset = 0;
  bool lastOk = false;
  while (offset < payload.size())
  {
    const QByteArray part = payload.mid(offset, chunk);
    QJsonObject content;
    content.insert(QStringLiteral("request_id"), 1);
    content.insert(QStringLiteral("action"), QStringLiteral("write"));
    content.insert(QStringLiteral("path"), QStringLiteral("map/nodes.json"));
    content.insert(QStringLiteral("offset"), offset);
    content.insert(QStringLiteral("total"), payload.size());
    content.insert(QStringLiteral("data"), QString::fromLatin1(part.toBase64()));
    content.insert(QStringLiteral("sha256"), hash);

    const QJsonObject response = service.handle(content);
    ASSERT_TRUE(response.value(QStringLiteral("ok")).toBool())
        << response.value(QStringLiteral("error")).toString().toStdString();

    lastOk = !response.value(QStringLiteral("partial")).toBool(true);
    offset += part.size();
  }

  EXPECT_TRUE(lastOk) << "最后一块应标记 partial=false";
  QFile file(root.filePath(QStringLiteral("map/nodes.json")));
  ASSERT_TRUE(file.open(QIODevice::ReadOnly));
  EXPECT_EQ(file.readAll(), payload);
}

TEST(FileService, WrongHashLeavesNoFile)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  FileService service(root.path());

  const QByteArray payload("hello");
  QJsonObject content;
  content.insert(QStringLiteral("request_id"), 1);
  content.insert(QStringLiteral("action"), QStringLiteral("write"));
  content.insert(QStringLiteral("path"), QStringLiteral("a.txt"));
  content.insert(QStringLiteral("offset"), 0);
  content.insert(QStringLiteral("total"), payload.size());
  content.insert(QStringLiteral("data"), QString::fromLatin1(payload.toBase64()));
  content.insert(QStringLiteral("sha256"), QStringLiteral("deadbeef"));  // 故意错

  const QJsonObject response = service.handle(content);
  EXPECT_FALSE(response.value(QStringLiteral("ok")).toBool(true));
  EXPECT_EQ(response.value(QStringLiteral("error")).toString(),
            QStringLiteral("checksum-mismatch"));
  EXPECT_FALSE(QFile::exists(root.filePath(QStringLiteral("a.txt"))))
      << "校验失败不得留下半成品";
}

TEST(FileService, ConflictDetectionRefusesStaleWrite)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const QString path = root.filePath(QStringLiteral("nodes.json"));
  ASSERT_TRUE(writeLocal(path, "v1"));
  FileService service(root.path());

  const QByteArray payload("v2");
  QJsonObject content;
  content.insert(QStringLiteral("request_id"), 1);
  content.insert(QStringLiteral("action"), QStringLiteral("write"));
  content.insert(QStringLiteral("path"), QStringLiteral("nodes.json"));
  content.insert(QStringLiteral("offset"), 0);
  content.insert(QStringLiteral("total"), payload.size());
  content.insert(QStringLiteral("data"), QString::fromLatin1(payload.toBase64()));
  content.insert(QStringLiteral("sha256"), sha256Hex(payload));
  content.insert(QStringLiteral("expect_sha256"), sha256Hex("stale"));  // 与磁盘不符

  const QJsonObject response = service.handle(content);
  EXPECT_FALSE(response.value(QStringLiteral("ok")).toBool(true));
  EXPECT_EQ(response.value(QStringLiteral("error")).toString(), QStringLiteral("conflict"));

  QFile file(path);
  ASSERT_TRUE(file.open(QIODevice::ReadOnly));
  EXPECT_EQ(file.readAll(), QByteArray("v1")) << "冲突时不得覆盖原文件";
}

TEST(FileService, BacksUpBeforeOverwrite)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const QString path = root.filePath(QStringLiteral("nodes.json"));
  ASSERT_TRUE(writeLocal(path, "old"));
  FileService service(root.path());

  const QByteArray payload("new");
  QJsonObject content;
  content.insert(QStringLiteral("request_id"), 1);
  content.insert(QStringLiteral("action"), QStringLiteral("write"));
  content.insert(QStringLiteral("path"), QStringLiteral("nodes.json"));
  content.insert(QStringLiteral("offset"), 0);
  content.insert(QStringLiteral("total"), payload.size());
  content.insert(QStringLiteral("data"), QString::fromLatin1(payload.toBase64()));
  content.insert(QStringLiteral("sha256"), sha256Hex(payload));
  ASSERT_TRUE(service.handle(content).value(QStringLiteral("ok")).toBool());

  const QStringList backups =
      QDir(root.filePath(QStringLiteral("backups")))
          .entryList({QStringLiteral("nodes.json-*")}, QDir::Files);
  EXPECT_EQ(backups.size(), 1) << "覆盖前应产生一份备份";
}

TEST(FileService, MkdirAndRemove)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  FileService service(root.path());

  EXPECT_TRUE(service.handle(request(QStringLiteral("mkdir"), QStringLiteral("maps/a")))
                  .value(QStringLiteral("ok"))
                  .toBool());
  EXPECT_TRUE(QDir(root.filePath(QStringLiteral("maps/a"))).exists());

  const QJsonObject removed =
      service.handle(request(QStringLiteral("remove"), QStringLiteral("maps/a")));
  EXPECT_TRUE(removed.value(QStringLiteral("ok")).toBool());
  EXPECT_FALSE(QDir(root.filePath(QStringLiteral("maps/a"))).exists());
}

TEST(FileService, UnknownActionIsReported)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  FileService service(root.path());

  const QJsonObject response = service.handle(request(QStringLiteral("explode"), QString()));
  EXPECT_FALSE(response.value(QStringLiteral("ok")).toBool(true));
  EXPECT_EQ(response.value(QStringLiteral("error")).toString(),
            QStringLiteral("unknown-action"));
}

// ------------------------------------------------- 车体配置精确文件白名单 --
TEST(FileService, AllowedFileOutsideRootIsReadableAndWritable)
{
  QTemporaryDir root;
  QTemporaryDir configDir;
  ASSERT_TRUE(root.isValid());
  ASSERT_TRUE(configDir.isValid());
  const QString allowed = configDir.filePath(QStringLiteral("signal_outputs_light_strip.yaml"));
  ASSERT_TRUE(writeLocal(allowed, "old"));

  FileService service(root.path());
  service.setAllowedFiles({allowed});
  ASSERT_EQ(service.allowedFiles().size(), 1);

  // 绝对路径在白名单内：read/stat 放行。
  QJsonObject readRequest = request(QStringLiteral("read"), allowed);
  readRequest.insert(QStringLiteral("offset"), 0);
  readRequest.insert(QStringLiteral("length"), 0);
  const QJsonObject readResponse = service.handle(readRequest);
  ASSERT_TRUE(readResponse.value(QStringLiteral("ok")).toBool())
      << readResponse.value(QStringLiteral("error")).toString().toStdString();
  EXPECT_EQ(QByteArray::fromBase64(readResponse.value(QStringLiteral("data")).toString().toLatin1()),
            QByteArray("old"));

  const QJsonObject statResponse = service.handle(request(QStringLiteral("stat"), allowed));
  ASSERT_TRUE(statResponse.value(QStringLiteral("ok")).toBool());
  EXPECT_EQ(statResponse.value(QStringLiteral("sha256")).toString(), sha256Hex("old"));

  // write 仍走冲突检测与覆盖前备份。
  const QByteArray payload("new");
  const QJsonObject writeResponse =
      service.handle(writeRequest(allowed, payload, sha256Hex("old")));
  ASSERT_TRUE(writeResponse.value(QStringLiteral("ok")).toBool())
      << writeResponse.value(QStringLiteral("error")).toString().toStdString();
  QFile file(allowed);
  ASSERT_TRUE(file.open(QIODevice::ReadOnly));
  EXPECT_EQ(file.readAll(), payload);
  EXPECT_EQ(QDir(root.filePath(QStringLiteral("backups")))
                .entryList({QStringLiteral("signal_outputs_light_strip.yaml-*")}, QDir::Files)
                .size(),
            1)
      << "白名单文件覆盖前也要备份到 fs_root/backups";
}

TEST(FileService, AllowedFilesDoNotOpenTheirDirectory)
{
  QTemporaryDir root;
  QTemporaryDir configDir;
  ASSERT_TRUE(root.isValid());
  ASSERT_TRUE(configDir.isValid());
  const QString allowed = configDir.filePath(QStringLiteral("signal_outputs_light_strip.yaml"));
  const QString sibling = configDir.filePath(QStringLiteral("other.yaml"));
  ASSERT_TRUE(writeLocal(allowed, "a"));
  ASSERT_TRUE(writeLocal(sibling, "b"));

  FileService service(root.path());
  service.setAllowedFiles({allowed});

  const struct
  {
    const char* action;
    QString path;
    QJsonObject extra;
  } cases[] = {
      {"list", configDir.path(), {}},
      {"stat", sibling, {}},
      {"remove", allowed, {}},
      {"rename", allowed, {}},
  };
  for (const auto& item : cases)
  {
    QJsonObject content = request(QString::fromLatin1(item.action), item.path);
    for (auto it = item.extra.begin(); it != item.extra.end(); ++it)
    {
      content.insert(it.key(), it.value());
    }
    if (content.value(QStringLiteral("action")).toString() == QStringLiteral("rename"))
    {
      content.insert(QStringLiteral("to"), root.filePath(QStringLiteral("moved.yaml")));
    }
    const QJsonObject response = service.handle(content);
    EXPECT_FALSE(response.value(QStringLiteral("ok")).toBool(true))
        << item.action << " " << item.path.toStdString();
    EXPECT_EQ(response.value(QStringLiteral("error")).toString(),
              QStringLiteral("sandbox-violation"))
        << item.action << " " << item.path.toStdString();
  }
  EXPECT_TRUE(QFile::exists(sibling)) << "白名单不能借 remove/rename 动同目录其他文件";
}

// ------------------------------------------------------- 网关 bus.yaml 解析 --
TEST(TopicTable, ParsesSignalConfigAndExpandsHome)
{
  const QString yaml = QStringLiteral(
      "bus: {bind: 0.0.0.0, port: 9100}\n"
      "signal_config:\n"
      "  outputs: ~/work/workspace/config/sensor/signal_outputs_light_strip.yaml\n"
      "  constraints: /opt/robot/legacy_state_constraints.yaml\n"
      "topics:\n"
      "  - {tid: 1, name: /demo, type: auto, rate_hz: 1}\n");
  TopicTable table;
  QString error;
  ASSERT_TRUE(table.loadFromText(yaml.toStdString(), &error)) << error.toStdString();
  EXPECT_EQ(QString::fromStdString(table.config().signalOutputsFile),
            QDir(QDir::homePath())
                .absoluteFilePath(QStringLiteral(
                    "work/workspace/config/sensor/signal_outputs_light_strip.yaml")));
  EXPECT_EQ(QString::fromStdString(table.config().signalConstraintsFile),
            QStringLiteral("/opt/robot/legacy_state_constraints.yaml"));
}

TEST(TopicTable, RejectsInvalidSignalConfig)
{
  const QString head = QStringLiteral(
      "bus: {bind: 0.0.0.0, port: 9100}\n"
      "topics:\n"
      "  - {tid: 1, name: /demo, type: auto, rate_hz: 1}\n");
  const QStringList sections{
      QStringLiteral("signal_config:\n  outputs: ~/a.yaml\n"),
      QStringLiteral("signal_config:\n  outputs: relative/a.yaml\n  constraints: /b.yaml\n"),
      QStringLiteral("signal_config:\n  outputs: /a.yaml\n  constraints: /a.yaml\n"),
      QStringLiteral("signal_config: [a, b]\n"),
  };
  for (const QString& section : sections)
  {
    TopicTable table;
    QString error;
    EXPECT_FALSE(table.loadFromText((head + section).toStdString(), &error))
        << section.toStdString();
    EXPECT_FALSE(error.isEmpty()) << section.toStdString();
  }
}

TEST(TopicTable, AbsentSignalConfigKeepsEmptyPaths)
{
  TopicTable table;
  QString error;
  ASSERT_TRUE(table.loadFromText(
      "bus: {bind: 0.0.0.0, port: 9100}\n"
      "topics:\n"
      "  - {tid: 1, name: /demo, type: auto, rate_hz: 1}\n",
      &error))
      << error.toStdString();
  EXPECT_TRUE(table.config().signalOutputsFile.empty());
  EXPECT_TRUE(table.config().signalConstraintsFile.empty());
}

TEST(TopicTable, ParsesPerceptionConfigAndExpandsHome)
{
  const QString yaml = QStringLiteral(
      "bus: {bind: 0.0.0.0, port: 9100}\n"
      "perception_config: ~/work/workspace/config/perception/runtime.yaml\n"
      "topics:\n"
      "  - {tid: 1, name: /demo, type: auto, rate_hz: 1}\n");
  TopicTable table;
  QString error;
  ASSERT_TRUE(table.loadFromText(yaml.toStdString(), &error)) << error.toStdString();
  EXPECT_EQ(QString::fromStdString(table.config().perceptionConfigFile),
            QDir(QDir::homePath())
                .absoluteFilePath(QStringLiteral(
                    "work/workspace/config/perception/runtime.yaml")));
}

TEST(TopicTable, RejectsInvalidPerceptionConfig)
{
  const QString head = QStringLiteral(
      "bus: {bind: 0.0.0.0, port: 9100}\n"
      "topics:\n"
      "  - {tid: 1, name: /demo, type: auto, rate_hz: 1}\n");
  const QStringList sections{
      QStringLiteral("perception_config: [a, b]\n"),
      QStringLiteral("perception_config: relative/perception.yaml\n"),
      QStringLiteral("perception_config: \"\"\n"),
  };
  for (const QString& section : sections)
  {
    TopicTable table;
    QString error;
    EXPECT_FALSE(table.loadFromText((head + section).toStdString(), &error))
        << section.toStdString();
    EXPECT_FALSE(error.isEmpty()) << section.toStdString();
  }
}

TEST(TopicTable, AbsentPerceptionConfigKeepsEmptyPath)
{
  TopicTable table;
  QString error;
  ASSERT_TRUE(table.loadFromText(
      "bus: {bind: 0.0.0.0, port: 9100}\n"
      "topics:\n"
      "  - {tid: 1, name: /demo, type: auto, rate_hz: 1}\n",
      &error))
      << error.toStdString();
  EXPECT_TRUE(table.config().perceptionConfigFile.empty());
}

TEST(TopicTable, AllowedBusFilesCombinesSignalAndPerception)
{
  const QString yaml = QStringLiteral(
      "bus: {bind: 0.0.0.0, port: 9100}\n"
      "signal_config:\n"
      "  outputs: /opt/robot/signal.yaml\n"
      "  constraints: /opt/robot/constraints.yaml\n"
      "perception_config: /opt/robot/perception/runtime.yaml\n"
      "topics:\n"
      "  - {tid: 1, name: /demo, type: auto, rate_hz: 1}\n");
  TopicTable table;
  QString error;
  ASSERT_TRUE(table.loadFromText(yaml.toStdString(), &error)) << error.toStdString();
  const QStringList allowed = forklift_nav::bus::allowedBusFiles(table.config());
  ASSERT_EQ(allowed.size(), 3);
  EXPECT_TRUE(allowed.contains(QStringLiteral("/opt/robot/signal.yaml")));
  EXPECT_TRUE(allowed.contains(QStringLiteral("/opt/robot/constraints.yaml")));
  EXPECT_TRUE(allowed.contains(QStringLiteral("/opt/robot/perception/runtime.yaml")));

  const QString onlyPerception = QStringLiteral(
      "bus: {bind: 0.0.0.0, port: 9100}\n"
      "perception_config: /opt/robot/perception/runtime.yaml\n"
      "topics:\n"
      "  - {tid: 1, name: /demo, type: auto, rate_hz: 1}\n");
  ASSERT_TRUE(table.loadFromText(onlyPerception.toStdString(), &error)) << error.toStdString();
  const QStringList alone = forklift_nav::bus::allowedBusFiles(table.config());
  ASSERT_EQ(alone.size(), 1);
  EXPECT_EQ(alone.first(), QStringLiteral("/opt/robot/perception/runtime.yaml"));
}

int main(int argc, char** argv)
{
  ::testing::InitGoogleTest(&argc, argv);
  QCoreApplication app(argc, argv);
  return RUN_ALL_TESTS();
}

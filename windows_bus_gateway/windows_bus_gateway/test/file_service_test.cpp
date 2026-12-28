/**
 * @file file_service_test.cpp
 * @brief 网关文件服务（沙箱 / 分块 / 校验 / 备份 / 冲突）
 *
 * 直接链接本包的 file_service.cpp（纯 Qt，无 ROS 依赖），
 * 因此可在无 ROS 环境验证「Windows 端跨机器读写车体地图」的安全边界。
 */
#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QTemporaryDir>

#include "windows_bus_gateway/file_service.h"

using busgw::FileService;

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

}  // namespace

TEST(FileService, RejectsWhenRootMissing)
{
  FileService service;
  const QJsonObject response = service.handle(request(QStringLiteral("list"), QString()));
  EXPECT_FALSE(response.value(QStringLiteral("ok")).toBool(true));
  EXPECT_EQ(response.value(QStringLiteral("error")).toString(),
            QStringLiteral("fs-not-configured"));
  EXPECT_EQ(response.value(QStringLiteral("code")).toInt(), 3001);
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
  EXPECT_EQ(list.value(QStringLiteral("code")).toInt(), 0);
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
    EXPECT_EQ(response.value(QStringLiteral("code")).toInt(), 3001) << attempt.toStdString();
  }
}

TEST(FileService, AcceptsAbsolutePathInsideRoot)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  ASSERT_TRUE(writeLocal(root.filePath(QStringLiteral("route.pcd")), "PCD"));
  FileService service(root.path());

  // 车体话题里的绝对路径：在 fs_root 内必须可读
  const QString absolute = QDir(root.path()).absoluteFilePath(QStringLiteral("route.pcd"));
  const QJsonObject stat = service.handle(request(QStringLiteral("stat"), absolute));
  ASSERT_TRUE(stat.value(QStringLiteral("ok")).toBool(false))
      << stat.value(QStringLiteral("error")).toString().toStdString();

  const QJsonObject read = service.handle(request(QStringLiteral("read"), absolute));
  ASSERT_TRUE(read.value(QStringLiteral("ok")).toBool(false));
  EXPECT_EQ(QByteArray::fromBase64(read.value(QStringLiteral("data")).toString().toLatin1()), "PCD");

  // 绝对路径 + .. 仍拒绝
  const QJsonObject escape =
      service.handle(request(QStringLiteral("stat"),
                             root.path() + QStringLiteral("/../outside.txt")));
  EXPECT_FALSE(escape.value(QStringLiteral("ok")).toBool(true));
  EXPECT_EQ(escape.value(QStringLiteral("error")).toString(), QStringLiteral("sandbox-violation"));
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
  EXPECT_EQ(response.value(QStringLiteral("code")).toInt(), 3004);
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
  EXPECT_EQ(response.value(QStringLiteral("code")).toInt(), 3004);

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

int main(int argc, char** argv)
{
  ::testing::InitGoogleTest(&argc, argv);
  QCoreApplication app(argc, argv);
  return RUN_ALL_TESTS();
}


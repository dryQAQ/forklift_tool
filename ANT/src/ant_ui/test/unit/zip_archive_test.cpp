/**
 * @file zip_archive_test.cpp
 * @brief 地图 ZIP 归档读写单测：六文件平铺打包 / basename 白名单解包 / zip-slip 防护
 *
 * 被测模块为 ant_ui::storage::zip_archive（include/ant_ui/storage/zip_archive.h）：
 *   - 六个地图 JSON 平铺写入内存 zip，再逐字节读回；
 *   - zip 内带目录前缀（map/meta.json）时仍按 basename 命中；
 *   - 缺必需文件、重复 basename、损坏或空压缩包都必须失败且错误非空；
 *   - 单条目 64 MiB 上限（只验证写入侧拒绝，不真的生成大压缩包）；
 *   - 解包只写白名单文件名，../ 与绝对路径条目不能落到目标目录之外；
 *   - zipFilesFromDirectory 从暂存目录打包，缺文件时报出文件名；
 *   - 条目名校验，以及写入侧拒绝不安全条目名。
 *
 * 只依赖 QtCore（测试用最小 stored-zip 构造器自己拼带 ../ 的条目，不引用
 * Qt 私有头），不需要 QApplication / 显示器。
 */
#include <gtest/gtest.h>

#include <QByteArray>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QtGlobal>

#include "ant_ui/storage/zip_archive.h"

using ant_ui::storage::extractZipArchiveEntries;
using ant_ui::storage::isValidZipEntryName;
using ant_ui::storage::kZipMaxArchiveBytes;
using ant_ui::storage::kZipMaxEntryBytes;
using ant_ui::storage::kZipMaxTotalBytes;
using ant_ui::storage::readZipArchiveEntries;
using ant_ui::storage::readZipArchiveTree;
using ant_ui::storage::writeZipArchive;
using ant_ui::storage::writeZipArchiveTree;
using ant_ui::storage::ZipEntry;
using ant_ui::storage::zipFilesFromDirectory;

namespace
{

/** @brief 六个地图文件中的必需文件名。 */
QStringList requiredNames()
{
  return QStringList{QStringLiteral("meta.json"), QStringLiteral("nodes.json")};
}

/** @brief 六个地图文件中的可选文件名。 */
QStringList optionalNames()
{
  return QStringList{QStringLiteral("edges.json"), QStringLiteral("bindings.json"),
                     QStringLiteral("zones.json"), QStringLiteral("landmarks.json")};
}

/** @brief 固定的六个文件名：必需项在前，可选项在后。 */
QStringList allNames()
{
  return requiredNames() + optionalNames();
}

/** @brief 造一份小而唯一的内容，便于逐字节比对。 */
QByteArray payloadFor(const QString& name)
{
  return QByteArray("{\"name\":\"") + name.toUtf8() + QByteArray("\",\"version\":1}");
}

/** @brief 六个平铺条目（与部署工具实际写出的地图压缩包一致）。 */
QList<ZipEntry> mapEntries()
{
  QList<ZipEntry> entries;
  for (const QString& name : allNames())
  {
    ZipEntry entry;
    entry.name = name;
    entry.data = payloadFor(name);
    entries.append(entry);
  }
  return entries;
}

/** @brief 按小端序追加 2 字节（zip 头字段都是小端）。 */
void appendUInt16LE(QByteArray* bytes, quint16 value)
{
  bytes->append(static_cast<char>(value & 0xFFu));
  bytes->append(static_cast<char>((value >> 8) & 0xFFu));
}

/** @brief 按小端序追加 4 字节（zip 头字段都是小端）。 */
void appendUInt32LE(QByteArray* bytes, quint32 value)
{
  bytes->append(static_cast<char>(value & 0xFFu));
  bytes->append(static_cast<char>((value >> 8) & 0xFFu));
  bytes->append(static_cast<char>((value >> 16) & 0xFFu));
  bytes->append(static_cast<char>((value >> 24) & 0xFFu));
}

/** @brief 标准 CRC-32（zip 的 crc_32 字段），让手工 zip 也是合法压缩包。 */
quint32 crc32Of(const QByteArray& data)
{
  quint32 crc = 0xFFFFFFFFu;
  for (int i = 0; i < data.size(); ++i)
  {
    crc ^= static_cast<quint8>(data.at(i));
    for (int bit = 0; bit < 8; ++bit)
    {
      crc = (crc & 1u) != 0u ? ((crc >> 1) ^ 0xEDB88320u) : (crc >> 1);
    }
  }
  return ~crc;
}

/**
 * @brief 手写一个只含 stored（不压缩）条目的 zip，条目名不受白名单约束。
 *
 * 被测的 writeZipArchive 会拒绝 ../、绝对路径这类名字，解包防护测试必须绕开它；
 * 自己拼字节既不依赖 Qt 私有头 QZipWriter，也能精确控制中央目录的条目顺序。
 */
QByteArray makeStoredZip(const QList<ZipEntry>& entries)
{
  struct Record
  {
    QByteArray name;
    QByteArray data;
    quint32 crc = 0;
    quint32 offset = 0;
  };

  QByteArray bytes;
  QList<Record> records;
  for (const ZipEntry& entry : entries)
  {
    Record record;
    record.name = entry.name.toUtf8();
    record.data = entry.data;
    record.crc = crc32Of(record.data);
    record.offset = static_cast<quint32>(bytes.size());

    // 本地文件头 + 名字 + 内容（stored，无数据描述符）。
    appendUInt32LE(&bytes, 0x04034b50u);
    appendUInt16LE(&bytes, 20);      // version needed
    appendUInt16LE(&bytes, 0x0800);  // bit 11：文件名按 UTF-8
    appendUInt16LE(&bytes, 0);       // 0 = stored
    appendUInt32LE(&bytes, 0);       // DOS 时间/日期
    appendUInt32LE(&bytes, record.crc);
    appendUInt32LE(&bytes, static_cast<quint32>(record.data.size()));
    appendUInt32LE(&bytes, static_cast<quint32>(record.data.size()));
    appendUInt16LE(&bytes, static_cast<quint16>(record.name.size()));
    appendUInt16LE(&bytes, 0);  // extra field 长度
    bytes.append(record.name);
    bytes.append(record.data);
    records.append(record);
  }

  const quint32 centralOffset = static_cast<quint32>(bytes.size());
  for (const Record& record : records)
  {
    // 中央目录项：version made by = 0（FAT），外部属性 = 0x80（普通文件），
    // QZipReader 据此把条目判成文件而不是目录。
    appendUInt32LE(&bytes, 0x02014b50u);
    appendUInt16LE(&bytes, 0);       // version made by
    appendUInt16LE(&bytes, 20);      // version needed
    appendUInt16LE(&bytes, 0x0800);  // bit 11：文件名按 UTF-8
    appendUInt16LE(&bytes, 0);       // 0 = stored
    appendUInt32LE(&bytes, 0);       // DOS 时间/日期
    appendUInt32LE(&bytes, record.crc);
    appendUInt32LE(&bytes, static_cast<quint32>(record.data.size()));
    appendUInt32LE(&bytes, static_cast<quint32>(record.data.size()));
    appendUInt16LE(&bytes, static_cast<quint16>(record.name.size()));
    appendUInt16LE(&bytes, 0);      // extra field 长度
    appendUInt16LE(&bytes, 0);      // comment 长度
    appendUInt16LE(&bytes, 0);      // disk start
    appendUInt16LE(&bytes, 0);      // internal attributes
    appendUInt32LE(&bytes, 0x80u);  // external attributes：普通文件
    appendUInt32LE(&bytes, record.offset);
    bytes.append(record.name);
  }
  const quint32 centralSize = static_cast<quint32>(bytes.size()) - centralOffset;

  // 中央目录结束记录（EOCD）。
  appendUInt32LE(&bytes, 0x06054b50u);
  appendUInt16LE(&bytes, 0);  // this disk
  appendUInt16LE(&bytes, 0);  // 中央目录起始磁盘
  appendUInt16LE(&bytes, static_cast<quint16>(records.size()));
  appendUInt16LE(&bytes, static_cast<quint16>(records.size()));
  appendUInt32LE(&bytes, centralSize);
  appendUInt32LE(&bytes, centralOffset);
  appendUInt16LE(&bytes, 0);  // comment 长度
  return bytes;
}

/** @brief 写一个小文件（测试准备用）。 */
bool writeFile(const QString& path, const QByteArray& data)
{
  QFile file(path);
  if (!file.open(QIODevice::WriteOnly))
  {
    return false;
  }
  return file.write(data) == data.size();
}

/** @brief 读一个小文件（断言解包结果用）。 */
QByteArray readFile(const QString& path)
{
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly))
  {
    return QByteArray();
  }
  return file.readAll();
}

}  // namespace

TEST(ZipArchive, WriteReadRoundTrip)
{
  const QList<ZipEntry> written = mapEntries();
  ASSERT_EQ(written.size(), 6);

  QByteArray archive;
  QString error;
  ASSERT_TRUE(writeZipArchive(written, &archive, &error)) << error.toStdString();
  EXPECT_FALSE(archive.isEmpty()) << "生成的 zip 不能为空";

  QHash<QString, QByteArray> entries;
  ASSERT_TRUE(readZipArchiveEntries(archive, requiredNames(), optionalNames(), &entries, &error))
      << error.toStdString();
  EXPECT_EQ(entries.size(), written.size()) << "六个条目都应读回";

  for (const ZipEntry& entry : written)
  {
    ASSERT_TRUE(entries.contains(entry.name)) << entry.name.toStdString();
    EXPECT_EQ(entries.value(entry.name), entry.data) << entry.name.toStdString();
  }
}

TEST(ZipArchive, SubdirectoryEntriesMatchByBasename)
{
  const QList<ZipEntry> written{
      ZipEntry{QStringLiteral("map/meta.json"), payloadFor(QStringLiteral("meta.json"))},
      ZipEntry{QStringLiteral("map/nodes.json"), payloadFor(QStringLiteral("nodes.json"))},
      ZipEntry{QStringLiteral("map/edges.json"), payloadFor(QStringLiteral("edges.json"))}};

  QByteArray archive;
  QString error;
  ASSERT_TRUE(writeZipArchive(written, &archive, &error)) << error.toStdString();

  QHash<QString, QByteArray> entries;
  ASSERT_TRUE(readZipArchiveEntries(archive, requiredNames(), optionalNames(), &entries, &error))
      << error.toStdString();

  // 命中结果的键是 basename，不是 zip 内的完整路径。
  EXPECT_EQ(entries.size(), written.size());
  EXPECT_TRUE(entries.contains(QStringLiteral("meta.json")));
  EXPECT_TRUE(entries.contains(QStringLiteral("nodes.json")));
  EXPECT_TRUE(entries.contains(QStringLiteral("edges.json")));
  EXPECT_FALSE(entries.contains(QStringLiteral("map/meta.json")));

  for (const ZipEntry& entry : written)
  {
    const QString baseName = QFileInfo(entry.name).fileName();
    ASSERT_TRUE(entries.contains(baseName)) << baseName.toStdString();
    EXPECT_EQ(entries.value(baseName), entry.data) << baseName.toStdString();
  }
}

TEST(ZipArchive, MissingRequiredFileFails)
{
  const QList<ZipEntry> written{
      ZipEntry{QStringLiteral("meta.json"), payloadFor(QStringLiteral("meta.json"))}};
  QByteArray archive;
  QString error;
  ASSERT_TRUE(writeZipArchive(written, &archive, &error)) << error.toStdString();

  // 预置脏数据：失败时 out 必须清空，不能留下上一次的结果。
  QHash<QString, QByteArray> entries;
  entries.insert(QStringLiteral("stale"), QByteArray("stale"));
  EXPECT_FALSE(readZipArchiveEntries(archive, requiredNames(), optionalNames(), &entries, &error));
  EXPECT_FALSE(error.isEmpty());
  EXPECT_TRUE(error.contains(QStringLiteral("nodes.json"))) << error.toStdString();
  EXPECT_TRUE(entries.isEmpty()) << "失败时 out 必须清空";
}

TEST(ZipArchive, DuplicateBasenameFails)
{
  // 两个条目的完整名字不同，写入合法；但按 basename 匹配时都叫 meta.json。
  const QList<ZipEntry> written{
      ZipEntry{QStringLiteral("meta.json"), payloadFor(QStringLiteral("meta.json"))},
      ZipEntry{QStringLiteral("sub/meta.json"), payloadFor(QStringLiteral("meta.json"))}};
  QByteArray archive;
  QString error;
  ASSERT_TRUE(writeZipArchive(written, &archive, &error)) << error.toStdString();

  QHash<QString, QByteArray> entries;
  entries.insert(QStringLiteral("stale"), QByteArray("stale"));
  EXPECT_FALSE(readZipArchiveEntries(archive, requiredNames(), optionalNames(), &entries, &error));
  EXPECT_FALSE(error.isEmpty());
  EXPECT_TRUE(error.contains(QStringLiteral("重复文件"))) << error.toStdString();
  EXPECT_TRUE(error.contains(QStringLiteral("meta.json"))) << error.toStdString();
  EXPECT_TRUE(entries.isEmpty()) << "重复 basename 失败时 out 必须清空";
}

TEST(ZipArchive, CorruptArchiveFails)
{
  QHash<QString, QByteArray> entries;
  QString error;

  // 任意非 zip 字节：QZipReader 扫不到中央目录，最终以「缺少必需文件」失败，
  // 但对外必须是 false 且错误非空（不会抛异常）。
  entries.insert(QStringLiteral("stale"), QByteArray("stale"));
  EXPECT_FALSE(readZipArchiveEntries(QByteArray("not a zip at all"), requiredNames(),
                                     optionalNames(), &entries, &error));
  EXPECT_FALSE(error.isEmpty());
  EXPECT_TRUE(entries.isEmpty());

  // 空字节：入口直接报「压缩包为空」。
  error.clear();
  entries.insert(QStringLiteral("stale"), QByteArray("stale"));
  EXPECT_FALSE(
      readZipArchiveEntries(QByteArray(), requiredNames(), optionalNames(), &entries, &error));
  EXPECT_FALSE(error.isEmpty());
  EXPECT_TRUE(entries.isEmpty());
}

TEST(ZipArchive, OversizedEntryRejected)
{
  // 先确认上限常量本身合理：单文件 64 MiB，总大小/压缩包 256 MiB。
  EXPECT_EQ(kZipMaxEntryBytes, static_cast<qint64>(64) * 1024 * 1024);
  EXPECT_EQ(kZipMaxTotalBytes, static_cast<qint64>(256) * 1024 * 1024);
  EXPECT_EQ(kZipMaxArchiveBytes, static_cast<qint64>(256) * 1024 * 1024);
  EXPECT_LE(kZipMaxEntryBytes, kZipMaxTotalBytes);

  QByteArray archive("stale");
  QString error;
  {
    // 只分配一次 64 MiB + 1；writeZipArchive 在真正压缩之前就按大小拒绝，
    // 离开作用域后这块内存立即释放。
    const QByteArray oversized(static_cast<int>(kZipMaxEntryBytes + 1), 'x');
    QList<ZipEntry> entries;
    entries.append(ZipEntry{QStringLiteral("meta.json"), oversized});
    EXPECT_FALSE(writeZipArchive(entries, &archive, &error));
  }
  EXPECT_FALSE(error.isEmpty());
  EXPECT_TRUE(error.contains(QStringLiteral("meta.json"))) << error.toStdString();
  EXPECT_TRUE(archive.isEmpty()) << "拒绝超大条目时 out 必须清空";
}

TEST(ZipArchive, ExtractWritesWhitelistOnlyAndNoZipSlip)
{
  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());

  // ---- 场景一：../ 前缀与子目录条目按 basename 命中，解包只写白名单文件名 ----
  // 目标目录特意放在临时目录下面一层，这样「跑到目标目录之外」就落在
  // 我们自己的临时目录或其上一级，便于断言。
  const QString destination = temp.filePath(QStringLiteral("out"));
  const QByteArray evilData("{\"evil\":true}");
  const QList<ZipEntry> slipEntries{
      ZipEntry{QStringLiteral("../../evil.json"), evilData},
      ZipEntry{QStringLiteral("sub/nodes.json"), payloadFor(QStringLiteral("nodes.json"))},
      ZipEntry{QStringLiteral("sub/edges.json"), payloadFor(QStringLiteral("edges.json"))},
      ZipEntry{QStringLiteral("meta.json"), payloadFor(QStringLiteral("meta.json"))}};
  const QByteArray slipArchive = makeStoredZip(slipEntries);
  ASSERT_FALSE(slipArchive.isEmpty());

  QString error;
  ASSERT_TRUE(extractZipArchiveEntries(slipArchive, requiredNames(), optionalNames(), destination,
                                       &error))
      << error.toStdString();

  const QDir outDir(destination);
  // 只落白名单文件名，而且全部平铺：zip 内的 sub/ 目录层级被丢弃。
  const QStringList writtenFiles =
      outDir.entryList(QDir::Files | QDir::NoDotAndDotDot, QDir::Name);
  EXPECT_EQ(writtenFiles.join(QLatin1Char(',')),
            QStringLiteral("edges.json,meta.json,nodes.json"));
  EXPECT_TRUE(outDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty())
      << "zip 内的目录层级不应落盘";

  EXPECT_EQ(readFile(outDir.filePath(QStringLiteral("meta.json"))),
            payloadFor(QStringLiteral("meta.json")));
  EXPECT_EQ(readFile(outDir.filePath(QStringLiteral("nodes.json"))),
            payloadFor(QStringLiteral("nodes.json")));
  EXPECT_EQ(readFile(outDir.filePath(QStringLiteral("edges.json"))),
            payloadFor(QStringLiteral("edges.json")));

  // zip-slip：evil.json 不在白名单，绝不能写到目标目录、临时目录或临时目录的上一级。
  EXPECT_FALSE(QFileInfo::exists(outDir.filePath(QStringLiteral("evil.json"))));
  EXPECT_FALSE(QFileInfo::exists(temp.filePath(QStringLiteral("evil.json"))))
      << "目标目录的上一级（临时目录）不能出现 evil.json";
  EXPECT_FALSE(QFileInfo::exists(temp.filePath(QStringLiteral("../evil.json"))))
      << "临时目录的上一级不能出现 evil.json";

  // ---- 场景二：含绝对路径 /abs/meta.json 的五个条目 ----
  // 实测：QZipReader::fileInfoList() 会把 filePath 开头的 '.' 和 '/' 吃掉
  //（qzip.cpp 中 "eat leading and trailing ones"），zip_archive.cpp 再拿被改写
  // 后的路径 info.filePath 调 fileData()，就找不到原始条目 "/abs/meta.json"，
  // 因此这里先报「读取压缩包条目失败：meta.json」，而不是重复基名。
  const QList<ZipEntry> fiveEntries{
      ZipEntry{QStringLiteral("../../evil.json"), evilData},
      ZipEntry{QStringLiteral("/abs/meta.json"), payloadFor(QStringLiteral("meta.json"))},
      ZipEntry{QStringLiteral("sub/nodes.json"), payloadFor(QStringLiteral("nodes.json"))},
      ZipEntry{QStringLiteral("sub/edges.json"), payloadFor(QStringLiteral("edges.json"))},
      ZipEntry{QStringLiteral("meta.json"), payloadFor(QStringLiteral("meta.json"))}};
  const QByteArray fiveArchive = makeStoredZip(fiveEntries);
  ASSERT_FALSE(fiveArchive.isEmpty());

  const QString fiveDestination = temp.filePath(QStringLiteral("five-out"));
  error.clear();
  EXPECT_FALSE(extractZipArchiveEntries(fiveArchive, requiredNames(), optionalNames(),
                                        fiveDestination, &error));
  EXPECT_FALSE(error.isEmpty());
  EXPECT_TRUE(error.contains(QStringLiteral("读取压缩包条目失败"))) << error.toStdString();
  EXPECT_TRUE(error.contains(QStringLiteral("meta.json"))) << error.toStdString();
  EXPECT_TRUE(QDir(fiveDestination).entryList(QDir::Files | QDir::NoDotAndDotDot).isEmpty())
      << "读取阶段失败时不能落任何文件";

  // ---- 场景三：平铺 meta.json 在前、/abs/meta.json 在后 ----
  // 同一实现在「先命中 meta.json」时走重复基名分支，先报「重复文件」；
  // 两种顺序都失败，说明解包侧不会让绝对路径或重复 basename 蒙混过关。
  const QList<ZipEntry> duplicateEntries{
      ZipEntry{QStringLiteral("meta.json"), payloadFor(QStringLiteral("meta.json"))},
      ZipEntry{QStringLiteral("/abs/meta.json"), payloadFor(QStringLiteral("meta.json"))},
      ZipEntry{QStringLiteral("sub/nodes.json"), payloadFor(QStringLiteral("nodes.json"))}};
  const QByteArray duplicateArchive = makeStoredZip(duplicateEntries);
  ASSERT_FALSE(duplicateArchive.isEmpty());

  const QString duplicateDestination = temp.filePath(QStringLiteral("duplicate-out"));
  error.clear();
  EXPECT_FALSE(extractZipArchiveEntries(duplicateArchive, requiredNames(), optionalNames(),
                                        duplicateDestination, &error));
  EXPECT_TRUE(error.contains(QStringLiteral("重复文件"))) << error.toStdString();
  EXPECT_TRUE(error.contains(QStringLiteral("meta.json"))) << error.toStdString();
  EXPECT_TRUE(
      QDir(duplicateDestination).entryList(QDir::Files | QDir::NoDotAndDotDot).isEmpty());
}

TEST(ZipArchive, ZipFilesFromDirectory)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());

  const QStringList names = allNames();
  for (const QString& name : names)
  {
    ASSERT_TRUE(writeFile(root.filePath(name), payloadFor(name))) << name.toStdString();
  }

  QByteArray archive;
  QString error;
  ASSERT_TRUE(zipFilesFromDirectory(root.path(), names, &archive, &error))
      << error.toStdString();
  EXPECT_FALSE(archive.isEmpty());

  QHash<QString, QByteArray> entries;
  ASSERT_TRUE(readZipArchiveEntries(archive, requiredNames(), optionalNames(), &entries, &error))
      << error.toStdString();
  EXPECT_EQ(entries.size(), names.size());
  for (const QString& name : names)
  {
    ASSERT_TRUE(entries.contains(name)) << name.toStdString();
    EXPECT_EQ(entries.value(name), payloadFor(name)) << name.toStdString();
  }
}

TEST(ZipArchive, ZipFilesFromDirectoryMissingFileFails)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());

  // 故意不写 landmarks.json：打包必须整体失败，避免生成残缺地图。
  const QStringList names = allNames();
  for (const QString& name : names)
  {
    if (name == QStringLiteral("landmarks.json"))
    {
      continue;
    }
    ASSERT_TRUE(writeFile(root.filePath(name), payloadFor(name))) << name.toStdString();
  }

  QByteArray archive("stale");
  QString error;
  EXPECT_FALSE(zipFilesFromDirectory(root.path(), names, &archive, &error));
  EXPECT_FALSE(error.isEmpty());
  EXPECT_TRUE(error.contains(QStringLiteral("landmarks.json"))) << error.toStdString();
  EXPECT_TRUE(archive.isEmpty()) << "打包失败时 out 必须清空";
}

TEST(ZipArchive, InvalidEntryNames)
{
  // 空名、.. 路径段、绝对路径、反斜杠、Windows 盘符、空路径段都必须拒绝。
  const QStringList invalidNames{
      QString(),
      QStringLiteral("../x"),
      QStringLiteral("/abs/x"),
      QStringLiteral("a\\b"),
      QStringLiteral("C:/x"),
      QStringLiteral("a//b"),
  };
  for (const QString& name : invalidNames)
  {
    QString error;
    EXPECT_FALSE(isValidZipEntryName(name, &error)) << name.toStdString();
    EXPECT_FALSE(error.isEmpty()) << name.toStdString();
  }

  QString error;
  EXPECT_TRUE(isValidZipEntryName(QStringLiteral("meta.json"), &error)) << error.toStdString();
  EXPECT_TRUE(error.isEmpty()) << "合法名字不应写错误";
  EXPECT_TRUE(isValidZipEntryName(QStringLiteral("sub/meta.json"), &error))
      << error.toStdString();
}

TEST(ZipArchive, RejectsUnsafeNamesOnWrite)
{
  QByteArray archive("stale");
  QString error;
  const QList<ZipEntry> entries{
      ZipEntry{QStringLiteral("../x.json"), QByteArray("[]")},
      ZipEntry{QStringLiteral("meta.json"), QByteArray("[]")}};

  EXPECT_FALSE(writeZipArchive(entries, &archive, &error));
  EXPECT_FALSE(error.isEmpty());
  EXPECT_TRUE(error.contains(QStringLiteral("../x.json"))) << error.toStdString();
  EXPECT_TRUE(archive.isEmpty()) << "条目名非法时 out 必须清空";
}

TEST(ZipArchive, NonAsciiTreeEntryRoundTrip)
{
  // 中文 Windows 的「复件」文件名在 zip 里是 UTF-8；Qt 5.12 QZipReader::fileData
  // 用 fromLocal8Bit 查找，曾在导入时误报「读取压缩包条目失败：…（复件）.yaml」。
  const QString name = QStringLiteral("calibration/sensors（复件）.yaml");
  const QByteArray payload("runtime: v1\n");
  QList<ZipEntry> entries;
  entries.append(ZipEntry{name, payload});
  QByteArray archive;
  QString error;
  ASSERT_TRUE(writeZipArchiveTree(entries, QStringList{QStringLiteral("calibration")}, &archive,
                                  &error))
      << error.toStdString();

  QList<ZipEntry> files;
  QStringList directories;
  ASSERT_TRUE(readZipArchiveTree(archive, &files, &directories, &error)) << error.toStdString();
  ASSERT_EQ(files.size(), 1);
  EXPECT_EQ(files.first().name, name);
  EXPECT_EQ(files.first().data, payload);
  EXPECT_EQ(directories, QStringList{QStringLiteral("calibration")});
}

TEST(ZipArchive, NonAsciiWhitelistEntryReadable)
{
  const QString name = QStringLiteral("sensors（复件）.yaml");
  const QByteArray payload("sensors: []\n");
  QList<ZipEntry> entries;
  entries.append(ZipEntry{name, payload});
  QByteArray archive;
  QString error;
  ASSERT_TRUE(writeZipArchive(entries, &archive, &error)) << error.toStdString();

  QHash<QString, QByteArray> out;
  ASSERT_TRUE(readZipArchiveEntries(archive, QStringList{name}, QStringList(), &out, &error))
      << error.toStdString();
  EXPECT_EQ(out.value(name), payload);
}

int main(int argc, char** argv)
{
  ::testing::InitGoogleTest(&argc, argv);
  QCoreApplication app(argc, argv);
  return RUN_ALL_TESTS();
}

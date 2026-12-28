/**
 * @file zip_archive_smoke.cpp
 * @brief ZIP 归档冒烟：六个 JSON 条目打包 → 读回校验 → 解包到临时目录
 *
 * 用法：
 *   zip_archive_smoke.exe
 *
 * 不依赖 GTest / CMake / 显示器，只走 QtCore + QtGui（内部 QZipReader / QZipWriter）：
 * 退出码 0 = 通过；任何失败都把中文原因写到 stderr 并返回 1。
 * 构建（在 src/ant_ui/test/qmake 目录）：
 *   qmake zip_archive_smoke.pro && mingw32-make
 */
#include <QByteArray>
#include <QCoreApplication>
#include <QFile>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>

#include <cstdio>

#include "ant_ui/storage/zip_archive.h"

namespace
{

int g_failures = 0;

/** @brief 记录一项检查；失败时把中文原因写到 stderr，最后统一返回 1。 */
void check(bool condition, const QString& what)
{
  if (condition)
  {
    std::printf("  PASS  %s\n", what.toUtf8().constData());
    return;
  }
  ++g_failures;
  std::fprintf(stderr, "  FAIL  %s\n", what.toUtf8().constData());
}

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

}  // namespace

int main(int argc, char** argv)
{
  QCoreApplication app(argc, argv);

  const QStringList names = allNames();

  // 1. 在内存里把六个条目打成 zip。
  QList<ant_ui::storage::ZipEntry> entries;
  for (const QString& name : names)
  {
    ant_ui::storage::ZipEntry entry;
    entry.name = name;
    entry.data = payloadFor(name);
    entries.append(entry);
  }

  QByteArray archive;
  QString error;
  if (!ant_ui::storage::writeZipArchive(entries, &archive, &error))
  {
    std::fprintf(stderr, "写入压缩包失败：%s\n", error.toUtf8().constData());
    return 1;
  }
  check(!archive.isEmpty(), QStringLiteral("生成的压缩包非空"));

  // 2. 读回六个条目，逐个核对大小与内容。
  QHash<QString, QByteArray> readBack;
  if (!ant_ui::storage::readZipArchiveEntries(archive, requiredNames(), optionalNames(), &readBack,
                                              &error))
  {
    std::fprintf(stderr, "读取压缩包失败：%s\n", error.toUtf8().constData());
    return 1;
  }
  check(readBack.size() == names.size(), QStringLiteral("读回六个条目"));

  for (const QString& name : names)
  {
    if (!readBack.contains(name))
    {
      check(false, QStringLiteral("缺少读回条目 %1").arg(name));
      continue;
    }
    const QByteArray expected = payloadFor(name);
    check(readBack.value(name).size() == expected.size(),
          QStringLiteral("条目大小一致 %1").arg(name));
    check(readBack.value(name) == expected, QStringLiteral("条目内容一致 %1").arg(name));
  }

  // 3. 解包到临时目录，核对落盘文件名与内容。
  QTemporaryDir destination;
  if (!destination.isValid())
  {
    std::fprintf(stderr, "无法创建临时解包目录\n");
    return 1;
  }
  if (!ant_ui::storage::extractZipArchiveEntries(archive, requiredNames(), optionalNames(),
                                                 destination.path(), &error))
  {
    std::fprintf(stderr, "解包失败：%s\n", error.toUtf8().constData());
    return 1;
  }

  for (const QString& name : names)
  {
    QFile file(destination.filePath(name));
    if (!file.open(QIODevice::ReadOnly))
    {
      check(false, QStringLiteral("解包文件可读 %1").arg(name));
      continue;
    }
    check(file.readAll() == payloadFor(name), QStringLiteral("解包内容一致 %1").arg(name));
  }

  // 4. 非 ASCII 文件名往返：中文 Windows 的「复件」等文件名曾因 Qt 5.12
  //    QZipReader::fileData() 用 fromLocal8Bit 比较 UTF-8 文件名而读不出。
  {
    const QString nonAsciiName = QStringLiteral("calibration/sensors（复件）.yaml");
    ant_ui::storage::ZipEntry nonAsciiEntry;
    nonAsciiEntry.name = nonAsciiName;
    nonAsciiEntry.data = QByteArray("runtime: v1\n");
    const QList<ant_ui::storage::ZipEntry> treeEntries{nonAsciiEntry};
    const QStringList treeDirectories{QStringLiteral("calibration")};
    QByteArray treeArchive;
    QString treeError;
    check(ant_ui::storage::writeZipArchiveTree(treeEntries, treeDirectories, &treeArchive,
                                              &treeError),
          QStringLiteral("非 ASCII 条目写入树形 zip：%1").arg(treeError));
    QList<ant_ui::storage::ZipEntry> readTree;
    QStringList readDirectories;
    treeError.clear();
    check(ant_ui::storage::readZipArchiveTree(treeArchive, &readTree, &readDirectories, &treeError),
          QStringLiteral("非 ASCII 条目读回：%1").arg(treeError));
    check(readTree.size() == 1 && readTree.first().name == nonAsciiName &&
              readTree.first().data == nonAsciiEntry.data,
          QStringLiteral("非 ASCII 条目名称与内容一致"));
  }

  if (g_failures != 0)
  {
    std::fprintf(stderr, "ZIP 归档冒烟失败：%d 项不通过\n", g_failures);
    return 1;
  }
  std::printf("OK\n");
  return 0;
}

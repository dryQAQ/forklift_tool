#include "ant_ui/storage/zip_archive.h"

#include <QBuffer>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QSet>
#include <QtEndian>

// Qt 私有头：QtZipReader / QZipWriter 随 QtGui 发布（QT += gui-private /
// Qt5Gui_PRIVATE_INCLUDE_DIRS）。只在本 .cpp 里使用，不污染公共头。
#include <QtGui/private/qzipreader_p.h>
#include <QtGui/private/qzipwriter_p.h>

namespace ant_ui
{
namespace storage
{
namespace
{

/** @brief 把 qint64 字节数写成 "12.3 MiB"，用于中文错误消息。 */
QString mibText(qint64 bytes)
{
  return QStringLiteral("%1 MiB").arg(QString::number(static_cast<double>(bytes) / (1024.0 * 1024.0),
                                                      'f', 1));
}

void setError(QString* error, const QString& text)
{
  if (error != nullptr)
  {
    *error = text;
  }
}

/** @brief 全模块统一的失败出口：写 error 并返回 false。 */
bool fail(QString* error, const QString& text)
{
  setError(error, text);
  return false;
}

}  // namespace

/**
 * @brief 按 FileInfo 读取条目内容，绕过 Qt 5.12 QZipReader 的非 ASCII 文件名缺陷。
 *
 * QZipReader::fileInfoList() 对带 UTF-8 标志（general purpose bit 11）的条目用
 * QString::fromUtf8() 解码文件名，但 fileData() 用 QString::fromLocal8Bit() 比较
 * 中央目录里的原始文件名。中文 Windows 的本地代码页是 GBK：UTF-8 文件名经
 * fromLocal8Bit 变成乱码，fileData(info.filePath) 找不到条目、返回空，于是
 * 合法条目被误报为「读取压缩包条目失败」（例如 calibration/sensors（复件）.yaml）。
 * 这里按 fileData 的内部口径，用 UTF-8 字节重建一次查询名再读；两个解包入口共用。
 */
QByteArray zipEntryData(QZipReader& reader, const QZipReader::FileInfo& info)
{
  const QByteArray direct = reader.fileData(info.filePath);
  if (direct.size() == static_cast<int>(info.size))
  {
    return direct;
  }
  const QString local8BitFileName = QString::fromLocal8Bit(info.filePath.toUtf8());
  if (local8BitFileName != info.filePath)
  {
    const QByteArray fallback = reader.fileData(local8BitFileName);
    if (fallback.size() == static_cast<int>(info.size))
    {
      return fallback;
    }
  }
  return direct;
}

bool isValidZipEntryName(const QString& name, QString* error)
{
  if (name.isEmpty())
  {
    return fail(error, QStringLiteral("压缩包条目名为空"));
  }
  if (name.contains(QLatin1Char('\\')))
  {
    return fail(error, QStringLiteral("压缩包条目名不能包含反斜杠：%1").arg(name));
  }
  if (name.endsWith(QLatin1Char('/')))
  {
    return fail(error, QStringLiteral("压缩包条目名不能以斜杠结尾：%1").arg(name));
  }
  if (name.startsWith(QLatin1Char('/')) || QDir::isAbsolutePath(name) ||
      (name.size() > 1 && name.at(1) == QLatin1Char(':')))
  {
    return fail(error, QStringLiteral("压缩包条目名不能是绝对路径：%1").arg(name));
  }
  if (name.contains(QChar(0)))
  {
    return fail(error, QStringLiteral("压缩包条目名包含非法字符：%1").arg(name));
  }
  const QStringList parts = name.split(QLatin1Char('/'));
  for (const QString& part : parts)
  {
    if (part.isEmpty())
    {
      return fail(error, QStringLiteral("压缩包条目名包含空路径段：%1").arg(name));
    }
    if (part == QLatin1String("..") || part == QLatin1String("."))
    {
      return fail(error, QStringLiteral("压缩包条目名不能包含 . 或 .. 路径段：%1").arg(name));
    }
  }
  return true;
}

bool writeZipArchive(const QList<ZipEntry>& entries, QByteArray* out, QString* error)
{
  if (out == nullptr)
  {
    return fail(error, QStringLiteral("内部错误：压缩包输出缓冲为空"));
  }
  out->clear();
  if (entries.isEmpty())
  {
    return fail(error, QStringLiteral("没有要写入压缩包的文件"));
  }

  QSet<QString> seenNames;
  qint64 totalBytes = 0;
  for (const ZipEntry& entry : entries)
  {
    if (!isValidZipEntryName(entry.name, error))
    {
      return false;
    }
    if (seenNames.contains(entry.name))
    {
      return fail(error, QStringLiteral("压缩包条目重复：%1").arg(entry.name));
    }
    seenNames.insert(entry.name);
    const qint64 size = entry.data.size();
    if (size > kZipMaxEntryBytes)
    {
      return fail(error, QStringLiteral("压缩包条目 %1 过大（%2，单文件上限 %3）")
                             .arg(entry.name, mibText(size), mibText(kZipMaxEntryBytes)));
    }
    totalBytes += size;
    if (totalBytes > kZipMaxTotalBytes)
    {
      return fail(error, QStringLiteral("地图内容过大（%1，压缩包总上限 %2）")
                             .arg(mibText(totalBytes), mibText(kZipMaxTotalBytes)));
    }
  }

  // QZipWriter 在 close() 时写中央目录；QBuffer 直接写进 out，关闭后内容仍在。
  QBuffer buffer(out);
  if (!buffer.open(QIODevice::WriteOnly))
  {
    return fail(error, QStringLiteral("无法创建内存压缩包缓冲"));
  }
  {
    QZipWriter writer(&buffer);
    for (const ZipEntry& entry : entries)
    {
      writer.addFile(entry.name, entry.data);
    }
    writer.close();
    if (writer.status() != QZipWriter::NoError)
    {
      out->clear();
      return fail(error, QStringLiteral("生成压缩包失败（Qt 状态码 %1）")
                             .arg(static_cast<int>(writer.status())));
    }
  }
  buffer.close();
  if (out->isEmpty())
  {
    return fail(error, QStringLiteral("生成压缩包失败：结果为空"));
  }
  return true;
}

bool readZipArchiveEntries(const QByteArray& bytes, const QStringList& requiredNames,
                           const QStringList& optionalNames, QHash<QString, QByteArray>* out,
                           QString* error)
{
  if (out != nullptr)
  {
    out->clear();
  }
  if (bytes.isEmpty())
  {
    return fail(error, QStringLiteral("压缩包为空"));
  }
  if (bytes.size() > kZipMaxArchiveBytes)
  {
    return fail(error, QStringLiteral("压缩包过大（%1，上限 %2）")
                           .arg(mibText(bytes.size()), mibText(kZipMaxArchiveBytes)));
  }

  QSet<QString> wanted;
  for (const QString& name : requiredNames)
  {
    if (!name.isEmpty())
    {
      wanted.insert(name);
    }
  }
  for (const QString& name : optionalNames)
  {
    if (!name.isEmpty())
    {
      wanted.insert(name);
    }
  }
  if (wanted.isEmpty())
  {
    return fail(error, QStringLiteral("内部错误：没有声明要读取的文件名"));
  }

  QBuffer device;
  device.setData(bytes);
  if (!device.open(QIODevice::ReadOnly))
  {
    return fail(error, QStringLiteral("无法读取压缩包内容"));
  }

  QHash<QString, QByteArray> entries;
  qint64 totalBytes = 0;
  {
    QZipReader reader(&device);
    if (!reader.isReadable())
    {
      return fail(error, QStringLiteral("压缩包已损坏或不是有效的 zip 文件"));
    }
    const QVector<QZipReader::FileInfo> infos = reader.fileInfoList();
    for (const QZipReader::FileInfo& info : infos)
    {
      if (info.isDir)
      {
        continue;
      }
      // 按 basename 匹配：兼容 zip 内的 folder/meta.json 与 Windows 路径。
      const QString name = QFileInfo(QDir::fromNativeSeparators(info.filePath)).fileName();
      if (name.isEmpty() || !wanted.contains(name))
      {
        continue;
      }
      if (entries.contains(name))
      {
        return fail(error, QStringLiteral("压缩包内存在重复文件：%1").arg(name));
      }
      if (info.size > kZipMaxEntryBytes)
      {
        return fail(error, QStringLiteral("压缩包条目 %1 过大（%2，单文件上限 %3）")
                               .arg(name, mibText(info.size), mibText(kZipMaxEntryBytes)));
      }
      totalBytes += info.size;
      if (totalBytes > kZipMaxTotalBytes)
      {
        return fail(error, QStringLiteral("压缩包解压后过大（%1，总上限 %2）")
                               .arg(mibText(totalBytes), mibText(kZipMaxTotalBytes)));
      }
      const QByteArray data = zipEntryData(reader, info);
      if (data.isEmpty() && info.size > 0)
      {
        return fail(error, QStringLiteral("读取压缩包条目失败：%1").arg(name));
      }
      entries.insert(name, data);
    }
    reader.close();
  }
  device.close();

  QStringList missing;
  for (const QString& name : requiredNames)
  {
    if (!name.isEmpty() && !entries.contains(name))
    {
      missing.append(name);
    }
  }
  if (!missing.isEmpty())
  {
    return fail(error, QStringLiteral("压缩包缺少必需文件：%1")
                           .arg(missing.join(QStringLiteral("、"))));
  }

  if (out != nullptr)
  {
    *out = entries;
  }
  return true;
}

bool zipFilesFromDirectory(const QString& directory, const QStringList& names, QByteArray* out,
                           QString* error)
{
  if (out == nullptr)
  {
    return fail(error, QStringLiteral("内部错误：压缩包输出缓冲为空"));
  }
  out->clear();
  const QString root = QDir::fromNativeSeparators(directory.trimmed());
  if (root.isEmpty())
  {
    return fail(error, QStringLiteral("暂存目录为空，无法生成压缩包"));
  }
  if (names.isEmpty())
  {
    return fail(error, QStringLiteral("没有要打包的地图文件"));
  }

  QList<ZipEntry> entries;
  for (const QString& name : names)
  {
    const QString path = QDir(root).filePath(name);
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
      return fail(error, QStringLiteral("地图文件缺失或无法读取：%1").arg(name));
    }
    if (file.size() > kZipMaxEntryBytes)
    {
      return fail(error, QStringLiteral("地图文件过大：%1（%2，上限 %3）")
                             .arg(name, mibText(file.size()), mibText(kZipMaxEntryBytes)));
    }
    ZipEntry entry;
    entry.name = name;
    entry.data = file.readAll();
    entries.append(entry);
  }
  return writeZipArchive(entries, out, error);
}

bool extractZipArchiveEntries(const QByteArray& bytes, const QStringList& requiredNames,
                              const QStringList& optionalNames, const QString& destination,
                              QString* error)
{
  QHash<QString, QByteArray> entries;
  if (!readZipArchiveEntries(bytes, requiredNames, optionalNames, &entries, error))
  {
    return false;
  }

  const QString root = QDir::fromNativeSeparators(destination.trimmed());
  if (root.isEmpty())
  {
    return fail(error, QStringLiteral("解压目标目录为空"));
  }
  if (!QDir().mkpath(root))
  {
    return fail(error, QStringLiteral("无法创建解压目录：%1").arg(root));
  }

  // 白名单之外的旧文件不动；白名单内的先清掉，避免上一次解压的残留被当成新地图。
  QStringList whitelist = requiredNames;
  for (const QString& name : optionalNames)
  {
    if (!whitelist.contains(name))
    {
      whitelist.append(name);
    }
  }
  for (const QString& name : whitelist)
  {
    const QString path = QDir(root).filePath(name);
    if (QFileInfo::exists(path) && !QFile::remove(path))
    {
      return fail(error, QStringLiteral("无法覆盖旧地图文件：%1").arg(path));
    }
  }

  for (auto it = entries.constBegin(); it != entries.constEnd(); ++it)
  {
    const QString path = QDir(root).filePath(it.key());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
    {
      return fail(error, QStringLiteral("无法写入解压文件：%1（%2）")
                             .arg(it.key(), file.errorString()));
    }
    if (file.write(it.value()) != it.value().size() || !file.commit())
    {
      return fail(error, QStringLiteral("写入解压文件失败：%1（%2）")
                             .arg(it.key(), file.errorString()));
    }
  }
  return true;
}

namespace
{

/** @brief 树形 API 的目录名（去结尾斜杠），复用条目名校验。 */
bool normalizedZipDirectory(const QString& raw, QString* normalized, QString* error)
{
  QString name = QDir::fromNativeSeparators(raw);
  while (name.endsWith(QLatin1Char('/')))
  {
    name.chop(1);
  }
  if (!isValidZipEntryName(name, error))
  {
    return false;
  }
  if (normalized != nullptr)
  {
    *normalized = name;
  }
  return true;
}

// Qt 5.12 将目录所有者的执行权限误写成写权限，补齐中央目录里的 Unix 权限位。
// QZipWriter 生成的 ZIP 无归档注释，且目录条目先于文件条目写入。
bool setZipDirectoryOwnerExecute(QByteArray* archive, int directoryCount)
{
  constexpr int endRecordSize = 22;
  constexpr int centralHeaderSize = 46;
  constexpr int centralOffsetField = 16;
  constexpr int unixModeField = 40;
  const int endRecord = archive->size() - endRecordSize;
  if (endRecord < 0 || archive->mid(endRecord, 4) != QByteArrayLiteral("PK\x05\x06"))
  {
    return false;
  }

  char* const bytes = archive->data();
  qint64 offset = qFromLittleEndian<quint32>(bytes + endRecord + centralOffsetField);
  for (int i = 0; i < directoryCount; ++i)
  {
    if (offset > endRecord - centralHeaderSize ||
        archive->mid(static_cast<int>(offset), 4) != QByteArrayLiteral("PK\x01\x02"))
    {
      return false;
    }
    char* const header = bytes + offset;
    const quint16 mode = qFromLittleEndian<quint16>(header + unixModeField);
    if ((mode & 0170000) != 0040000)
    {
      return false;
    }
    qToLittleEndian<quint16>(mode | 0100, header + unixModeField);
    offset += centralHeaderSize + qFromLittleEndian<quint16>(header + 28) +
              qFromLittleEndian<quint16>(header + 30) + qFromLittleEndian<quint16>(header + 32);
  }
  return true;
}

}  // namespace

bool writeZipArchiveTree(const QList<ZipEntry>& files, const QStringList& directories,
                         QByteArray* out, QString* error)
{
  if (out == nullptr)
  {
    return fail(error, QStringLiteral("内部错误：压缩包输出缓冲为空"));
  }
  out->clear();
  if (files.isEmpty() && directories.isEmpty())
  {
    return fail(error, QStringLiteral("没有要写入压缩包的文件"));
  }

  QSet<QString> seenNames;
  QSet<QString> seenDirectories;
  QStringList normalizedDirectories;
  qint64 totalBytes = 0;
  for (const QString& rawDirectory : directories)
  {
    QString directory;
    if (!normalizedZipDirectory(rawDirectory, &directory, error))
    {
      return false;
    }
    if (seenDirectories.contains(directory) || seenNames.contains(directory))
    {
      return fail(error, QStringLiteral("压缩包目录重复：%1").arg(directory));
    }
    seenDirectories.insert(directory);
    normalizedDirectories.append(directory);
  }
  for (const ZipEntry& entry : files)
  {
    if (!isValidZipEntryName(entry.name, error))
    {
      return false;
    }
    if (seenNames.contains(entry.name))
    {
      return fail(error, QStringLiteral("压缩包条目重复：%1").arg(entry.name));
    }
    if (seenDirectories.contains(entry.name))
    {
      return fail(error, QStringLiteral("压缩包条目与目录同名：%1").arg(entry.name));
    }
    seenNames.insert(entry.name);
    const qint64 size = entry.data.size();
    if (size > kZipMaxEntryBytes)
    {
      return fail(error, QStringLiteral("压缩包条目 %1 过大（%2，单文件上限 %3）")
                             .arg(entry.name, mibText(size), mibText(kZipMaxEntryBytes)));
    }
    totalBytes += size;
    if (totalBytes > kZipMaxTotalBytes)
    {
      return fail(error, QStringLiteral("压缩包内容过大（%1，压缩包总上限 %2）")
                             .arg(mibText(totalBytes), mibText(kZipMaxTotalBytes)));
    }
  }

  QBuffer buffer(out);
  if (!buffer.open(QIODevice::WriteOnly))
  {
    return fail(error, QStringLiteral("无法创建内存压缩包缓冲"));
  }
  {
    QZipWriter writer(&buffer);
    // Linux 解压工具可能在创建子项之前应用目录权限，目录必须可进入。
    const QFile::Permissions filePermissions =
        QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup | QFile::ReadOther;
    writer.setCreationPermissions(filePermissions | QFile::ExeOwner | QFile::ExeGroup |
                                  QFile::ExeOther);
    for (const QString& directory : normalizedDirectories)
    {
      writer.addDirectory(directory + QLatin1Char('/'));
    }
    writer.setCreationPermissions(filePermissions);
    for (const ZipEntry& entry : files)
    {
      writer.addFile(entry.name, entry.data);
    }
    writer.close();
    if (writer.status() != QZipWriter::NoError)
    {
      out->clear();
      return fail(error, QStringLiteral("生成压缩包失败（Qt 状态码 %1）")
                             .arg(static_cast<int>(writer.status())));
    }
  }
  buffer.close();
  if (out->isEmpty())
  {
    return fail(error, QStringLiteral("生成压缩包失败：结果为空"));
  }
  if (!normalizedDirectories.isEmpty() &&
      !setZipDirectoryOwnerExecute(out, normalizedDirectories.size()))
  {
    out->clear();
    return fail(error, QStringLiteral("生成压缩包失败：无法设置目录权限"));
  }
  return true;
}

bool readZipArchiveTree(const QByteArray& bytes, QList<ZipEntry>* files,
                        QStringList* directories, QString* error)
{
  if (files == nullptr && directories == nullptr)
  {
    return fail(error, QStringLiteral("内部错误：树形压缩包输出为空"));
  }
  if (files != nullptr)
  {
    files->clear();
  }
  if (directories != nullptr)
  {
    directories->clear();
  }
  if (bytes.isEmpty())
  {
    return fail(error, QStringLiteral("压缩包为空"));
  }
  if (bytes.size() > kZipMaxArchiveBytes)
  {
    return fail(error, QStringLiteral("压缩包过大（%1，上限 %2）")
                           .arg(mibText(bytes.size()), mibText(kZipMaxArchiveBytes)));
  }

  QBuffer device;
  device.setData(bytes);
  if (!device.open(QIODevice::ReadOnly))
  {
    return fail(error, QStringLiteral("无法读取压缩包内容"));
  }

  QList<ZipEntry> parsedFiles;
  QStringList parsedDirectories;
  QSet<QString> fileNames;
  QSet<QString> directoryNames;
  qint64 totalBytes = 0;
  {
    QZipReader reader(&device);
    if (!reader.isReadable())
    {
      return fail(error, QStringLiteral("压缩包已损坏或不是有效的 zip 文件"));
    }
    const QVector<QZipReader::FileInfo> infos = reader.fileInfoList();
    for (const QZipReader::FileInfo& info : infos)
    {
      if (info.isSymLink)
      {
        return fail(error, QStringLiteral("压缩包不能包含符号链接：%1").arg(info.filePath));
      }
      QString name = QDir::fromNativeSeparators(info.filePath);
      if (info.isDir)
      {
        while (name.endsWith(QLatin1Char('/')))
        {
          name.chop(1);
        }
        if (name.isEmpty())
        {
          continue;  // 包根的 "./" 之类目录项没有落盘意义
        }
        if (!isValidZipEntryName(name, error))
        {
          return false;
        }
        if (directoryNames.contains(name) || fileNames.contains(name))
        {
          return fail(error, QStringLiteral("压缩包条目重复：%1").arg(name));
        }
        directoryNames.insert(name);
        parsedDirectories.append(name);
        continue;
      }
      if (!info.isFile)
      {
        return fail(error, QStringLiteral("压缩包含有不支持的条目：%1").arg(info.filePath));
      }
      if (!isValidZipEntryName(name, error))
      {
        return false;
      }
      if (fileNames.contains(name) || directoryNames.contains(name))
      {
        return fail(error, QStringLiteral("压缩包条目重复：%1").arg(name));
      }
      if (info.size < 0 || info.size > kZipMaxEntryBytes)
      {
        return fail(error, QStringLiteral("压缩包条目 %1 过大（单文件上限 %2）")
                               .arg(name, mibText(kZipMaxEntryBytes)));
      }
      totalBytes += info.size;
      if (totalBytes > kZipMaxTotalBytes)
      {
        return fail(error, QStringLiteral("压缩包解压后过大（总上限 %1）")
                               .arg(mibText(kZipMaxTotalBytes)));
      }
      const QByteArray data = zipEntryData(reader, info);
      if (data.size() != static_cast<int>(info.size))
      {
        return fail(error, QStringLiteral("读取压缩包条目失败：%1").arg(name));
      }
      ZipEntry entry;
      entry.name = name;
      entry.data = data;
      parsedFiles.append(entry);
      fileNames.insert(name);
    }
    reader.close();
  }
  device.close();

  // 目录条目与文件条目不得同名（即便 zip 内先出现文件、后出现同名目录）。
  for (const QString& directory : parsedDirectories)
  {
    if (fileNames.contains(directory))
    {
      return fail(error, QStringLiteral("压缩包条目与目录同名：%1").arg(directory));
    }
  }
  // 不能出现 “a” 是文件、同时又有 “a/b” 的条目：落盘时无法同时成立。
  auto hasFileAncestor = [&fileNames](const QString& name) {
    int slash = name.lastIndexOf(QLatin1Char('/'));
    while (slash > 0)
    {
      const QString ancestor = name.left(slash);
      if (fileNames.contains(ancestor))
      {
        return ancestor;
      }
      slash = ancestor.lastIndexOf(QLatin1Char('/'));
    }
    return QString();
  };
  for (const QString& name : fileNames)
  {
    const QString ancestor = hasFileAncestor(name);
    if (!ancestor.isEmpty())
    {
      return fail(error, QStringLiteral("压缩包条目路径冲突（%1 既是文件又是目录）").arg(ancestor));
    }
  }
  for (const QString& name : directoryNames)
  {
    const QString ancestor = hasFileAncestor(name);
    if (!ancestor.isEmpty())
    {
      return fail(error, QStringLiteral("压缩包条目路径冲突（%1 既是文件又是目录）").arg(ancestor));
    }
  }

  if (files != nullptr)
  {
    *files = parsedFiles;
  }
  if (directories != nullptr)
  {
    *directories = parsedDirectories;
  }
  return true;
}

}  // namespace storage
}  // namespace ant_ui

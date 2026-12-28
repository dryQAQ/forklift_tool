#include "ant_ui/storage/remote_fs.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

namespace ant_ui
{
namespace view
{
namespace
{

void setError(QString* error, const QString& message)
{
  if (error != nullptr)
  {
    *error = message;
  }
}

}  // namespace

LocalFs::LocalFs(QString root) : root_(std::move(root))
{
}

QString LocalFs::resolve(const QString& path) const
{
  if (root_.isEmpty())
  {
    return path;
  }
  return QDir(root_).filePath(path);
}

bool LocalFs::exists(const QString& path) const
{
  return QFileInfo::exists(resolve(path));
}

bool IRemoteFs::listEntries(const QString& directory, QList<FileEntry>* entries,
                            QString* error) const
{
  if (entries == nullptr)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("目录列表输出为空");
    }
    return false;
  }
  entries->clear();
  if (!exists(directory))
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("目录不存在：%1").arg(directory);
    }
    return false;
  }
  const QString prefix = directory.endsWith(QLatin1Char('/')) || directory.isEmpty()
                             ? directory
                             : directory + QLatin1Char('/');
  for (const QString& name : list(directory))
  {
    if (name.isEmpty() || name == QLatin1String(".") || name == QLatin1String("..") ||
        name.contains(QLatin1Char('/')) || name.contains(QLatin1Char('\\')))
    {
      continue;
    }
    FileEntry entry;
    if (!stat(prefix + name, &entry))
    {
      if (error != nullptr)
      {
        *error = QStringLiteral("无法读取目录项状态：%1").arg(prefix + name);
      }
      return false;
    }
    entries->append(entry);
  }
  return true;
}

bool LocalFs::stat(const QString& path, FileEntry* entry) const
{
  const QFileInfo info(resolve(path));
  if (!info.exists())
  {
    return false;
  }
  if (entry != nullptr)
  {
    entry->path = info.absoluteFilePath();
    entry->isDirectory = info.isDir();
    entry->size = info.size();
    entry->modified = info.lastModified();
  }
  return true;
}

QStringList LocalFs::list(const QString& directory) const
{
  const QDir dir(resolve(directory));
  if (!dir.exists())
  {
    return {};
  }
  return dir.entryList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
}

bool LocalFs::listEntries(const QString& directory, QList<FileEntry>* entries,
                          QString* error) const
{
  if (entries == nullptr)
  {
    setError(error, QStringLiteral("目录列表输出为空"));
    return false;
  }
  entries->clear();
  const QDir dir(resolve(directory));
  if (!dir.exists())
  {
    setError(error, QStringLiteral("目录不存在：%1").arg(directory));
    return false;
  }
  const QFileInfoList infos =
      dir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
  for (const QFileInfo& info : infos)
  {
    if (info.isSymLink())
    {
      continue;  // 不跟随符号链接，避免导出时越出目录或循环
    }
    FileEntry entry;
    entry.path = info.absoluteFilePath();
    entry.isDirectory = info.isDir();
    entry.size = info.size();
    entry.modified = info.lastModified();
    entries->append(entry);
  }
  return true;
}

QByteArray LocalFs::read(const QString& path, QString* error) const
{
  QFile file(resolve(path));
  if (!file.open(QIODevice::ReadOnly))
  {
    setError(error, QStringLiteral("无法读取 %1：%2").arg(path, file.errorString()));
    return {};
  }
  return file.readAll();
}

bool LocalFs::writeAtomically(const QString& path, const QByteArray& content,
                              const QByteArray& expectedHash, QString* error)
{
  const QString target = resolve(path);

  if (!expectedHash.isEmpty())
  {
    const QByteArray current = sha256OfFile(target);
    if (!current.isEmpty() && current != expectedHash)
    {
      setError(error, QStringLiteral("文件已被改动（hash 不一致），未写入：%1").arg(path));
      return false;
    }
  }

  QDir().mkpath(QFileInfo(target).absolutePath());

  // QSaveFile：写临时文件 + 失败回滚，不会留下半截文件。
  QSaveFile file(target);
  if (!file.open(QIODevice::WriteOnly))
  {
    setError(error, QStringLiteral("无法写入 %1：%2").arg(path, file.errorString()));
    return false;
  }
  if (file.write(content) != content.size())
  {
    setError(error, QStringLiteral("写入不完整：%1").arg(path));
    file.cancelWriting();
    return false;
  }
  if (!file.commit())
  {
    setError(error, QStringLiteral("提交失败：%1（%2）").arg(path, file.errorString()));
    return false;
  }
  return true;
}

bool LocalFs::remove(const QString& path, QString* error)
{
  const QString target = resolve(path);
  if (!QFileInfo::exists(target) || !QFile::remove(target))
  {
    setError(error, QStringLiteral("无法删除文件：%1").arg(path));
    return false;
  }
  if (error != nullptr)
  {
    error->clear();
  }
  return true;
}

bool LocalFs::makeDirectory(const QString& path, QString* error)
{
  const QString target = resolve(path);
  const QFileInfo info(target);
  if (info.isDir())
  {
    if (error != nullptr) error->clear();
    return true;
  }
  if (info.exists())
  {
    setError(error, QStringLiteral("同名文件已存在，无法创建目录：%1").arg(path));
    return false;
  }
  if (!QDir().mkpath(target))
  {
    setError(error, QStringLiteral("无法创建目录：%1").arg(path));
    return false;
  }
  if (error != nullptr) error->clear();
  return true;
}

bool LocalFs::renamePath(const QString& from, const QString& to, QString* error)
{
  const QString source = resolve(from);
  const QString target = resolve(to);
  const QFileInfo sourceInfo(source);
  if (!sourceInfo.exists())
  {
    setError(error, QStringLiteral("要重命名的路径不存在：%1").arg(from));
    return false;
  }
  if (QFileInfo::exists(target))
  {
    setError(error, QStringLiteral("重命名目标已存在：%1").arg(to));
    return false;
  }
  QDir().mkpath(QFileInfo(target).absolutePath());
  const bool ok = sourceInfo.isDir() ? QDir().rename(source, target)
                                     : QFile::rename(source, target);
  if (!ok)
  {
    setError(error, QStringLiteral("重命名失败：%1 → %2").arg(from, to));
    return false;
  }
  if (error != nullptr) error->clear();
  return true;
}

bool LocalFs::removeTree(const QString& path, QString* error)
{
  const QString target = resolve(path);
  const QFileInfo info(target);
  if (!info.exists())
  {
    setError(error, QStringLiteral("要删除的路径不存在：%1").arg(path));
    return false;
  }
  const bool ok = info.isDir() ? QDir(target).removeRecursively() : QFile::remove(target);
  if (!ok)
  {
    setError(error, QStringLiteral("删除失败：%1").arg(path));
    return false;
  }
  if (error != nullptr) error->clear();
  return true;
}

bool LocalFs::backupDirectory(const QString& directory, const QString& backupPath,
                              QString* error)
{
  // 工具原本调用外部 tar；这里改为把目录内容写成一个可移植的归档：
  // 采用"目录副本"而不是压缩包，避免引入 zlib 之外的新依赖，
  // 同时保证备份可用（可被直接读取，不需要解压工具）。
  const QDir source(resolve(directory));
  if (!source.exists())
  {
    setError(error, QStringLiteral("目录不存在：%1").arg(directory));
    return false;
  }

  const QString destination = resolve(backupPath);
  QDir().mkpath(QFileInfo(destination).absolutePath());
  QDir(destination).removeRecursively();
  if (!QDir().mkpath(destination))
  {
    setError(error, QStringLiteral("无法创建备份目录：%1").arg(backupPath));
    return false;
  }

  int copied = 0;
  QDirIterator it(source.absolutePath(), QDir::Files, QDirIterator::Subdirectories);
  while (it.hasNext())
  {
    const QString filePath = it.next();
    const QString relative = source.relativeFilePath(filePath);
    const QString target = QDir(destination).filePath(relative);
    QDir().mkpath(QFileInfo(target).absolutePath());
    if (QFile::copy(filePath, target))
    {
      ++copied;
    }
  }

  if (copied == 0)
  {
    setError(error, QStringLiteral("备份目录为空：%1").arg(directory));
    return false;
  }
  return true;
}

QByteArray LocalFs::sha256Of(const QByteArray& content)
{
  return QCryptographicHash::hash(content, QCryptographicHash::Sha256);
}

QByteArray LocalFs::sha256OfFile(const QString& path)
{
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly))
  {
    return {};
  }
  QCryptographicHash hash(QCryptographicHash::Sha256);
  if (!hash.addData(&file))
  {
    return {};
  }
  return hash.result();
}

std::unique_ptr<IRemoteFs> createFileSystem(const QString& root)
{
  return std::unique_ptr<IRemoteFs>(new LocalFs(root));
}

}  // namespace view
}  // namespace ant_ui

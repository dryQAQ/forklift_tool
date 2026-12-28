#include "ant_ui/perception/perception_config_bundle.h"

#include "ant_ui/storage/remote_fs.h"
#include "ant_ui/storage/zip_archive.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QSet>
#include <QUuid>

#include <algorithm>

namespace ant_ui
{
namespace perception
{

const char kPerceptionConfigBundleRuntimeFile[] = "runtime.yaml";

namespace
{

constexpr int kMaxTreeDepth = 64;
const QString kRuntimeFile = QStringLiteral("runtime.yaml");

bool fail(QString* error, const QString& text)
{
  if (error != nullptr)
  {
    *error = text;
  }
  return false;
}

QString joinPath(const QString& directory, const QString& name)
{
  if (directory.isEmpty())
  {
    return name;
  }
  if (directory.endsWith(QLatin1Char('/')))
  {
    return directory + name;
  }
  return directory + QLatin1Char('/') + name;
}

QString entryName(const QString& path)
{
  const QString cleaned = QDir::fromNativeSeparators(path);
  const int slash = cleaned.lastIndexOf(QLatin1Char('/'));
  return slash < 0 ? cleaned : cleaned.mid(slash + 1);
}

bool validChildName(const QString& name)
{
  return !name.isEmpty() && name != QLatin1String(".") && name != QLatin1String("..") &&
         !name.contains(QLatin1Char('/')) && !name.contains(QLatin1Char('\\'));
}

bool collectDirectory(view::IRemoteFs* fs, const QString& directory, const QString& relative,
                      QList<storage::ZipEntry>* files, QStringList* directories, int depth,
                      QString* error)
{
  if (depth > kMaxTreeDepth)
  {
    return fail(error, QStringLiteral("目录层级过深（超过 %1 层）：%2").arg(kMaxTreeDepth).arg(relative));
  }
  QList<view::FileEntry> entries;
  QString listError;
  if (!fs->listEntries(directory, &entries, &listError))
  {
    return fail(error, QStringLiteral("读取目录失败（%1）：%2")
                           .arg(relative.isEmpty() ? QStringLiteral("根目录") : relative,
                                listError.isEmpty() ? QStringLiteral("未知错误") : listError));
  }
  std::sort(entries.begin(), entries.end(),
            [](const view::FileEntry& left, const view::FileEntry& right) {
              return left.path < right.path;
            });
  for (const view::FileEntry& entry : entries)
  {
    const QString name = entryName(entry.path);
    if (!validChildName(name))
    {
      return fail(error, QStringLiteral("目录中存在非法名称：%1").arg(entry.path));
    }
    // Windows 的「复件」副本不是有效配置：导出时直接跳过（目录连同其下内容）。
    if (name.contains(QStringLiteral("复件")))
    {
      continue;
    }
    const QString relativeName = relative.isEmpty() ? name : joinPath(relative, name);
    const QString child = joinPath(directory, name);
    if (entry.isDirectory)
    {
      directories->append(relativeName);
      if (!collectDirectory(fs, child, relativeName, files, directories, depth + 1, error))
      {
        return false;
      }
      continue;
    }
    if (entry.size > storage::kZipMaxEntryBytes)
    {
      return fail(error, QStringLiteral("文件过大：%1（单文件上限 64 MiB）").arg(relativeName));
    }
    QString readError;
    const QByteArray data = fs->read(child, &readError);
    if (!readError.isEmpty())
    {
      return fail(error, QStringLiteral("读取文件失败：%1（%2）").arg(relativeName, readError));
    }
    storage::ZipEntry zipEntry;
    zipEntry.name = relativeName;
    zipEntry.data = data;
    files->append(zipEntry);
  }
  return true;
}

/**
 * @brief 找到要打包的 perception 配置目录。
 *
 * 导出时用户可能直接选 perception 目录，也可能选它的父目录（例如把 perception
 * 压缩包解压到的桌面或 workspace/config，父目录里往往还有其它无关文件）。直接
 * 选的目录没有根 runtime.yaml 时，只向下找一层：优先名为 perception 的子目录，
 * 其次接受唯一一个含 runtime.yaml 的子目录。同级无关内容不参与打包。
 * 找不到时原样返回，让 collectDirectory/normalizeBundleLayout 给出原来的错误。
 */
QString resolveBundleRoot(view::IRemoteFs* fs, const QString& root)
{
  QList<view::FileEntry> entries;
  QString listError;
  if (!fs->listEntries(root, &entries, &listError))
  {
    return root;
  }
  for (const view::FileEntry& entry : entries)
  {
    if (!entry.isDirectory && entryName(entry.path) == kRuntimeFile)
    {
      return root;
    }
  }

  QString namedChild;
  QStringList candidates;
  for (const view::FileEntry& entry : entries)
  {
    if (!entry.isDirectory)
    {
      continue;
    }
    const QString name = entryName(entry.path);
    if (!validChildName(name) || name.contains(QStringLiteral("复件")) ||
        name == QLatin1String("__MACOSX"))
    {
      continue;
    }
    const QString candidate = joinPath(root, name);
    QList<view::FileEntry> children;
    if (!fs->listEntries(candidate, &children, nullptr))
    {
      continue;
    }
    bool hasRuntime = false;
    for (const view::FileEntry& child : children)
    {
      if (!child.isDirectory && entryName(child.path) == kRuntimeFile)
      {
        hasRuntime = true;
        break;
      }
    }
    if (!hasRuntime)
    {
      continue;
    }
    if (name.compare(QStringLiteral("perception"), Qt::CaseInsensitive) == 0)
    {
      namedChild = candidate;
      break;
    }
    candidates.append(candidate);
  }
  if (!namedChild.isEmpty())
  {
    return namedChild;
  }
  if (candidates.size() == 1)
  {
    return candidates.first();
  }
  return root;
}

bool isIgnoredBundleEntry(const QString& name)
{
  if (name == QLatin1String("__MACOSX") || name.startsWith(QStringLiteral("__MACOSX/")))
  {
    return true;
  }
  // Windows 资源管理器“复制”出来的副本（如 calibration/sensors（复件）.yaml）不是
  // 有效配置：路径任意一段含「复件」就整条忽略（目录会连同其下文件一起跳过）。
  if (name.contains(QStringLiteral("复件")))
  {
    return true;
  }
  return entryName(name) == QLatin1String(".DS_Store") ||
         entryName(name) == QLatin1String("Thumbs.db");
}

/**
 * @brief 丢弃平台噪声条目；接受所有条目都位于单一 perception/ 目录下的 zip。
 *
 * 归一化后不保留原来的条目对象（file data 复用 QByteArray 隐式共享，无拷贝）。
 */
bool normalizeBundleLayout(QList<storage::ZipEntry>* files, QStringList* directories,
                           QString* error)
{
  QList<storage::ZipEntry> filteredFiles;
  for (const storage::ZipEntry& entry : *files)
  {
    if (!isIgnoredBundleEntry(entry.name))
    {
      filteredFiles.append(entry);
    }
  }
  QStringList filteredDirectories;
  for (const QString& directory : *directories)
  {
    if (!isIgnoredBundleEntry(directory))
    {
      filteredDirectories.append(directory);
    }
  }
  if (filteredFiles.isEmpty())
  {
    return fail(error, QStringLiteral("配置包里没有可导入的配置文件"));
  }

  const QString wrapper = QStringLiteral("perception/");
  bool allPrefixed = true;
  for (const storage::ZipEntry& entry : filteredFiles)
  {
    if (!entry.name.startsWith(wrapper))
    {
      allPrefixed = false;
      break;
    }
  }
  if (allPrefixed)
  {
    for (const QString& directory : filteredDirectories)
    {
      if (directory != QStringLiteral("perception") && !directory.startsWith(wrapper))
      {
        allPrefixed = false;
        break;
      }
    }
  }
  if (allPrefixed)
  {
    QList<storage::ZipEntry> strippedFiles;
    for (storage::ZipEntry entry : filteredFiles)
    {
      entry.name = entry.name.mid(wrapper.size());
      if (entry.name.isEmpty() || entry.name.startsWith(QLatin1Char('/')))
      {
        return fail(error, QStringLiteral("配置包中的 perception/ 目录内容无效"));
      }
      strippedFiles.append(entry);
    }
    QStringList strippedDirectories;
    for (const QString& directory : filteredDirectories)
    {
      if (directory == QStringLiteral("perception"))
      {
        continue;
      }
      strippedDirectories.append(directory.mid(wrapper.size()));
    }
    filteredFiles = strippedFiles;
    filteredDirectories = strippedDirectories;
  }

  QSet<QString> names;
  bool hasRuntime = false;
  for (const storage::ZipEntry& entry : filteredFiles)
  {
    QString entryError;
    if (!storage::isValidZipEntryName(entry.name, &entryError))
    {
      return fail(error, QStringLiteral("配置包路径无效：%1").arg(entryError));
    }
    if (names.contains(entry.name))
    {
      return fail(error, QStringLiteral("配置包条目重复：%1").arg(entry.name));
    }
    names.insert(entry.name);
    if (entry.name == kRuntimeFile)
    {
      hasRuntime = true;
    }
  }
  for (const QString& directory : filteredDirectories)
  {
    QString directoryError;
    if (!storage::isValidZipEntryName(directory, &directoryError))
    {
      return fail(error, QStringLiteral("配置包路径无效：%1").arg(directoryError));
    }
    if (names.contains(directory))
    {
      return fail(error, QStringLiteral("配置包条目重复：%1").arg(directory));
    }
    names.insert(directory);
  }
  if (!hasRuntime)
  {
    return fail(error, QStringLiteral("配置包缺少根目录的 runtime.yaml：%1").arg(kRuntimeFile));
  }
  *files = filteredFiles;
  *directories = filteredDirectories;
  return true;
}

QString siblingPath(const QString& root, const QString& prefix, const QString& token)
{
  const int slash = root.lastIndexOf(QLatin1Char('/'));
  const QString parent = slash < 0 ? QString() : root.left(slash);
  const QString name = QStringLiteral("%1%2").arg(prefix, token);
  return parent.isEmpty() ? name : joinPath(parent, name);
}

}  // namespace

QString resolvePerceptionConfigDirectory(view::IRemoteFs* fs, const QString& directory)
{
  if (fs == nullptr)
  {
    return {};
  }
  const QString root = QDir::cleanPath(QDir::fromNativeSeparators(directory.trimmed()));
  if (root.isEmpty())
  {
    return {};
  }
  return resolveBundleRoot(fs, root);
}

bool exportPerceptionConfigDirectory(view::IRemoteFs* fs, const QString& directory,
                                     QByteArray* archive, QString* error)
{
  if (archive == nullptr)
  {
    return fail(error, QStringLiteral("内部错误：压缩包输出为空"));
  }
  archive->clear();
  if (fs == nullptr)
  {
    return fail(error, QStringLiteral("文件系统不可用，无法导出感知配置目录"));
  }
  const QString root = QDir::cleanPath(QDir::fromNativeSeparators(directory.trimmed()));
  if (root.isEmpty() || root == QLatin1String("."))
  {
    return fail(error, QStringLiteral("感知配置目录为空"));
  }

  // 支持直接选 perception 目录，也支持选包含 perception/ 的父目录（如解压
  // 压缩包后的桌面或 workspace/config）；后者只打包其中整个 perception 目录，
  // 同级无关文件和目录不会进入配置包。
  const QString bundleRoot = resolveBundleRoot(fs, root);

  QList<storage::ZipEntry> files;
  QStringList directories;
  if (!collectDirectory(fs, bundleRoot, QString(), &files, &directories, 0, error))
  {
    return false;
  }
  // 目录读取和 zip 导入使用同一套结构/安全校验；这里也统一忽略平台噪声
  // 文件，并接受只位于 perception/ 子目录下的整目录布局。
  if (!normalizeBundleLayout(&files, &directories, error))
  {
    return false;
  }
  // 导出的 zip 统一以 perception/ 为顶层目录：解压出来就是一个 perception
  // 配置文件夹，而不是把 runtime.yaml 等直接散在压缩包根下。zip 文件名由
  // 用户在保存对话框中自命名；导入时 normalizeBundleLayout 会剥掉这层目录，
  // 因此新导出的包和旧的平铺包都能导入。
  const QString wrapper = QStringLiteral("perception");
  const QString prefix = wrapper + QLatin1Char('/');
  for (storage::ZipEntry& entry : files)
  {
    entry.name = prefix + entry.name;
  }
  QStringList wrappedDirectories;
  wrappedDirectories.append(wrapper);
  for (const QString& directory : directories)
  {
    wrappedDirectories.append(prefix + directory);
  }
  return storage::writeZipArchiveTree(files, wrappedDirectories, archive, error);
}

bool importPerceptionConfigDirectory(view::IRemoteFs* fs, const QString& directory,
                                     const QByteArray& archive, QString* error)
{
  if (fs == nullptr)
  {
    return fail(error, QStringLiteral("文件系统不可用，无法导入感知配置"));
  }
  const QString root = QDir::cleanPath(QDir::fromNativeSeparators(directory.trimmed()));
  if (root.isEmpty() || root == QLatin1String(".") || root == QLatin1String("/") ||
      root == QLatin1String("..") || root.startsWith(QStringLiteral("../")))
  {
    return fail(error, QStringLiteral("感知配置目录无效"));
  }

  QList<storage::ZipEntry> files;
  QStringList directories;
  if (!storage::readZipArchiveTree(archive, &files, &directories, error))
  {
    return false;
  }
  if (!normalizeBundleLayout(&files, &directories, error))
  {
    return false;
  }

  int rootEntryExists = 0;
  view::FileEntry rootInfo;
  if (fs->stat(root, &rootInfo))
  {
    if (!rootInfo.isDirectory)
    {
      return fail(error, QStringLiteral("导入目标同名路径不是目录：%1").arg(root));
    }
    rootEntryExists = 1;
  }

  const QString token = QUuid::createUuid().toString(QUuid::WithoutBraces);
  const QString staging = siblingPath(root, QStringLiteral(".perception-import-"), token);
  const QString backup = siblingPath(root, QStringLiteral(".perception-backup-"), token);

  QString stageError;
  if (!fs->makeDirectory(staging, &stageError))
  {
    return fail(error, QStringLiteral("无法创建感知配置导入暂存目录：%1").arg(stageError));
  }

  auto discardStaging = [fs, &staging]() { fs->removeTree(staging, nullptr); };

  QStringList orderedDirectories = directories;
  std::sort(orderedDirectories.begin(), orderedDirectories.end(),
            [](const QString& left, const QString& right) {
              return left.count(QLatin1Char('/')) < right.count(QLatin1Char('/'));
            });
  for (const QString& relative : orderedDirectories)
  {
    QString directoryError;
    if (!fs->makeDirectory(joinPath(staging, relative), &directoryError))
    {
      discardStaging();
      return fail(error, QStringLiteral("创建导入目录失败：%1（%2）")
                             .arg(relative, directoryError));
    }
  }
  for (const storage::ZipEntry& file : files)
  {
    QString writeError;
    if (!fs->writeAtomically(joinPath(staging, file.name), file.data, QByteArray(), &writeError))
    {
      discardStaging();
      return fail(error, QStringLiteral("写入导入文件失败：%1（%2）")
                             .arg(file.name, writeError.isEmpty() ? QStringLiteral("未知错误")
                                                                  : writeError));
    }
  }

  if (rootEntryExists != 0)
  {
    QString renameError;
    if (!fs->renamePath(root, backup, &renameError))
    {
      discardStaging();
      return fail(error, QStringLiteral("无法为旧感知配置目录建立备份：%1").arg(renameError));
    }
    QString replaceError;
    if (!fs->renamePath(staging, root, &replaceError))
    {
      QString rollbackError;
      const bool rolledBack = fs->renamePath(backup, root, &rollbackError);
      discardStaging();
      if (!rolledBack)
      {
        return fail(error, QStringLiteral("替换感知配置目录失败：%1；回滚也失败（%2），旧目录备份保留在 %3")
                               .arg(replaceError, rollbackError, backup));
      }
      return fail(error, QStringLiteral("替换感知配置目录失败：%1（旧目录已恢复）")
                             .arg(replaceError));
    }
    QString cleanupError;
    if (!fs->removeTree(backup, &cleanupError))
    {
      // 导入已经完成，不能因为备份清理失败把本次成功报成失败。保留备份路径提醒用户。
      if (error != nullptr)
      {
        *error = QStringLiteral("已导入，但旧目录备份清理失败（%1），备份保留在 %2")
                     .arg(cleanupError, backup);
      }
      return true;
    }
  }
  else
  {
    QString replaceError;
    if (!fs->renamePath(staging, root, &replaceError))
    {
      discardStaging();
      return fail(error, QStringLiteral("无法把导入目录换入目标位置：%1").arg(replaceError));
    }
  }
  if (error != nullptr)
  {
    error->clear();
  }
  return true;
}

bool extractPerceptionConfigDirectoryInPlace(const QString& directory, const QByteArray& archive,
                                              QString* error)
{
  const QString root = QDir::cleanPath(QDir::fromNativeSeparators(directory.trimmed()));
  if (root.isEmpty() || root == QLatin1String(".") || root == QLatin1String("/") ||
      root == QLatin1String("..") || root.startsWith(QStringLiteral("../")))
  {
    return fail(error, QStringLiteral("感知配置目录无效"));
  }

  QList<storage::ZipEntry> files;
  QStringList directories;
  if (!storage::readZipArchiveTree(archive, &files, &directories, error))
  {
    return false;
  }
  if (!normalizeBundleLayout(&files, &directories, error))
  {
    return false;
  }

  const QFileInfo rootInfo(root);
  if (rootInfo.exists() && !rootInfo.isDir())
  {
    return fail(error, QStringLiteral("导入目标同名路径不是目录：%1").arg(root));
  }
  if (!QDir().mkpath(root))
  {
    return fail(error, QStringLiteral("无法创建感知配置目录：%1")
                           .arg(QDir::toNativeSeparators(root)));
  }

  const QDir rootDir(root);
  QSet<QString> wantedFiles;
  QSet<QString> wantedDirs;
  auto addParentDirs = [&wantedDirs](const QString& name) {
    for (int slash = name.indexOf(QLatin1Char('/')); slash > 0;
         slash = name.indexOf(QLatin1Char('/'), slash + 1))
    {
      wantedDirs.insert(name.left(slash));
    }
  };
  for (const QString& directoryName : directories)
  {
    if (!directoryName.isEmpty())
    {
      wantedDirs.insert(directoryName);
      addParentDirs(directoryName);
    }
  }
  for (const storage::ZipEntry& file : files)
  {
    wantedFiles.insert(file.name);
    addParentDirs(file.name);
  }

  // 收集旧目录里不在新配置包中的条目：文件直接删除，目录由深到浅移除。
  // 注意不能用重命名整个旧目录的交换方式：Windows 下目录被占用时 rename 会失败。
  QStringList staleFiles;
  QStringList staleDirectories;
  QDirIterator iterator(root, QDir::AllEntries | QDir::Hidden | QDir::System |
                                  QDir::NoDotAndDotDot,
                        QDirIterator::Subdirectories);
  while (iterator.hasNext())
  {
    iterator.next();
    const QFileInfo info = iterator.fileInfo();
    const QString relative = rootDir.relativeFilePath(iterator.filePath());
    if (info.isDir() && !info.isSymLink())
    {
      if (!wantedDirs.contains(relative))
      {
        staleDirectories.append(iterator.filePath());
      }
    }
    else if (!wantedFiles.contains(relative))
    {
      staleFiles.append(iterator.filePath());
    }
  }
  for (const QString& path : staleFiles)
  {
    if (!QFile::remove(path))
    {
      return fail(error, QStringLiteral("无法删除旧感知配置文件：%1")
                             .arg(QDir::toNativeSeparators(path)));
    }
  }
  std::sort(staleDirectories.begin(), staleDirectories.end(),
            [](const QString& left, const QString& right) { return left.size() > right.size(); });
  for (const QString& path : staleDirectories)
  {
    if (QFileInfo::exists(path) && !QDir(path).removeRecursively())
    {
      return fail(error, QStringLiteral("无法删除旧感知配置目录：%1")
                             .arg(QDir::toNativeSeparators(path)));
    }
  }

  QStringList orderedDirectories = wantedDirs.values();
  std::sort(orderedDirectories.begin(), orderedDirectories.end(),
            [](const QString& left, const QString& right) {
              return left.count(QLatin1Char('/')) < right.count(QLatin1Char('/'));
            });
  for (const QString& relative : orderedDirectories)
  {
    if (!QDir().mkpath(rootDir.filePath(relative)))
    {
      return fail(error, QStringLiteral("创建导入目录失败：%1").arg(relative));
    }
  }
  for (const storage::ZipEntry& file : files)
  {
    const QString path = rootDir.filePath(file.name);
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile output(path);
    if (!output.open(QIODevice::WriteOnly) ||
        output.write(file.data) != file.data.size() || !output.commit())
    {
      output.cancelWriting();
      return fail(error, QStringLiteral("写入导入文件失败：%1（%2）")
                             .arg(file.name, output.errorString()));
    }
  }
  if (error != nullptr)
  {
    error->clear();
  }
  return true;
}

bool importPerceptionConfigDirectoryFromFolder(view::IRemoteFs* sourceFs,
                                               const QString& sourceDirectory,
                                               view::IRemoteFs* targetFs,
                                               const QString& targetDirectory,
                                               QString* error)
{
  if (sourceFs == nullptr)
  {
    return fail(error, QStringLiteral("文件系统不可用，无法读取感知配置文件夹"));
  }
  // 先把源文件夹完整打包到内存，再做替换：即使来源与目标为同一目录，也不会
  // 在读取过程中被移到备份或清空。
  QByteArray archive;
  if (!exportPerceptionConfigDirectory(sourceFs, sourceDirectory, &archive, error))
  {
    return false;
  }
  return importPerceptionConfigDirectory(targetFs, targetDirectory, archive, error);
}

}  // namespace perception
}  // namespace ant_ui

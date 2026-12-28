#include "ant_ui/perception/perception_config_bundle.h"
#include "ant_ui/storage/remote_fs.h"
#include "ant_ui/storage/zip_archive.h"
#include "ant_ui/tool/vehicle_perception_config_io.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtGui/private/qzipreader_p.h>

#include <cstdio>

using namespace ant_ui;
using namespace ant_ui::perception;

namespace
{

int failures = 0;

void check(bool condition, const char* text)
{
  if (condition)
  {
    std::printf("ok: %s\n", text);
  }
  else
  {
    ++failures;
    std::fprintf(stderr, "FAIL: %s\n", text);
  }
}

bool writeFile(const QString& path, const QByteArray& data)
{
  QDir().mkpath(QFileInfo(path).absolutePath());
  QFile file(path);
  return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

QByteArray readFile(const QString& path)
{
  QFile file(path);
  return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

bool hasBundleTempEntry(const QStringList& names)
{
  for (const QString& name : names)
  {
    if (name.startsWith(QStringLiteral(".perception-import-")) ||
        name.startsWith(QStringLiteral(".perception-backup-")))
    {
      return true;
    }
  }
  return false;
}

QStringList zipFileNames(const QByteArray& archive)
{
  QList<storage::ZipEntry> files;
  QStringList directories;
  QString error;
  if (!storage::readZipArchiveTree(archive, &files, &directories, &error))
  {
    return {};
  }
  QStringList names;
  for (const storage::ZipEntry& file : files)
  {
    names.append(file.name);
  }
  return names;
}

class FailOnReplaceFs : public view::LocalFs
{
public:
  int renameCalls{0};
  bool renamePath(const QString& from, const QString& to, QString* error) override
  {
    ++renameCalls;
    if (renameCalls == 2)
    {
      if (error != nullptr) *error = QStringLiteral("injected replace failure");
      return false;
    }
    return LocalFs::renamePath(from, to, error);
  }
};

}  // namespace

int main(int argc, char** argv)
{
  QCoreApplication application(argc, argv);
  check(tool::defaultVehiclePerceptionConfigDirectory() ==
            QStringLiteral("~/work/workspace/config/perception"),
        "default vehicle perception config directory is ~/work/workspace/config/perception");
  check(tool::defaultVehiclePerceptionRequestDirectory() ==
            QStringLiteral("workspace/config/perception"),
        "default vehicle request directory is fs_root relative");
  check(tool::defaultVehiclePerceptionConfigPath() ==
            QStringLiteral("~/work/workspace/config/perception/runtime.yaml"),
        "default vehicle runtime.yaml directory follows the workspace config directory");
  check(tool::defaultVehiclePerceptionRequestPath() ==
            QStringLiteral("workspace/config/perception/runtime.yaml"),
        "default vehicle runtime.yaml request path follows the workspace config directory");
  check(QDir(tool::defaultLocalPerceptionConfigDirectory()).isAbsolute() &&
            tool::defaultLocalPerceptionConfigDirectory().endsWith(
                QStringLiteral("/work/workspace/config/perception")),
        "default local directory is under the user's home");
  const tool::VehiclePerceptionConfigPlan fallbackPlan =
      tool::planVehiclePerceptionConfig(QString(), QString(), true, true);
  check(fallbackPlan.requestPath == QStringLiteral("workspace/config/perception/runtime.yaml") &&
            fallbackPlan.displayPath ==
                QStringLiteral("~/work/workspace/config/perception/runtime.yaml"),
        "unreported vehicle config falls back to the workspace perception directory");
  QTemporaryDir temporary(QDir::current().filePath(QStringLiteral("perception-bundle-XXXXXX")));
  check(temporary.isValid(), "temporary directory available");
  if (!temporary.isValid())
  {
    return 1;
  }

  const QString configRoot = QDir(temporary.path()).filePath(QStringLiteral("config/perception"));
  const QByteArray runtimeText = "runtime: v1\n";
  check(writeFile(QDir(configRoot).filePath(QStringLiteral("runtime.yaml")), runtimeText),
        "write runtime.yaml");
  check(writeFile(QDir(configRoot).filePath(QStringLiteral("profile_index.yaml")),
                  QByteArray("profiles: []\n")),
        "write profile_index.yaml");
  check(writeFile(QDir(configRoot).filePath(QStringLiteral("profiles/demo/config.yaml")),
                  QByteArray("name: demo\n")),
        "write nested profile");
  check(writeFile(QDir(configRoot).filePath(QStringLiteral("templates/t1/template.yaml")),
                  QByteArray("name: t1\n")),
        "write nested template");
  check(QDir().mkpath(QDir(configRoot).filePath(QStringLiteral("calibration/empty/deeper"))),
        "create empty nested directories");

  view::LocalFs fs;
  QByteArray archive;
  QString error;
  check(exportPerceptionConfigDirectory(&fs, configRoot, &archive, &error),
        "export full perception config directory");
  check(!archive.isEmpty(), "export produces non-empty zip");
  const QStringList exported = zipFileNames(archive);
  check(exported.contains(QStringLiteral("perception/runtime.yaml")) &&
            exported.contains(QStringLiteral("perception/profiles/demo/config.yaml")) &&
            exported.contains(QStringLiteral("perception/templates/t1/template.yaml")),
        "export keeps nested relative paths under the top-level perception/ folder");
  bool allFilesUnderPerception = !exported.isEmpty();
  for (const QString& name : exported)
  {
    allFilesUnderPerception =
        allFilesUnderPerception && name.startsWith(QStringLiteral("perception/"));
  }
  check(allFilesUnderPerception && !exported.contains(QStringLiteral("runtime.yaml")),
        "export puts every file under perception/ (zip itself keeps the user-chosen name)");

  QList<storage::ZipEntry> parsed;
  QStringList parsedDirectories;
  check(storage::readZipArchiveTree(archive, &parsed, &parsedDirectories, &error),
        "exported archive can be read back");
  check(parsedDirectories.contains(QStringLiteral("perception/calibration/empty/deeper")) ||
            parsedDirectories.contains(QStringLiteral("perception/calibration/empty")),
        "export includes explicit directory entries for empty directories");
  check(parsedDirectories.contains(QStringLiteral("perception")),
        "export includes the explicit perception/ directory entry");

  QBuffer zipBuffer(&archive);
  check(zipBuffer.open(QIODevice::ReadOnly), "open exported zip for permission checks");
  QZipReader zipReader(&zipBuffer);
  const QFile::Permissions filePermissions =
      QFile::ReadOwner | QFile::WriteOwner | QFile::ReadUser | QFile::WriteUser |
      QFile::ReadGroup | QFile::ReadOther;
  const QFile::Permissions directoryPermissions =
      filePermissions | QFile::ExeOwner | QFile::ExeUser | QFile::ExeGroup | QFile::ExeOther;
  const auto entriesWithPermissions = zipReader.fileInfoList();
  check(entriesWithPermissions.size() == parsed.size() + parsedDirectories.size(),
        "read permissions for all zip entries");
  for (const auto& entry : entriesWithPermissions)
  {
    check(entry.permissions == (entry.isDir ? directoryPermissions : filePermissions),
          "zip directories are 0755 and files are 0644");
  }

  // 用户选的也可以是包含 perception/ 的父目录（例如解压 zip 的桌面或
  // workspace/config）：应只打包其中整个 perception 目录，不带同级无关内容。
  {
    QTemporaryDir parentHolder(QDir::current().filePath(QStringLiteral("perception-parent-XXXXXX")));
    check(parentHolder.isValid(), "parent folder export temp directory available");
    const QString parentRoot = QDir(parentHolder.path()).filePath(QStringLiteral("Desktop"));
    const QString nestedRoot = QDir(parentRoot).filePath(QStringLiteral("perception"));
    check(writeFile(QDir(parentRoot).filePath(QStringLiteral("unrelated.txt")),
                    QByteArray("not a config\n")) &&
              writeFile(QDir(parentRoot).filePath(QStringLiteral("other/keep.yaml")),
                        QByteArray("other\n")) &&
              writeFile(QDir(nestedRoot).filePath(QStringLiteral("runtime.yaml")),
                        QByteArray("runtime: parent\n")) &&
              writeFile(QDir(nestedRoot).filePath(QStringLiteral("profiles/p1/config.yaml")),
                        QByteArray("name: p1\n")) &&
              QDir().mkpath(QDir(nestedRoot).filePath(QStringLiteral("templates/empty/nested"))),
          "seed a perception subfolder alongside unrelated parent entries");

    QByteArray parentArchive;
    error.clear();
    check(exportPerceptionConfigDirectory(&fs, parentRoot, &parentArchive, &error),
          "export accepts a parent folder containing perception/");
    const QStringList parentNames = zipFileNames(parentArchive);
    check(parentNames.contains(QStringLiteral("perception/runtime.yaml")) &&
              parentNames.contains(QStringLiteral("perception/profiles/p1/config.yaml")) &&
              !parentNames.contains(QStringLiteral("unrelated.txt")) &&
              !parentNames.contains(QStringLiteral("other/keep.yaml")),
          "export from parent packages only the complete perception folder");
    QList<storage::ZipEntry> parentFiles;
    QStringList parentDirectories;
    check(storage::readZipArchiveTree(parentArchive, &parentFiles, &parentDirectories, &error) &&
              parentDirectories.contains(QStringLiteral("perception/templates/empty/nested")),
          "export from parent preserves nested empty directories");

    QTemporaryDir parentImportTarget(QDir::current().filePath(
        QStringLiteral("perception-parent-import-XXXXXX")));
    check(parentImportTarget.isValid(), "parent folder import target available");
    const QString importedRoot =
        QDir(parentImportTarget.path()).filePath(QStringLiteral("perception"));
    error.clear();
    check(importPerceptionConfigDirectoryFromFolder(&fs, parentRoot, &fs, importedRoot, &error),
          "folder import accepts a parent folder with unrelated siblings");
    check(readFile(QDir(importedRoot).filePath(QStringLiteral("runtime.yaml"))) ==
                  QByteArray("runtime: parent\n") &&
              readFile(QDir(importedRoot).filePath(QStringLiteral("profiles/p1/config.yaml"))) ==
                  QByteArray("name: p1\n"),
          "parent folder import copies the whole perception directory");
    check(!QFileInfo::exists(QDir(importedRoot).filePath(QStringLiteral("unrelated.txt"))) &&
              !QFileInfo::exists(QDir(importedRoot).filePath(QStringLiteral("other"))),
          "parent folder import skips unrelated siblings");

    // 没有名为 perception 的子目录时，唯一一个含 runtime.yaml 的子目录也可识别。
    QTemporaryDir uniqueHolder(QDir::current().filePath(QStringLiteral("perception-unique-XXXXXX")));
    const QString uniqueParent = QDir(uniqueHolder.path()).filePath(QStringLiteral("bundle"));
    check(uniqueHolder.isValid() &&
              writeFile(QDir(uniqueParent).filePath(QStringLiteral("perception (1)/runtime.yaml")),
                        QByteArray("runtime: unique\n")) &&
              writeFile(QDir(uniqueParent).filePath(QStringLiteral("readme.txt")),
                        QByteArray("readme\n")),
          "seed externally renamed perception folder");
    QByteArray uniqueArchive;
    error.clear();
    check(exportPerceptionConfigDirectory(&fs, uniqueParent, &uniqueArchive, &error) &&
              zipFileNames(uniqueArchive).contains(QStringLiteral("perception/runtime.yaml")),
          "export accepts the single child folder that contains runtime.yaml");
  }

  // 模拟用户改过文件、又多了旧文件：导入整个目录后应完全等于 zip 内容。
  check(writeFile(QDir(configRoot).filePath(QStringLiteral("extra-old.yaml")), QByteArray("old")),
        "write stale file");
  check(writeFile(QDir(configRoot).filePath(QStringLiteral("runtime.yaml")), QByteArray("broken")),
        "modify runtime before import");
  error.clear();
  check(importPerceptionConfigDirectory(&fs, configRoot, archive, &error),
        "import replaces the whole directory");
  check(readFile(QDir(configRoot).filePath(QStringLiteral("runtime.yaml"))) == runtimeText,
        "import restores runtime content");
  check(!QFileInfo::exists(QDir(configRoot).filePath(QStringLiteral("extra-old.yaml"))),
        "import removes files not present in the zip");
  check(QDir(QDir(configRoot).filePath(QStringLiteral("calibration/empty/deeper"))).exists(),
        "import restores empty directories");

  const QStringList leftovers = QDir(QDir(temporary.path()).filePath(QStringLiteral("config")))
                                    .entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
  check(!hasBundleTempEntry(leftovers),
        "no staging or backup directories remain after successful import");

  // 本机 ZIP 导入使用的原地解压：不重命名旧目录，直接覆盖同名文件、清掉旧条目。
  {
    QTemporaryDir inPlaceHolder(
        QDir::current().filePath(QStringLiteral("perception-inplace-XXXXXX")));
    const QString inPlaceRoot = QDir(inPlaceHolder.path()).filePath(QStringLiteral("perception"));
    check(inPlaceHolder.isValid() &&
              writeFile(QDir(inPlaceRoot).filePath(QStringLiteral("runtime.yaml")),
                        QByteArray("broken\n")) &&
              writeFile(QDir(inPlaceRoot).filePath(QStringLiteral("stale.yaml")),
                        QByteArray("old\n")) &&
              QDir().mkpath(QDir(inPlaceRoot).filePath(QStringLiteral("stale-dir/nested"))) &&
              writeFile(QDir(inPlaceRoot).filePath(QStringLiteral("stale-dir/nested/old.yaml")),
                        QByteArray("old\n")),
          "seed existing sibling perception directory with stale entries");
    error.clear();
    check(extractPerceptionConfigDirectoryInPlace(inPlaceRoot, archive, &error),
          "in-place extraction writes into the existing sibling perception directory");
    check(readFile(QDir(inPlaceRoot).filePath(QStringLiteral("runtime.yaml"))) == runtimeText &&
              readFile(QDir(inPlaceRoot).filePath(
                           QStringLiteral("profiles/demo/config.yaml"))) == QByteArray("name: demo\n") &&
              !QFileInfo::exists(QDir(inPlaceRoot).filePath(QStringLiteral("stale.yaml"))) &&
              !QFileInfo::exists(QDir(inPlaceRoot).filePath(QStringLiteral("stale-dir"))) &&
              QDir(QDir(inPlaceRoot).filePath(QStringLiteral("calibration/empty/deeper"))).exists(),
          "in-place extraction replaces files, removes stale entries and keeps empty directories");
  }

  // 可选外层 perception/ 目录的 zip 也接受。
  QList<storage::ZipEntry> wrappedFiles;
  wrappedFiles.append(storage::ZipEntry{QStringLiteral("perception/runtime.yaml"), QByteArray("wrapped\n")});
  wrappedFiles.append(storage::ZipEntry{QStringLiteral("perception/profiles/a/c.yaml"), QByteArray("c")});
  QByteArray wrappedArchive;
  check(storage::writeZipArchiveTree(wrappedFiles, QStringList() << QStringLiteral("perception"), &wrappedArchive,
                                     &error),
        "build wrapped zip");
  QTemporaryDir wrappedTarget(QDir::current().filePath(QStringLiteral("perception-bundle-wrapped-XXXXXX")));
  const QString wrappedRoot = QDir(wrappedTarget.path()).filePath(QStringLiteral("perception"));
  check(importPerceptionConfigDirectory(&fs, wrappedRoot, wrappedArchive, &error),
        "import accepts a single top-level perception/ folder");
  check(readFile(QDir(wrappedRoot).filePath(QStringLiteral("runtime.yaml"))) == QByteArray("wrapped\n"),
        "wrapped import strips the top-level folder");

  // 导入来源也可以是文件夹：读取源文件夹全部内容，再整目录替换目标。
  {
    QTemporaryDir folderSource(QDir::current().filePath(QStringLiteral("perception-folder-source-XXXXXX")));
    QTemporaryDir folderTarget(QDir::current().filePath(QStringLiteral("perception-folder-target-XXXXXX")));
    check(folderSource.isValid() && folderTarget.isValid(), "folder import temp directories available");
    const QString sourceRoot = QDir(folderSource.path()).filePath(QStringLiteral("perception"));
    const QString targetRoot = QDir(folderTarget.path()).filePath(QStringLiteral("perception"));
    check(writeFile(QDir(sourceRoot).filePath(QStringLiteral("runtime.yaml")),
                    QByteArray("runtime: folder\n")) &&
              writeFile(QDir(sourceRoot).filePath(QStringLiteral("profiles/folder/config.yaml")),
                        QByteArray("name: folder\n")) &&
              QDir().mkpath(QDir(sourceRoot).filePath(QStringLiteral("calibration/empty/deeper"))) &&
              writeFile(QDir(sourceRoot).filePath(QStringLiteral(".DS_Store")), QByteArray("noise")),
          "seed source folder for folder import");
    check(writeFile(QDir(targetRoot).filePath(QStringLiteral("runtime.yaml")), QByteArray("old\n")) &&
              writeFile(QDir(targetRoot).filePath(QStringLiteral("stale.yaml")), QByteArray("old")),
          "seed target folder before folder import");

    error.clear();
    check(importPerceptionConfigDirectoryFromFolder(&fs, sourceRoot, &fs, targetRoot, &error),
          "import replaces the whole directory from a folder");
    check(readFile(QDir(targetRoot).filePath(QStringLiteral("runtime.yaml"))) ==
              QByteArray("runtime: folder\n") &&
              readFile(QDir(targetRoot).filePath(QStringLiteral("profiles/folder/config.yaml"))) ==
                  QByteArray("name: folder\n"),
          "folder import copies the complete folder tree");
    check(!QFileInfo::exists(QDir(targetRoot).filePath(QStringLiteral("stale.yaml"))),
          "folder import removes files that the source folder does not contain");
    check(QDir(QDir(targetRoot).filePath(QStringLiteral("calibration/empty/deeper"))).exists(),
          "folder import preserves empty directories");
    check(!QFileInfo::exists(QDir(targetRoot).filePath(QStringLiteral(".DS_Store"))),
          "folder import skips platform noise entries");
    const QStringList folderLeftovers =
        QDir(folderTarget.path())
            .entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
    check(!hasBundleTempEntry(folderLeftovers),
          "folder import leaves no staging or backup directories");
  }

  // 与 zip 导入一致：选择只包含 perception/ 的父文件夹也能导入。
  {
    QTemporaryDir wrapperSource(QDir::current().filePath(QStringLiteral("perception-folder-wrapper-XXXXXX")));
    QTemporaryDir wrapperTarget(QDir::current().filePath(QStringLiteral("perception-folder-wrapper-target-XXXXXX")));
    check(wrapperSource.isValid() && wrapperTarget.isValid(),
          "wrapped folder import temp directories available");
    const QString wrappedSourceRoot = QDir(wrapperSource.path()).filePath(QStringLiteral("perception"));
    const QString wrappedTargetRoot = QDir(wrapperTarget.path()).filePath(QStringLiteral("perception"));
    check(writeFile(QDir(wrappedSourceRoot).filePath(QStringLiteral("runtime.yaml")),
                    QByteArray("runtime: folder-wrapper\n")),
          "seed perception/ child folder for wrapped folder import");
    error.clear();
    check(importPerceptionConfigDirectoryFromFolder(&fs, wrapperSource.path(), &fs,
                                                    wrappedTargetRoot, &error),
          "folder import accepts a parent folder containing only perception/");
    check(readFile(QDir(wrappedTargetRoot).filePath(QStringLiteral("runtime.yaml"))) ==
              QByteArray("runtime: folder-wrapper\n") &&
              !QFileInfo::exists(QDir(wrappedTargetRoot).filePath(QStringLiteral("perception"))),
          "wrapped folder import strips the top-level perception folder");
  }

  // 源文件夹与目标相同：先读完全部文件再替换，仍能成功且不留下暂存/备份。
  {
    QTemporaryDir sameFolder(QDir::current().filePath(QStringLiteral("perception-folder-same-XXXXXX")));
    check(sameFolder.isValid(), "same source/target folder temp directory available");
    const QString sameRoot = QDir(sameFolder.path()).filePath(QStringLiteral("perception"));
    check(writeFile(QDir(sameRoot).filePath(QStringLiteral("runtime.yaml")),
                    QByteArray("runtime: same\n")) &&
              writeFile(QDir(sameRoot).filePath(QStringLiteral("profiles/same/config.yaml")),
                        QByteArray("same\n")),
          "seed folder used as both source and target");
    error.clear();
    check(importPerceptionConfigDirectoryFromFolder(&fs, sameRoot, &fs, sameRoot, &error),
          "folder import supports source and target being the same directory");
    check(readFile(QDir(sameRoot).filePath(QStringLiteral("runtime.yaml"))) ==
                  QByteArray("runtime: same\n") &&
              readFile(QDir(sameRoot).filePath(QStringLiteral("profiles/same/config.yaml"))) ==
                  QByteArray("same\n"),
          "same-folder import keeps the complete configuration");
    const QStringList sameLeftovers =
        QDir(sameFolder.path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
    check(!hasBundleTempEntry(sameLeftovers) &&
              sameLeftovers.contains(QStringLiteral("perception")),
          "same-folder import leaves only the replaced directory");
  }

  // 无效的源文件夹（无 runtime.yaml / 不存在）不改动目标。
  {
    QTemporaryDir invalidFolder(QDir::current().filePath(QStringLiteral("perception-folder-invalid-XXXXXX")));
    QTemporaryDir invalidTarget(QDir::current().filePath(QStringLiteral("perception-folder-invalid-target-XXXXXX")));
    check(invalidFolder.isValid() && invalidTarget.isValid(), "invalid folder temp directories available");
    const QString badSource = QDir(invalidFolder.path()).filePath(QStringLiteral("not-a-bundle"));
    const QString badTarget = QDir(invalidTarget.path()).filePath(QStringLiteral("perception"));
    check(writeFile(QDir(badSource).filePath(QStringLiteral("profiles/x.yaml")), QByteArray("x")) &&
              writeFile(QDir(badTarget).filePath(QStringLiteral("runtime.yaml")),
                        QByteArray("runtime: keep\n")),
          "seed invalid folder source and valid target");
    error.clear();
    check(!importPerceptionConfigDirectoryFromFolder(&fs, badSource, &fs, badTarget, &error) &&
              error.contains(QStringLiteral("runtime.yaml")),
          "folder without runtime.yaml is rejected");
    check(readFile(QDir(badTarget).filePath(QStringLiteral("runtime.yaml"))) ==
              QByteArray("runtime: keep\n"),
          "rejected source folder leaves target untouched");
    error.clear();
    check(!importPerceptionConfigDirectoryFromFolder(&fs, QDir(invalidFolder.path()).filePath(QStringLiteral("missing")),
                                                    &fs, badTarget, &error) &&
              !error.isEmpty(),
          "nonexistent source folder is rejected");
  }

  // Windows 的「复件」副本不是有效配置：导入忽略；导出也不再带上。
  {
    QList<storage::ZipEntry> copyFiles;
    copyFiles.append(
        storage::ZipEntry{QStringLiteral("runtime.yaml"), QByteArray("copy-runtime\n")});
    copyFiles.append(storage::ZipEntry{QStringLiteral("calibration/sensors.yaml"),
                                       QByteArray("sensors\n")});
    copyFiles.append(storage::ZipEntry{QStringLiteral("calibration/sensors（复件）.yaml"),
                                       QByteArray("copy\n")});
    copyFiles.append(storage::ZipEntry{QStringLiteral("profiles/demo（复件）/config.yaml"),
                                       QByteArray("copy\n")});
    const QStringList copyDirs{QStringLiteral("calibration"),
                               QStringLiteral("profiles/demo（复件）")};
    QByteArray copyArchive;
    check(storage::writeZipArchiveTree(copyFiles, copyDirs, &copyArchive, &error),
          "build zip containing Windows 复件 copies");
    QTemporaryDir copyTarget(QDir::current().filePath(QStringLiteral("perception-copy-XXXXXX")));
    const QString copyRoot = QDir(copyTarget.path()).filePath(QStringLiteral("perception"));
    error.clear();
    check(importPerceptionConfigDirectory(&fs, copyRoot, copyArchive, &error),
          "import ignores 复件 entries instead of failing");
    check(QFileInfo::exists(QDir(copyRoot).filePath(QStringLiteral("calibration/sensors.yaml"))) &&
              !QFileInfo::exists(
                  QDir(copyRoot).filePath(QStringLiteral("calibration/sensors（复件）.yaml"))),
          "import skips 复件 files");
    check(!QFileInfo::exists(QDir(copyRoot).filePath(QStringLiteral("profiles/demo（复件）"))),
          "import skips 复件 directories with their contents");

    QByteArray copyExport;
    error.clear();
    check(exportPerceptionConfigDirectory(&fs, copyRoot, &copyExport, &error),
          "export ignores 复件 copies");
    const QStringList copyExportNames = zipFileNames(copyExport);
    check(!copyExportNames.join(QLatin1Char('|')).contains(QStringLiteral("复件")) &&
              copyExportNames.contains(QStringLiteral("perception/calibration/sensors.yaml")),
          "exported zip contains the real config but no 复件 copies");
  }

  // 失败路径：无效 zip、缺 runtime.yaml 都不能动原目录。
  const QByteArray beforeBad = readFile(QDir(configRoot).filePath(QStringLiteral("runtime.yaml")));
  QByteArray notZip("this is not a zip");
  error.clear();
  check(!importPerceptionConfigDirectory(&fs, configRoot, notZip, &error) && !error.isEmpty(),
        "invalid zip is rejected with a message");
  check(readFile(QDir(configRoot).filePath(QStringLiteral("runtime.yaml"))) == beforeBad,
        "invalid zip leaves target untouched");

  QList<storage::ZipEntry> noRuntime;
  noRuntime.append(storage::ZipEntry{QStringLiteral("profiles/x.yaml"), QByteArray("x")});
  QByteArray noRuntimeArchive;
  check(storage::writeZipArchiveTree(noRuntime, QStringList(), &noRuntimeArchive, &error),
        "build zip without runtime");
  check(!importPerceptionConfigDirectory(&fs, configRoot, noRuntimeArchive, &error) &&
            error.contains(QStringLiteral("runtime.yaml")),
        "zip without runtime.yaml is rejected");
  check(readFile(QDir(configRoot).filePath(QStringLiteral("runtime.yaml"))) == beforeBad,
        "missing-runtime zip leaves target untouched");

  QList<storage::ZipEntry> badNames;
  badNames.append(storage::ZipEntry{QStringLiteral("../outside.yaml"), QByteArray("x")});
  QByteArray invalidNameArchive;
  QString nameError;
  check(!storage::writeZipArchiveTree(badNames, QStringList(), &invalidNameArchive, &nameError),
        "tree writer rejects traversal names");
  check(storage::isValidZipEntryName(QStringLiteral("profiles/a.yaml"), &nameError) &&
            !storage::isValidZipEntryName(QStringLiteral("profiles/../a.yaml"), &nameError),
        "zip entry validation still rejects .. segments");

  // 替换阶段失败：旧目录恢复、staging 清理。
  FailOnReplaceFs failingFs;
  error.clear();
  check(!importPerceptionConfigDirectory(&failingFs, configRoot, archive, &error),
        "injected replace failure is reported");
  check(failingFs.renameCalls >= 3,
        "failed replacement attempts rollback after moving old directory aside");
  check(readFile(QDir(configRoot).filePath(QStringLiteral("runtime.yaml"))) == beforeBad &&
            QFileInfo::exists(QDir(configRoot).filePath(QStringLiteral("profiles/demo/config.yaml"))),
        "failed import rolls back to original directory");
  const QStringList afterFailure =
      QDir(QDir(temporary.path()).filePath(QStringLiteral("config")))
          .entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
  check(!hasBundleTempEntry(afterFailure),
        "failed import leaves no staging/backup directory");

  // 空目录/无 runtime 导出拒绝。
  QTemporaryDir emptyRoot(QDir::current().filePath(QStringLiteral("perception-bundle-empty-XXXXXX")));
  QByteArray emptyArchive;
  check(!exportPerceptionConfigDirectory(&fs, emptyRoot.path(), &emptyArchive, &error) &&
            emptyArchive.isEmpty(),
        "export refuses an empty or nonexistent directory");

  std::printf("\nperception_config_bundle_smoke: %s\n", failures == 0 ? "PASS" : "FAIL");
  return failures == 0 ? 0 : 1;
}

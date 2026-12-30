#include "forklift_nav_deploy/ui/config_file_transaction.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QUuid>
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <memory>
#include <sys/file.h>
#include <vector>

namespace forklift_nav {
namespace {

QString normalizedPath(const QString& path) {
  const QFileInfo info(path);
  const QString canonical = info.canonicalFilePath();
  if (!canonical.isEmpty()) return canonical;
  const QString parent = info.dir().canonicalPath();
  return parent.isEmpty() ? QDir::cleanPath(info.absoluteFilePath()) : QDir(parent).filePath(info.fileName());
}

class ConfigLocks {
public:
  bool acquire(const std::array<QString, 2>& paths, QString* error) {
    QStringList ordered{paths[0], paths[1]};
    std::sort(ordered.begin(), ordered.end());
    for (const auto& path : ordered) {
      auto lock = std::make_unique<QFile>(path + ".forklift.lock");
      if (!lock->open(QIODevice::ReadWrite)) {
        *error = QStringLiteral("无法锁定配置 %1：%2").arg(path, lock->errorString());
        return false;
      }
      const int descriptor = lock->handle();
      const int flags = ::fcntl(descriptor, F_GETFD);
      if (flags < 0 || ::fcntl(descriptor, F_SETFD, flags | FD_CLOEXEC) < 0) {
        *error = QStringLiteral("无法保护配置锁描述符：%1").arg(path);
        return false;
      }
      int result;
      do { result = ::flock(descriptor, LOCK_EX | LOCK_NB); } while (result < 0 && errno == EINTR);
      if (result < 0) {
        *error = QStringLiteral("配置正在被使用或无法加锁：%1（%2）")
            .arg(path, QString::fromLocal8Bit(std::strerror(errno)));
        return false;
      }
      locks_.push_back(std::move(lock));
    }
    return true;
  }

private:
  // Keep the sidecar inode stable; close releases flock without unlinking it.
  std::vector<std::unique_ptr<QFile>> locks_;
};

bool matches(const QString& path, const ConfigFileVersion& expected, QString* error) {
  ConfigFileVersion actual;
  if (!readConfigFileVersion(path, &actual, error)) return false;
  if (actual.exists == expected.exists && actual.bytes == expected.bytes) return true;
  *error = QStringLiteral("配置已被其他程序修改，未覆盖冲突版本：%1").arg(path);
  return false;
}

bool writeAtomic(const QString& path, const QByteArray& bytes, QString* error) {
  QSaveFile file(path);
  if (file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit()) return true;
  *error = QStringLiteral("无法写入 %1：%2").arg(path, file.errorString());
  return false;
}

}  // namespace

bool readConfigFileVersion(const QString& path, ConfigFileVersion* version, QString* error) {
  const QFileInfo info(path);
  if (!info.exists()) {
    if (info.isSymLink()) {
      *error = QStringLiteral("配置软链接目标不存在：%1").arg(path);
      return false;
    }
    *version = {};
    return true;
  }
  if (!info.isFile()) {
    *error = QStringLiteral("配置不是普通文件：%1").arg(path);
    return false;
  }
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) {
    *error = QStringLiteral("无法读取 %1：%2").arg(path, file.errorString());
    return false;
  }
  const QByteArray bytes = file.readAll();
  if (file.error() != QFile::NoError) {
    *error = QStringLiteral("读取失败 %1：%2").arg(path, file.errorString());
    return false;
  }
  *version = {true, bytes};
  return true;
}

bool writeConfigFiles(const std::array<QString, 2>& requested, const std::array<QByteArray, 2>& bytes,
                      const std::array<bool, 2>& changed,
                      const std::array<ConfigFileVersion, 2>& expected, QString* error,
                      const ConfigFileCommit& commit) {
  error->clear();
  if (!changed[0] && !changed[1]) return true;
  const std::array<QString, 2> paths{{normalizedPath(requested[0]), normalizedPath(requested[1])}};
  if (paths[0] == paths[1]) {
    *error = QStringLiteral("两份配置不能使用同一文件");
    return false;
  }
  ConfigLocks locks;
  if (!locks.acquire(paths, error)) return false;
  auto current = expected;
  auto checkVersions = [&]() {
    for (int i = 0; i < 2; ++i) if (!matches(paths[i], current[i], error)) return false;
    return true;
  };
  if (!checkVersions()) return false;
  std::array<QSaveFile, 2> files;
  std::array<bool, 2> committed{{false, false}};
  QString suffix = QUuid::createUuid().toString();
  suffix.remove('{');
  suffix.remove('}');
  suffix.prepend(".bak.");
  for (int i = 0; i < 2; ++i) {
    if (!changed[i]) continue;
    if (expected[i].exists && !writeAtomic(paths[i] + suffix, expected[i].bytes, error)) return false;
    files[i].setFileName(paths[i]);
    if (!files[i].open(QIODevice::WriteOnly) || files[i].write(bytes[i]) != bytes[i].size()) {
      *error = QStringLiteral("无法准备写入 %1：%2").arg(paths[i], files[i].errorString());
      return false;
    }
  }
  auto rollback = [&]() {
    for (int i = 1; i >= 0; --i) {
      if (!committed[i]) continue;
      QString rollbackError;
      if (!matches(paths[i], current[i], &rollbackError)) {
        *error += QStringLiteral("\n已写入文件随后被其他程序修改，未回滚覆盖：%1；备份：%2")
            .arg(paths[i], paths[i] + suffix);
        continue;
      }
      const bool restored = expected[i].exists ? writeAtomic(paths[i], expected[i].bytes, &rollbackError)
                                              : QFile::remove(paths[i]);
      if (!restored) *error += QStringLiteral("\n回滚失败：%1；备份：%2；%3")
          .arg(paths[i], paths[i] + suffix, rollbackError);
    }
  };
  for (int i = 0; i < 2; ++i) {
    if (!changed[i]) continue;
    if (!checkVersions()) { rollback(); return false; }
    const bool saved = commit ? commit(i, files[i], error) : files[i].commit();
    if (!saved) {
      if (error->isEmpty()) *error = QStringLiteral("保存失败 %1：%2").arg(paths[i], files[i].errorString());
      rollback();
      return false;
    }
    committed[i] = true;
    current[i] = {true, bytes[i]};
  }
  if (!checkVersions()) { rollback(); return false; }
  return true;
}

}  // namespace forklift_nav

#include "forklift_nav_deploy/bus/file_service.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QSaveFile>

#include <algorithm>

#include "forklift_nav_deploy/bus/error_code.h"

namespace forklift_nav {
namespace bus {
namespace {

QByteArray sha256OfFile(const QString& path) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) return {};
  QCryptographicHash hash(QCryptographicHash::Sha256);
  if (!hash.addData(&file)) return {};
  return hash.result();
}

QJsonObject errorResponse(const QJsonObject& request, const QString& code,
                          const QString& message = QString()) {
  QJsonObject response;
  response.insert(QStringLiteral("request_id"),
                  request.value(QStringLiteral("request_id")).toInt());
  response.insert(QStringLiteral("ok"), false);
  response.insert(QStringLiteral("code"), errorCodeValue(codeForFileError(code)));
  response.insert(QStringLiteral("error"), code);
  if (!message.isEmpty()) response.insert(QStringLiteral("message"), message);
  return response;
}

}  // namespace

FileService::FileService(QString root) : root_(std::move(root)) {}

bool FileService::ready() const {
  return !root_.isEmpty() && QFileInfo(root_).isDir();
}

void FileService::setAllowedFiles(const QStringList& absolutePaths) {
  allowedFiles_.clear();
  for (const QString& path : absolutePaths) {
    const QString trimmed = path.trimmed();
    if (!trimmed.isEmpty()) allowedFiles_.append(QDir::cleanPath(trimmed));
  }
}

namespace {

/** @brief 目标/白名单文件的比较键：优先 canonical，不存在时用规范化绝对路径。 */
QString fileKey(const QString& absolute) {
  const QFileInfo info(absolute);
  const QString canonical = info.canonicalFilePath();
  if (!canonical.isEmpty()) return canonical;
  const QString directory = info.dir().canonicalPath();
  if (!directory.isEmpty()) return QDir(directory).filePath(info.fileName());
  return QDir::cleanPath(info.absoluteFilePath());
}

}  // namespace

QString FileService::resolve(const QString& relative, bool* outside, bool allowExtraFiles) const {
  if (outside != nullptr) *outside = true;
  if (!ready()) return {};

  // 归一化：拒绝任何 ".." 段；绝对路径允许，但下面仍会校验必须落在 fs_root 内。
  const QString cleaned = QDir::cleanPath(relative.isEmpty() ? QStringLiteral(".") : relative);
  if (cleaned == QStringLiteral("..") || cleaned.startsWith(QStringLiteral("../")) ||
      cleaned.contains(QStringLiteral("/../"))) {
    return {};
  }

  const QString absolute = QDir::isAbsolutePath(cleaned)
                               ? cleaned
                               : QDir(root_).absoluteFilePath(cleaned);
  const QString rootCanonical = QFileInfo(root_).canonicalFilePath();
  if (rootCanonical.isEmpty()) return {};

  // 目标可能还不存在（write/mkdir 会逐层建目录）：
  // 找到最深的"已存在"祖先，对其取 canonical 路径再比对前缀。
  QString probe = absolute;
  while (probe.size() > 1 && !QFileInfo::exists(probe)) {
    const QString parent = QFileInfo(probe).absolutePath();
    if (parent == probe) return {};
    probe = parent;
  }
  QString canonical = QFileInfo(probe).canonicalFilePath();
  if (canonical.isEmpty()) canonical = QFileInfo(probe).absoluteFilePath();
  if (canonical.isEmpty()) return {};
  if (canonical == rootCanonical || canonical.startsWith(rootCanonical + '/')) {
    if (outside != nullptr) *outside = false;
    return absolute;
  }

  // fs_root 之外只放行精确匹配的白名单文件（read/stat/write）。
  if (allowExtraFiles && !allowedFiles_.isEmpty()) {
    const QString key = fileKey(absolute);
    for (const QString& allowed : allowedFiles_) {
      if (key == fileKey(allowed)) {
        if (outside != nullptr) *outside = false;
        return absolute;
      }
    }
  }
  return {};
}

QString FileService::temporaryPathFor(const QString& absolutePath) const {
  const QFileInfo info(absolutePath);
  return info.dir().filePath(QStringLiteral(".%1.part").arg(info.fileName()));
}

bool FileService::backupExisting(const QString& absolutePath, QString* error) {
  const QFileInfo info(absolutePath);
  if (!info.exists()) return true;

  QDir backupDir(QDir(root_).filePath(QStringLiteral("backups")));
  if (!QDir().mkpath(backupDir.absolutePath())) {
    if (error) *error = QStringLiteral("无法创建备份目录");
    return false;
  }

  const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
  QString target = backupDir.filePath(QStringLiteral("%1-%2").arg(info.fileName(), stamp));
  // 同一秒内连续覆盖同一个文件（例如切到车体后立即保存）时，时间戳文件名会撞车；
  // QFile::copy 遇到已存在目标会失败，这里追加序号保证每次覆盖都有备份。
  for (int suffix = 1; QFile::exists(target); ++suffix) {
    target = backupDir.filePath(
        QStringLiteral("%1-%2-%3").arg(info.fileName(), stamp).arg(suffix));
  }
  if (!QFile::copy(absolutePath, target)) {
    if (error) *error = QStringLiteral("备份失败");
    return false;
  }

  // 只保留最近 N 份：按名称前缀分组，多余的最旧文件删掉。
  const QString prefix = info.fileName() + QStringLiteral("-");
  QStringList backups = backupDir.entryList({prefix + QStringLiteral("*")}, QDir::Files, QDir::Name);
  while (backups.size() > backupKeep_) {
    backupDir.remove(backups.first());
    backups.removeFirst();
  }
  return true;
}

QJsonObject FileService::handle(const QJsonObject& content) {
  const QString action = content.value(QStringLiteral("action")).toString();
  const QString path = content.value(QStringLiteral("path")).toString();

  if (!ready()) return errorResponse(content, QStringLiteral("fs-not-configured"),
                                     QStringLiteral("bus.yaml 未配置 fs_root"));

  if (action == QStringLiteral("list")) return handleList(content, path);
  if (action == QStringLiteral("stat")) return handleStat(content, path);
  if (action == QStringLiteral("read")) return handleRead(content, path);
  if (action == QStringLiteral("write")) return handleWrite(content, path);
  if (action == QStringLiteral("mkdir")) return handleMkdir(content, path);
  if (action == QStringLiteral("remove")) return handleRemove(content, path);
  if (action == QStringLiteral("rename")) return handleRename(content, path);

  return errorResponse(content, QStringLiteral("unknown-action"), action);
}

QJsonObject FileService::handleList(const QJsonObject& request, const QString& path) {
  bool outside = false;
  const QString absolute = resolve(path, &outside);
  if (outside) return errorResponse(request, QStringLiteral("sandbox-violation"), path);

  const QDir dir(absolute);
  if (!dir.exists()) return errorResponse(request, QStringLiteral("not-found"), path);

  QJsonArray entries;
  for (const QFileInfo& info :
       dir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
    QJsonObject entry;
    entry.insert(QStringLiteral("name"), info.fileName());
    entry.insert(QStringLiteral("dir"), info.isDir());
    entry.insert(QStringLiteral("size"), static_cast<double>(info.size()));
    entry.insert(QStringLiteral("mtime_ms"), static_cast<double>(info.lastModified().toMSecsSinceEpoch()));
    entries.append(entry);
  }

  QJsonObject response;
  response.insert(QStringLiteral("request_id"), request.value(QStringLiteral("request_id")).toInt());
  response.insert(QStringLiteral("ok"), true);
  response.insert(QStringLiteral("code"), errorCodeValue(ErrorCode::Success));
  response.insert(QStringLiteral("action"), QStringLiteral("list"));
  response.insert(QStringLiteral("path"), path);
  response.insert(QStringLiteral("entries"), entries);
  return response;
}

QJsonObject FileService::handleStat(const QJsonObject& request, const QString& path) {
  bool outside = false;
  const QString absolute = resolve(path, &outside, true);
  if (outside) return errorResponse(request, QStringLiteral("sandbox-violation"), path);

  const QFileInfo info(absolute);
  if (!info.exists()) return errorResponse(request, QStringLiteral("not-found"), path);

  QJsonObject response;
  response.insert(QStringLiteral("request_id"), request.value(QStringLiteral("request_id")).toInt());
  response.insert(QStringLiteral("ok"), true);
  response.insert(QStringLiteral("code"), errorCodeValue(ErrorCode::Success));
  response.insert(QStringLiteral("action"), QStringLiteral("stat"));
  response.insert(QStringLiteral("path"), path);
  response.insert(QStringLiteral("dir"), info.isDir());
  response.insert(QStringLiteral("size"), static_cast<double>(info.size()));
  response.insert(QStringLiteral("mtime_ms"), static_cast<double>(info.lastModified().toMSecsSinceEpoch()));
  if (!info.isDir()) {
    response.insert(QStringLiteral("sha256"),
                    QString::fromLatin1(sha256OfFile(absolute).toHex()));
  }
  return response;
}

QJsonObject FileService::handleRead(const QJsonObject& request, const QString& path) {
  bool outside = false;
  const QString absolute = resolve(path, &outside, true);
  if (outside) return errorResponse(request, QStringLiteral("sandbox-violation"), path);

  QFile file(absolute);
  if (!file.open(QIODevice::ReadOnly)) {
    return errorResponse(request,
                         QFileInfo::exists(absolute) ? QStringLiteral("read-failed")
                                                     : QStringLiteral("not-found"),
                         path);
  }

  const qint64 total = file.size();
  qint64 offset = static_cast<qint64>(request.value(QStringLiteral("offset")).toDouble(0));
  qint64 length = static_cast<qint64>(request.value(QStringLiteral("length")).toDouble(0));
  if (offset < 0 || offset > total) return errorResponse(request, QStringLiteral("bad-offset"));
  if (length <= 0) length = total - offset;

  file.seek(offset);
  const QByteArray chunk = file.read(length);

  QJsonObject response;
  response.insert(QStringLiteral("request_id"), request.value(QStringLiteral("request_id")).toInt());
  response.insert(QStringLiteral("ok"), true);
  response.insert(QStringLiteral("code"), errorCodeValue(ErrorCode::Success));
  response.insert(QStringLiteral("action"), QStringLiteral("read"));
  response.insert(QStringLiteral("path"), path);
  response.insert(QStringLiteral("offset"), static_cast<double>(offset));
  response.insert(QStringLiteral("total"), static_cast<double>(total));
  response.insert(QStringLiteral("data"), QString::fromLatin1(chunk.toBase64()));
  return response;
}

QJsonObject FileService::handleWrite(const QJsonObject& request, const QString& path) {
  bool outside = false;
  const QString absolute = resolve(path, &outside, true);
  if (outside) return errorResponse(request, QStringLiteral("sandbox-violation"), path);

  const QByteArray data =
      QByteArray::fromBase64(request.value(QStringLiteral("data")).toString().toLatin1());
  const qint64 offset = static_cast<qint64>(request.value(QStringLiteral("offset")).toDouble(0));
  const qint64 total = static_cast<qint64>(request.value(QStringLiteral("total")).toDouble(0));
  const QString sha256 = request.value(QStringLiteral("sha256")).toString();
  const QString expectSha = request.value(QStringLiteral("expect_sha256")).toString();

  if (offset < 0 || total < 0 || offset > total) return errorResponse(request, QStringLiteral("bad-offset"));
  if (offset + data.size() > total) return errorResponse(request, QStringLiteral("chunk-overflow"));

  const QFileInfo info(absolute);
  if (!QDir().mkpath(info.absolutePath())) {
    return errorResponse(request, QStringLiteral("mkdir-failed"), info.absolutePath());
  }

  // 首块：冲突检测 + 备份 + 清空临时文件
  if (offset == 0) {
    if (!expectSha.isEmpty() && info.exists()) {
      const QString current = QString::fromLatin1(sha256OfFile(absolute).toHex());
      if (current != expectSha) {
        return errorResponse(request, QStringLiteral("conflict"),
                            QStringLiteral("车体文件已被改动"));
      }
    }
    if (!backupExisting(absolute, nullptr)) {
      return errorResponse(request, QStringLiteral("backup-failed"), path);
    }
    QFile::remove(temporaryPathFor(absolute));
  }

  QFile part(temporaryPathFor(absolute));
  if (!part.open(QIODevice::ReadWrite)) {
    return errorResponse(request, QStringLiteral("open-failed"), path);
  }
  if (!part.seek(offset) || part.write(data) != data.size()) {
    part.close();
    return errorResponse(request, QStringLiteral("write-failed"), path);
  }
  part.close();

  if (offset + data.size() < total) {
    // 还有后续块
    QJsonObject response;
    response.insert(QStringLiteral("request_id"), request.value(QStringLiteral("request_id")).toInt());
    response.insert(QStringLiteral("ok"), true);
    response.insert(QStringLiteral("code"), errorCodeValue(ErrorCode::Success));
    response.insert(QStringLiteral("action"), QStringLiteral("write"));
    response.insert(QStringLiteral("partial"), true);
    response.insert(QStringLiteral("received"), static_cast<double>(offset + data.size()));
    return response;
  }

  // 末块：校验整文件 hash，然后 rename 覆盖
  const QString partPath = temporaryPathFor(absolute);
  const QString actual = QString::fromLatin1(sha256OfFile(partPath).toHex());
  if (!sha256.isEmpty() && actual != sha256) {
    QFile::remove(partPath);
    return errorResponse(request, QStringLiteral("checksum-mismatch"),
                        QStringLiteral("收到 %1，期望 %2").arg(actual, sha256));
  }

  QFile::remove(absolute);
  if (!QFile::rename(partPath, absolute)) {
    return errorResponse(request, QStringLiteral("rename-failed"), path);
  }

  QJsonObject response;
  response.insert(QStringLiteral("request_id"), request.value(QStringLiteral("request_id")).toInt());
  response.insert(QStringLiteral("ok"), true);
  response.insert(QStringLiteral("code"), errorCodeValue(ErrorCode::Success));
  response.insert(QStringLiteral("action"), QStringLiteral("write"));
  response.insert(QStringLiteral("partial"), false);
  response.insert(QStringLiteral("size"), static_cast<double>(total));
  response.insert(QStringLiteral("sha256"), actual);
  return response;
}

QJsonObject FileService::handleMkdir(const QJsonObject& request, const QString& path) {
  bool outside = false;
  const QString absolute = resolve(path, &outside);
  if (outside) return errorResponse(request, QStringLiteral("sandbox-violation"), path);
  if (!QDir().mkpath(absolute)) return errorResponse(request, QStringLiteral("mkdir-failed"), path);
  return handleStat(request, path);
}

QJsonObject FileService::handleRemove(const QJsonObject& request, const QString& path) {
  bool outside = false;
  const QString absolute = resolve(path, &outside);
  if (outside) return errorResponse(request, QStringLiteral("sandbox-violation"), path);

  const QFileInfo info(absolute);
  if (!info.exists()) return errorResponse(request, QStringLiteral("not-found"), path);

  const bool ok = info.isDir() ? QDir(absolute).removeRecursively() : QFile::remove(absolute);
  QJsonObject response;
  response.insert(QStringLiteral("request_id"), request.value(QStringLiteral("request_id")).toInt());
  response.insert(QStringLiteral("ok"), ok);
  response.insert(QStringLiteral("code"),
                  errorCodeValue(ok ? ErrorCode::Success
                                    : codeForFileError(QStringLiteral("read-failed"))));
  response.insert(QStringLiteral("action"), QStringLiteral("remove"));
  if (!ok) response.insert(QStringLiteral("error"), QStringLiteral("remove-failed"));
  return response;
}

QJsonObject FileService::handleRename(const QJsonObject& request, const QString& from) {
  bool outside = false;
  const QString absoluteFrom = resolve(from, &outside);
  if (outside) return errorResponse(request, QStringLiteral("sandbox-violation"), from);

  bool outsideTo = false;
  const QString absoluteTo = resolve(request.value(QStringLiteral("to")).toString(), &outsideTo);
  if (outsideTo) return errorResponse(request, QStringLiteral("sandbox-violation"), from);

  QDir().mkpath(QFileInfo(absoluteTo).absolutePath());
  if (!QFile::rename(absoluteFrom, absoluteTo)) {
    return errorResponse(request, QStringLiteral("rename-failed"), from);
  }

  QJsonObject response;
  response.insert(QStringLiteral("request_id"), request.value(QStringLiteral("request_id")).toInt());
  response.insert(QStringLiteral("ok"), true);
  response.insert(QStringLiteral("code"), errorCodeValue(ErrorCode::Success));
  response.insert(QStringLiteral("action"), QStringLiteral("rename"));
  return response;
}

}  // namespace bus
}  // namespace forklift_nav

#include "forklift_nav_deploy/ui/mp3_file_io.h"
#include "forklift_nav_deploy/utils/path_utils.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <cerrno>
#include <cstring>
#include <sys/stat.h>
#include <tuple>

namespace forklift_nav {

bool AudioFileVersion::operator==(const AudioFileVersion& other) const {
  return std::tie(exists, path, device, inode, size, modifiedSeconds, modifiedNanos, changedSeconds, changedNanos) ==
         std::tie(other.exists, other.path, other.device, other.inode, other.size,
                  other.modifiedSeconds, other.modifiedNanos, other.changedSeconds, other.changedNanos);
}

bool readAudioFileVersion(const QString& requested, AudioFileVersion* version, QString* error) {
  const QString path = expandHomePath(requested);
  QFileInfo info(path);
  const QString parent = info.dir().canonicalPath();
  AudioFileVersion current;
  current.path = QDir::cleanPath(parent.isEmpty() ? info.absoluteFilePath() : QDir(parent).filePath(info.fileName()));
  struct stat metadata;
  if (::stat(QFile::encodeName(path).constData(), &metadata) < 0) {
    if (errno == ENOENT && !info.isSymLink()) { *version = current; return true; }
    *error = QStringLiteral("无法检查音频文件 %1：%2").arg(path, QString::fromLocal8Bit(std::strerror(errno)));
    return false;
  }
  if (!S_ISREG(metadata.st_mode)) {
    *error = QStringLiteral("音频路径不是普通文件：%1").arg(path);
    return false;
  }
  current.exists = true;
  const QString canonical = info.canonicalFilePath();
  if (!canonical.isEmpty()) current.path = canonical;
  current.device = metadata.st_dev;
  current.inode = metadata.st_ino;
  current.size = metadata.st_size;
  current.modifiedSeconds = metadata.st_mtim.tv_sec;
  current.modifiedNanos = metadata.st_mtim.tv_nsec;
  current.changedSeconds = metadata.st_ctim.tv_sec;
  current.changedNanos = metadata.st_ctim.tv_nsec;
  *version = current;
  return true;
}

bool saveValidatedMp3(const QString& requestedSource, const QString& requestedTarget, bool overwrite, QString* error,
                      const QString& probeProgram, const AudioFileVersion* confirmed,
                      const std::function<bool()>& cancelled, int probeTimeoutMs) {
  error->clear();
  const QString source = expandHomePath(requestedSource), target = expandHomePath(requestedTarget);
  auto interrupted = [&]() {
    if (!cancelled || !cancelled()) return false;
    *error = QStringLiteral("音频保存已取消，未写入目标文件");
    return true;
  };
  if (interrupted()) return false;
  if (QFileInfo(target).suffix().compare("mp3", Qt::CaseInsensitive) != 0) {
    *error = QStringLiteral("文件名必须以 .mp3 结尾");
    return false;
  }
  AudioFileVersion originalTarget;
  if (!readAudioFileVersion(target, &originalTarget, error)) return false;
  if (confirmed && !(originalTarget == *confirmed)) {
    *error = QStringLiteral("目标音频已被其他程序修改，未覆盖：%1").arg(target);
    return false;
  }
  if (originalTarget.exists && !overwrite) {
    *error = QStringLiteral("目标 MP3 已存在，未覆盖：%1").arg(target);
    return false;
  }
  AudioFileVersion originalSource;
  if (!readAudioFileVersion(source, &originalSource, error)) return false;
  if (!originalSource.exists || originalSource.size <= 10 || originalSource.size > 64 * 1024 * 1024) {
    *error = QStringLiteral("MP3 不存在或文件大小超出范围：%1").arg(source);
    return false;
  }
  const QString executable = QStandardPaths::findExecutable(probeProgram.isEmpty() ? "ffprobe" : probeProgram);
  if (executable.isEmpty()) {
    *error = QStringLiteral("未找到音频解析器 ffprobe，请安装 ffmpeg 后重试");
    return false;
  }
  QTemporaryDir snapshotDirectory;
  if (!snapshotDirectory.isValid()) { *error = QStringLiteral("无法创建音频校验临时目录"); return false; }
  const QString snapshot = snapshotDirectory.filePath("snapshot.mp3");
  QFile input(source), staged(snapshot);
  if (!input.open(QIODevice::ReadOnly) || !staged.open(QIODevice::WriteOnly)) {
    *error = QStringLiteral("无法读取或暂存音频文件：%1").arg(source);
    return false;
  }
  qint64 copied = 0;
  while (!input.atEnd()) {
    if (interrupted()) return false;
    const QByteArray chunk = input.read(1024 * 1024);
    if (input.error() != QFile::NoError || chunk.isEmpty() || staged.write(chunk) != chunk.size()) {
      *error = QStringLiteral("音频快照读写失败：%1").arg(source);
      return false;
    }
    copied += chunk.size();
    if (copied > 64 * 1024 * 1024) { *error = QStringLiteral("音频文件超过 64 MiB"); return false; }
  }
  staged.close();
  input.close();
  AudioFileVersion currentSource;
  if (!readAudioFileVersion(source, &currentSource, error)) return false;
  if (!(currentSource == originalSource) || copied != originalSource.size) {
    *error = QStringLiteral("音频读取期间被修改，未写入目标文件：%1").arg(source);
    return false;
  }
  QProcess probe;
  probe.start(executable, {"-v", "error", "-show_entries", "format=format_name:stream=codec_name,codec_type",
                           "-of", "json", snapshot});
  QElapsedTimer elapsed;
  elapsed.start();
  while (!probe.waitForFinished(50)) {
    if (probe.state() == QProcess::NotRunning) break;
    if (interrupted() || elapsed.elapsed() >= probeTimeoutMs) {
      probe.kill();
      probe.waitForFinished(1000);
      if (error->isEmpty()) *error = QStringLiteral("音频解析超时，未写入目标文件");
      return false;
    }
  }
  if (interrupted()) return false;
  if (probe.error() == QProcess::FailedToStart) {
    *error = QStringLiteral("音频解析器启动失败，未写入目标文件：%1").arg(probe.errorString());
    return false;
  }
  QJsonParseError parseError;
  const QJsonDocument parsed = QJsonDocument::fromJson(probe.readAllStandardOutput(), &parseError);
  const QJsonObject result = parsed.object();
  bool audio = false;
  for (const auto& stream : result.value("streams").toArray()) {
    const QJsonObject item = stream.toObject();
    audio = audio || (item.value("codec_type").toString() == "audio" && item.value("codec_name").toString() == "mp3");
  }
  const bool format = result.value("format").toObject().value("format_name").toString().split(',').contains("mp3");
  if (probe.exitStatus() != QProcess::NormalExit || probe.exitCode() != 0 ||
      parseError.error != QJsonParseError::NoError || !format || !audio) {
    const QString reason = QString::fromUtf8(probe.readAllStandardError()).trimmed().left(400);
    *error = QStringLiteral("文件不是可解析的 MP3 音频，未写入目标文件：%1（%2）").arg(source, reason);
    return false;
  }
  AudioFileVersion currentTarget;
  if (!readAudioFileVersion(target, &currentTarget, error)) return false;
  if (!(currentTarget == originalTarget)) {
    *error = QStringLiteral("目标音频在校验期间被修改，未覆盖：%1").arg(target);
    return false;
  }
  QFile validated(snapshot);
  QSaveFile output(target);
  if (!validated.open(QIODevice::ReadOnly) || !output.open(QIODevice::WriteOnly)) {
    *error = QStringLiteral("无法保存 MP3：%1（%2）").arg(target, output.errorString());
    return false;
  }
  while (!validated.atEnd()) {
    if (interrupted()) return false;
    const QByteArray chunk = validated.read(1024 * 1024);
    if (validated.error() != QFile::NoError || chunk.isEmpty() || output.write(chunk) != chunk.size()) {
      *error = QStringLiteral("保存 MP3 失败：%1").arg(target);
      return false;
    }
  }
  if (interrupted()) return false;
  if (!readAudioFileVersion(target, &currentTarget, error)) return false;
  if (!(currentTarget == originalTarget)) {
    *error = QStringLiteral("目标音频在保存期间被修改，未覆盖：%1").arg(target);
    return false;
  }
  if (!output.commit()) { *error = QStringLiteral("保存 MP3 失败：%1").arg(output.errorString()); return false; }
  return true;
}

}  // namespace forklift_nav

#ifndef FORKLIFT_NAV_DEPLOY_MP3_FILE_IO_H
#define FORKLIFT_NAV_DEPLOY_MP3_FILE_IO_H

#include <QString>
#include <functional>

namespace forklift_nav {

struct AudioFileVersion {
  bool exists = false;
  QString path;
  quint64 device = 0;
  quint64 inode = 0;
  qint64 size = 0;
  qint64 modifiedSeconds = 0;
  qint64 modifiedNanos = 0;
  qint64 changedSeconds = 0;
  qint64 changedNanos = 0;
  bool operator==(const AudioFileVersion& other) const;
};

bool readAudioFileVersion(const QString& path, AudioFileVersion* version, QString* error);
bool saveValidatedMp3(const QString& source, const QString& target, bool overwrite, QString* error,
                      const QString& probeProgram = QString(), const AudioFileVersion* expected = nullptr,
                      const std::function<bool()>& cancelled = {}, int probeTimeoutMs = 10000);

}  // namespace forklift_nav

#endif

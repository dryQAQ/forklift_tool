#ifndef FORKLIFT_NAV_DEPLOY_JSON_DURABLE_IO_H
#define FORKLIFT_NAV_DEPLOY_JSON_DURABLE_IO_H

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QVector>

namespace forklift_nav {
namespace jsonv2 {

struct DurableFile {
    QString name;
    QByteArray bytes;
};

// Writes all files as one crash-safe transaction. Every staged file is synced
// before the previous versions are replaced, and a journal makes an
// interrupted transaction recoverable on the next open. On failure the
// previous files are left untouched.
bool writeFilesDurably(const QString& directory,
                       const QVector<DurableFile>& files,
                       QString* errorMessage);

// Repairs leftovers of a save interrupted by a crash or power loss. Called
// before a map directory is read: an unfinished transaction is rolled back to
// the previous complete version, a committed one is kept, and zero-length or
// unparsable files are restored from their backup when possible.
bool recoverInterruptedSave(const QString& directory,
                            const QStringList& fileNames,
                            QStringList* notes,
                            QString* errorMessage);

// Removes staging/backup artifacts after a directory was read successfully.
void cleanupSaveArtifacts(const QString& directory, const QStringList& fileNames);

}  // namespace jsonv2
}  // namespace forklift_nav

#endif

#include "forklift_nav_deploy/json/json_durable_io.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>

#include <cerrno>
#include <cstring>

#ifdef Q_OS_UNIX
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace forklift_nav {
namespace jsonv2 {
namespace {

const QString kJournalName = QStringLiteral(".forklift_save.journal");
const QString kJournalTemporarySuffix = QStringLiteral(".tmp");

struct JournalEntry {
    QString name;
    bool hadOriginal = false;
};

struct Journal {
    bool parsed = false;
    bool committed = false;
    QVector<JournalEntry> entries;
};

QString pathIn(const QString& directory, const QString& name) {
    return QDir(directory).filePath(name);
}

QString temporaryPath(const QString& directory, const QString& name) {
    return pathIn(directory, QStringLiteral(".%1.savetmp").arg(name));
}

QString backupPath(const QString& directory, const QString& name) {
    return pathIn(directory, QStringLiteral(".%1.savebak").arg(name));
}

QString journalPath(const QString& directory) {
    return pathIn(directory, kJournalName);
}

QString journalTemporaryPath(const QString& directory) {
    return journalPath(directory) + kJournalTemporarySuffix;
}

void setError(QString* error, const QString& message) {
    if (error) *error = message;
}

bool removeIfExists(const QString& path) {
    return !QFile::exists(path) || QFile::remove(path);
}

#ifdef Q_OS_UNIX

bool isUnsupportedSyncError(int code) {
    return code == EINVAL || code == ENOTSUP || code == EOPNOTSUPP;
}

bool syncDescriptor(int descriptor, bool tolerateUnsupported, QString* error) {
    int result;
    do {
        result = ::fsync(descriptor);
    } while (result < 0 && errno == EINTR);
    if (result == 0) return true;
    if (tolerateUnsupported && isUnsupportedSyncError(errno)) {
        qWarning() << "json_durable_io: fsync is not supported here, continuing without it:"
                   << QString::fromLocal8Bit(std::strerror(errno));
        return true;
    }
    setError(error, QStringLiteral("无法将数据刷入磁盘：%1")
                       .arg(QString::fromLocal8Bit(std::strerror(errno))));
    return false;
}

bool writeAll(int descriptor, const QByteArray& bytes) {
    qint64 offset = 0;
    while (offset < bytes.size()) {
        const ssize_t written = ::write(
            descriptor, bytes.constData() + offset,
            static_cast<size_t>(bytes.size() - offset));
        if (written < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (written == 0) return false;
        offset += written;
    }
    return true;
}

// Returns 0 when the mode is unknown and the default should be used.
int modeOf(const QString& path) {
    struct stat info {};
    if (::stat(QFile::encodeName(path).constData(), &info) != 0) return 0;
    return static_cast<int>(info.st_mode & 07777);
}

bool writeFileSynced(const QString& path, const QByteArray& bytes, int mode,
                     QString* error) {
    const QByteArray nativePath = QFile::encodeName(path);
    int descriptor;
    do {
        descriptor = ::open(nativePath.constData(),
                            O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    } while (descriptor < 0 && errno == EINTR);
    if (descriptor < 0) {
        setError(error, QStringLiteral("无法写入 %1：%2")
                           .arg(path, QString::fromLocal8Bit(std::strerror(errno))));
        return false;
    }

    bool ok = writeAll(descriptor, bytes);
    if (!ok) {
        setError(error, QStringLiteral("无法写入 %1：%2")
                           .arg(path, QString::fromLocal8Bit(std::strerror(errno))));
    } else {
        // Mode changes are metadata too, so apply them before the sync below.
        if (mode != 0) ::fchmod(descriptor, mode);
        // A file that cannot be synced is not durable; unlike a directory, this
        // must fail the save instead of silently dropping the guarantee.
        ok = syncDescriptor(descriptor, false, error);
    }
    if (::close(descriptor) != 0 && ok) {
        setError(error, QStringLiteral("无法关闭 %1：%2")
                           .arg(path, QString::fromLocal8Bit(std::strerror(errno))));
        ok = false;
    }
    if (!ok) ::unlink(nativePath.constData());
    return ok;
}

bool renameOverwrite(const QString& from, const QString& to, QString* error) {
    const QByteArray nativeFrom = QFile::encodeName(from);
    const QByteArray nativeTo = QFile::encodeName(to);
    if (::rename(nativeFrom.constData(), nativeTo.constData()) == 0) return true;
    setError(error, QStringLiteral("无法替换文件 %1：%2")
                       .arg(to, QString::fromLocal8Bit(std::strerror(errno))));
    return false;
}

bool syncDirectory(const QString& directory, QString* error) {
    const QByteArray nativePath = QFile::encodeName(directory);
    int descriptor;
    do {
        descriptor = ::open(nativePath.constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    } while (descriptor < 0 && errno == EINTR);
    if (descriptor < 0) {
        setError(error, QStringLiteral("无法打开目录 %1：%2")
                           .arg(directory, QString::fromLocal8Bit(std::strerror(errno))));
        return false;
    }
    const bool ok = syncDescriptor(descriptor, true, error);
    ::close(descriptor);
    return ok;
}

#else  // Q_OS_UNIX

bool writeFileSynced(const QString& path, const QByteArray& bytes, int mode,
                     QString* error) {
    Q_UNUSED(mode);
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
        file.write(bytes) != bytes.size() || !file.flush()) {
        setError(error, QStringLiteral("无法写入 %1：%2").arg(path, file.errorString()));
        file.close();
        QFile::remove(path);
        return false;
    }
    file.close();
    return true;
}

bool renameOverwrite(const QString& from, const QString& to, QString* error) {
    if (QFile::exists(to) && !QFile::remove(to)) {
        setError(error, QStringLiteral("无法替换文件 %1").arg(to));
        return false;
    }
    if (!QFile::rename(from, to)) {
        setError(error, QStringLiteral("无法替换文件 %1").arg(to));
        return false;
    }
    return true;
}

bool syncDirectory(const QString&, QString*) { return true; }

int modeOf(const QString&) { return 0; }

#endif  // Q_OS_UNIX

bool isValidJsonObjectFile(const QString& path) {
    QFile file(path);
    if (!file.exists() || file.size() == 0) return false;
    if (!file.open(QIODevice::ReadOnly)) return false;
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    return parseError.error == QJsonParseError::NoError && document.isObject();
}

Journal readJournal(const QString& directory) {
    Journal journal;
    QFile file(journalPath(directory));
    if (!file.open(QIODevice::ReadOnly)) return journal;
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) return journal;

    const QJsonObject root = document.object();
    if (root.value(QStringLiteral("version")).toInt() != 1) return journal;
    const QString state = root.value(QStringLiteral("state")).toString();
    if (state != QLatin1String("prepared") && state != QLatin1String("committed")) return journal;

    journal.committed = state == QLatin1String("committed");
    for (const QJsonValue& value : root.value(QStringLiteral("files")).toArray()) {
        const QJsonObject entry = value.toObject();
        const QString name = entry.value(QStringLiteral("name")).toString();
        if (name.isEmpty()) continue;
        journal.entries.push_back(
            {name, entry.value(QStringLiteral("hadOriginal")).toBool()});
    }
    journal.parsed = true;
    return journal;
}

bool writeJournal(const QString& directory, bool committed,
                  const QVector<JournalEntry>& entries, QString* error) {
    QJsonArray files;
    for (const JournalEntry& entry : entries) {
        files.append(QJsonObject{{QStringLiteral("name"), entry.name},
                                 {QStringLiteral("hadOriginal"), entry.hadOriginal}});
    }
    const QJsonObject root{
        {QStringLiteral("version"), 1},
        {QStringLiteral("state"), committed ? QStringLiteral("committed")
                                            : QStringLiteral("prepared")},
        {QStringLiteral("files"), files}};
    const QByteArray bytes = QJsonDocument(root).toJson(QJsonDocument::Compact);

    const QString temporary = journalTemporaryPath(directory);
    if (!writeFileSynced(temporary, bytes, 0, error)) return false;
    if (!renameOverwrite(temporary, journalPath(directory), error)) {
        QFile::remove(temporary);
        return false;
    }
    return syncDirectory(directory, error);
}

bool rollbackTransaction(const QString& directory, const QVector<JournalEntry>& entries,
                         QString* error) {
    QStringList failures;
    for (int index = entries.size() - 1; index >= 0; --index) {
        const JournalEntry& entry = entries.at(index);
        const QString target = pathIn(directory, entry.name);
        const QString backup = backupPath(directory, entry.name);
        const QString temporary = temporaryPath(directory, entry.name);

        if (QFile::exists(backup)) {
            QString renameError;
            if (!renameOverwrite(backup, target, &renameError)) failures << renameError;
        } else if (!entry.hadOriginal) {
            removeIfExists(target);
        }
        QFile::remove(temporary);
    }
    QFile::remove(journalPath(directory));
    QFile::remove(journalTemporaryPath(directory));
    QString syncError;
    if (!syncDirectory(directory, &syncError)) failures << syncError;

    if (!failures.isEmpty()) {
        setError(error, QStringLiteral("回滚未完成的保存失败：%1").arg(failures.join(QStringLiteral("; "))));
        return false;
    }
    return true;
}

void removeStagingArtifacts(const QString& directory, const QVector<JournalEntry>& entries) {
    for (const JournalEntry& entry : entries) {
        QFile::remove(temporaryPath(directory, entry.name));
    }
    QFile::remove(journalPath(directory));
    QFile::remove(journalTemporaryPath(directory));
}

}  // namespace

bool writeFilesDurably(const QString& directory, const QVector<DurableFile>& files,
                       QString* errorMessage) {
    QString ignored;
    QString* error = errorMessage ? errorMessage : &ignored;
    error->clear();

    QDir dir(directory);
    if (!dir.exists() && !QDir().mkpath(directory)) {
        setError(error, QStringLiteral("无法创建目录：%1").arg(directory));
        return false;
    }
    const QString absoluteDirectory = dir.absolutePath();

    QStringList names;
    for (const DurableFile& file : files) names.push_back(file.name);

    if (QFile::exists(journalPath(absoluteDirectory))) {
        QStringList notes;
        QString recoveryError;
        if (!recoverInterruptedSave(absoluteDirectory, names, &notes, &recoveryError)) {
            setError(error, QStringLiteral("无法恢复上一次中断的保存：%1").arg(recoveryError));
            return false;
        }
        for (const QString& note : notes) qWarning().noquote() << "json_durable_io:" << note;
    }

    QVector<JournalEntry> entries;
    entries.reserve(files.size());
    for (const DurableFile& file : files) {
        const QString target = pathIn(absoluteDirectory, file.name);
        entries.push_back({file.name, QFile::exists(target)});
        const QString temporary = temporaryPath(absoluteDirectory, file.name);
        if (!writeFileSynced(temporary, file.bytes, modeOf(target), error)) {
            removeStagingArtifacts(absoluteDirectory, entries);
            return false;
        }
    }

    if (!writeJournal(absoluteDirectory, false, entries, error)) {
        removeStagingArtifacts(absoluteDirectory, entries);
        return false;
    }

    auto abortCommittedRename = [&]() {
        QString rollbackError;
        if (!rollbackTransaction(absoluteDirectory, entries, &rollbackError)) {
            *error += QStringLiteral("\n%1").arg(rollbackError);
        }
    };

    for (const JournalEntry& entry : entries) {
        if (!entry.hadOriginal) continue;
        if (!renameOverwrite(pathIn(absoluteDirectory, entry.name),
                             backupPath(absoluteDirectory, entry.name), error)) {
            abortCommittedRename();
            return false;
        }
    }

    // The previous versions must be durable before their names are reused.
    if (!syncDirectory(absoluteDirectory, error)) {
        abortCommittedRename();
        return false;
    }

    for (const JournalEntry& entry : entries) {
        if (!renameOverwrite(temporaryPath(absoluteDirectory, entry.name),
                             pathIn(absoluteDirectory, entry.name), error)) {
            abortCommittedRename();
            return false;
        }
    }

    // Commit point: the new files are durable.
    if (!syncDirectory(absoluteDirectory, error)) {
        abortCommittedRename();
        return false;
    }

    if (!writeJournal(absoluteDirectory, true, entries, error)) {
        abortCommittedRename();
        return false;
    }

    for (const JournalEntry& entry : entries) {
        QFile::remove(backupPath(absoluteDirectory, entry.name));
    }
    QFile::remove(journalPath(absoluteDirectory));
    QFile::remove(journalTemporaryPath(absoluteDirectory));
    QString syncError;
    if (!syncDirectory(absoluteDirectory, &syncError)) {
        qWarning().noquote() << "json_durable_io: 清理备份后同步目录失败：" << syncError;
    }
    return true;
}

bool recoverInterruptedSave(const QString& directory, const QStringList& fileNames,
                            QStringList* notes, QString* errorMessage) {
    QString ignored;
    QString* error = errorMessage ? errorMessage : &ignored;
    error->clear();

    QDir dir(directory);
    if (!dir.exists()) return true;
    const QString absoluteDirectory = dir.absolutePath();
    bool changed = false;

    if (QFile::exists(journalPath(absoluteDirectory))) {
        const Journal journal = readJournal(absoluteDirectory);
        if (journal.parsed) {
            if (!journal.committed) {
                QString rollbackError;
                if (!rollbackTransaction(absoluteDirectory, journal.entries, &rollbackError)) {
                    setError(error, rollbackError);
                    return false;
                }
                if (notes) {
                    notes->push_back(QStringLiteral(
                        "检测到未完成的保存，已回滚到上一次完整版本"));
                }
            } else {
                for (const JournalEntry& entry : journal.entries) {
                    QFile::remove(backupPath(absoluteDirectory, entry.name));
                    QFile::remove(temporaryPath(absoluteDirectory, entry.name));
                }
                QFile::remove(journalPath(absoluteDirectory));
                QFile::remove(journalTemporaryPath(absoluteDirectory));
                if (notes) {
                    notes->push_back(QStringLiteral(
                        "检测到已完成的保存残留，已保留新版本并清理备份"));
                }
            }
            changed = true;
        } else {
            QFile::remove(journalPath(absoluteDirectory));
            QFile::remove(journalTemporaryPath(absoluteDirectory));
            if (notes) {
                notes->push_back(QStringLiteral(
                    "保存事务日志损坏，改为逐个文件恢复"));
            }
            changed = true;
        }
    }

    for (const QString& name : fileNames) {
        const QString target = pathIn(absoluteDirectory, name);
        const QString temporary = temporaryPath(absoluteDirectory, name);
        const QString backup = backupPath(absoluteDirectory, name);

        if (isValidJsonObjectFile(target)) {
            QFile::remove(temporary);
            continue;
        }

        QString source;
        if (isValidJsonObjectFile(backup)) source = backup;
        else if (isValidJsonObjectFile(temporary)) source = temporary;
        if (source.isEmpty()) {
            QFile::remove(temporary);
            continue;
        }

        if (!renameOverwrite(source, target, error)) return false;
        QFile::remove(temporary);
        if (notes) {
            notes->push_back(QStringLiteral("%1 内容为空或损坏，已从%2恢复")
                                 .arg(name, source == backup ? QStringLiteral("备份")
                                                             : QStringLiteral("暂存文件")));
        }
        changed = true;
    }

    if (changed) {
        QString syncError;
        if (!syncDirectory(absoluteDirectory, &syncError)) {
            qWarning().noquote() << "json_durable_io: 恢复后同步目录失败：" << syncError;
        }
    }
    return true;
}

void cleanupSaveArtifacts(const QString& directory, const QStringList& fileNames) {
    QDir dir(directory);
    if (!dir.exists()) return;
    const QString absoluteDirectory = dir.absolutePath();
    for (const QString& name : fileNames) {
        QFile::remove(temporaryPath(absoluteDirectory, name));
        QFile::remove(backupPath(absoluteDirectory, name));
    }
    QFile::remove(journalPath(absoluteDirectory));
    QFile::remove(journalTemporaryPath(absoluteDirectory));
}

}  // namespace jsonv2
}  // namespace forklift_nav

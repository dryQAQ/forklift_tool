#include "forklift_nav_deploy/bus/vehicle_log_service.h"

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRunnable>
#include <QSet>
#include <QTemporaryDir>
#include <QThread>
#include <QThreadPool>
#include <QTimer>
#include <QUuid>
#include <QVector>
#include <QtEndian>

#include <sqlite3.h>

#include <algorithm>
#include <atomic>
#include <limits>
#include <map>
#include <utility>

#ifdef Q_OS_LINUX
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace ant_vehicle_logs {
namespace {

constexpr int kDataHeaderBytes = 33;
constexpr int kMaxChunk = 512 * 1024;
constexpr int kMaxEntries = 100000;
constexpr int kMaxPathBytes = 2048;
constexpr int kMaxDepth = 64;
constexpr int kMaxSessions = 16;
constexpr int kMaxJobs = 128;
constexpr qint64 kSessionIdleMs = 120000;

using Active = std::shared_ptr<std::atomic<bool>>;

struct Connection {
  Active alive = std::make_shared<std::atomic<bool>>(true);
  QUuid downloadId;
  Active preparing;

  void close() {
    alive->store(false);
    if (preparing) preparing->store(false);
  }
};

class Task final : public QRunnable {
 public:
  explicit Task(std::function<void()> work) : work_(std::move(work)) {}
  void run() override { work_(); }
 private:
  std::function<void()> work_;
};

QString join(const QString& parent, const QString& name) {
  return parent.isEmpty() ? name : parent + QLatin1Char('/') + name;
}

bool validPath(const QString& path) {
  if (path.isEmpty()) return true;
  if (path.toUtf8().size() > kMaxPathBytes || path.contains(QLatin1Char('\\')) ||
      path.contains(QChar(0)) || QDir::isAbsolutePath(path)) return false;
  const auto parts = path.split(QLatin1Char('/'));
  if (parts.size() > kMaxDepth) return false;
  for (const QString& part : parts) {
    if (part.isEmpty() || part == QLatin1String(".") || part == QLatin1String("..")) return false;
  }
  return true;
}

QByteArray controlFrame(const QJsonObject& object) {
  return QByteArrayLiteral("VLG1J") + QJsonDocument(object).toJson(QJsonDocument::Compact);
}

QFileInfo sourceInfo(const QString& root, const QString& path) {
  if (!validPath(path)) return {};
  QString current = root;
  if (QFileInfo(root).canonicalFilePath() != root) return {};
  if (!path.isEmpty()) {
    for (const QString& name : path.split(QLatin1Char('/'))) {
      current = QDir(current).filePath(name);
      const QFileInfo info(current);
      if (info.isSymLink() || !info.exists() || info.canonicalFilePath() != current) return {};
    }
  }
  return QFileInfo(current);
}

#ifdef Q_OS_LINUX
// Resolve every relative component through directory handles. O_NONBLOCK prevents a
// concurrently substituted FIFO from blocking the worker before fstat rejects it.
int openSource(const QString& root, const QString& path, bool directory) {
  const int flags = O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC;
  int fd = ::open(QFile::encodeName(root).constData(), flags | O_DIRECTORY);
  if (path.isEmpty()) return fd;
  const auto parts = path.split(QLatin1Char('/'));
  for (int i = 0; i < parts.size() && fd >= 0; ++i) {
    const bool needsDirectory = directory || i + 1 < parts.size();
    const int next = ::openat(fd, QFile::encodeName(parts.at(i)).constData(),
                              flags | (needsDirectory ? O_DIRECTORY : 0));
    ::close(fd);
    fd = next;
  }
  return fd;
}
#endif

struct Stamp {
  qint64 size = 0;
  qint64 modified = 0;
#ifdef Q_OS_LINUX
  quint64 device = 0;
  quint64 inode = 0;
  qint64 nanoseconds = 0;
#endif
};

bool fileStamp(const QString& root, const QString& path, Stamp* stamp, QFile* output = nullptr) {
  QFile local;
  QFile& file = output ? *output : local;
#ifdef Q_OS_LINUX
  struct stat status {};
  const int fd = openSource(root, path, false);
  if (fd < 0) return false;
  if (::fstat(fd, &status) != 0 || !S_ISREG(status.st_mode) ||
      !file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
    ::close(fd);
    return false;
  }
  *stamp = {status.st_size, status.st_mtim.tv_sec, status.st_dev, status.st_ino,
            status.st_mtim.tv_nsec};
#else
  const QFileInfo before = sourceInfo(root, path);
  if (!before.isFile() || before.isSymLink()) return false;
  file.setFileName(before.absoluteFilePath());
  if (!file.open(QIODevice::ReadOnly)) return false;
  const QFileInfo after = sourceInfo(root, path);
  if (!after.isFile() || after.absoluteFilePath() != before.absoluteFilePath() ||
      after.size() != file.size()) return false;
  *stamp = {after.size(), after.lastModified().toMSecsSinceEpoch()};
#endif
  return true;
}

bool matches(const Stamp& current, const Stamp& original) {
#ifdef Q_OS_LINUX
  if (current.device != original.device || current.inode != original.inode) return false;
  if (current.size == original.size && current.nanoseconds != original.nanoseconds) return false;
#endif
  return current.size > original.size ||
         (current.size == original.size && current.modified == original.modified);
}

const QStringList kSqliteSidecars{QStringLiteral("-wal"), QStringLiteral("-shm"),
                                 QStringLiteral("-journal")};

bool sqliteDatabase(const QString& root, const QString& path) {
  Stamp stamp;
  QFile file;
  return fileStamp(root, path, &stamp, &file) &&
         file.read(16) == QByteArrayLiteral("SQLite format 3\0");
}

bool activeDatabase(const QString& root, const QString& path) {
  for (const auto& suffix : kSqliteSidecars) {
    if (QFileInfo::exists(QDir(root).filePath(path + suffix))) return sqliteDatabase(root, path);
  }
  return false;
}

// Pin one read transaction so frequent commits cannot restart the backup between steps.
// Only the copy in the session's private directory is opened for writing.
bool backupDatabase(const QString& root, const QString& path, const QString& target,
                    const Active& active, QString* error) {
  const QFileInfo source = sourceInfo(root, path);
  if (!source.isFile()) {
    *error = QStringLiteral("日志数据库不可用 %1").arg(path);
    return false;
  }
  for (const auto& suffix : kSqliteSidecars) {
    const QFileInfo sidecar(source.absoluteFilePath() + suffix);
    if (sidecar.isSymLink() || (sidecar.exists() && !sidecar.isFile())) {
      *error = QStringLiteral("日志数据库辅助文件路径无效 %1").arg(path + suffix);
      return false;
    }
  }
  using Database = std::unique_ptr<sqlite3, decltype(&sqlite3_close)>;
  const auto open = [](const QString& name, int flags) {
    sqlite3* db = nullptr;
#ifdef SQLITE_OPEN_NOFOLLOW
    flags |= SQLITE_OPEN_NOFOLLOW;
#endif
    const int result = sqlite3_open_v2(name.toUtf8().constData(), &db, flags, nullptr);
    Database handle(db, sqlite3_close);
    if (result != SQLITE_OK) handle.reset();
    return handle;
  };
  auto input = open(source.absoluteFilePath(), SQLITE_OPEN_READONLY);
  auto output = open(target, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE);
  if (!input || !output) {
    *error = QStringLiteral("无法打开日志数据库或创建车体临时快照 %1").arg(path);
    return false;
  }
  sqlite3_busy_timeout(input.get(), 250);
  if (sqlite3_exec(input.get(), "BEGIN", nullptr, nullptr, nullptr) != SQLITE_OK) {
    *error = QStringLiteral("无法开始读取日志数据库 %1").arg(path);
    return false;
  }
  sqlite3_backup* backup = sqlite3_backup_init(output.get(), "main", input.get(), "main");
  if (!backup) {
    *error = QStringLiteral("无法创建日志数据库快照 %1").arg(path);
    return false;
  }
  QElapsedTimer waiting;
  waiting.start();
  int result = SQLITE_OK;
  while (active->load()) {
    result = sqlite3_backup_step(backup, 128);
    if (result == SQLITE_OK) {
      waiting.restart();
    } else if ((result == SQLITE_BUSY || result == SQLITE_LOCKED) && waiting.elapsed() < 3000) {
      QThread::msleep(20);
    } else {
      break;
    }
  }
  const int finish = sqlite3_backup_finish(backup);
  if (!active->load()) return false;
  if (result != SQLITE_DONE || finish != SQLITE_OK) {
    const int code = finish != SQLITE_OK ? finish : result;
    *error = QStringLiteral("车体日志数据库快照失败 %1（%2）")
                 .arg(path, QString::fromUtf8(sqlite3_errstr(code)));
    return false;
  }
  return true;
}

struct Child {
  QString name;
  bool directory;
  qint64 size;
  qint64 modified;
  bool snapshot = false;
};

bool children(const QString& root, const QString& relative, QVector<Child>* entries) {
  const auto info = sourceInfo(root, relative);
  if (!info.isDir() || !info.isReadable()) return false;
#ifdef Q_OS_LINUX
  const int fd = openSource(root, relative, true);
  if (fd < 0) return false;
  const QDir directory(QStringLiteral("/proc/self/fd/%1").arg(fd));
#else
  const QDir directory(info.absoluteFilePath());
#endif
  const auto items = directory.entryInfoList(QDir::Dirs | QDir::Files | QDir::Hidden |
                                            QDir::NoSymLinks | QDir::NoDotAndDotDot, QDir::Unsorted);
  entries->reserve(items.size());
  for (const QFileInfo& item : items) {
    if (item.isSymLink() || (!item.isDir() && !item.isFile())) continue;
    entries->push_back({item.fileName(), item.isDir(), item.isDir() ? 0 : item.size(),
                        item.lastModified().toMSecsSinceEpoch()});
  }
#ifdef Q_OS_LINUX
  ::close(fd);
#endif
  // Group only verified SQLite databases. Unrelated files ending in -wal are ordinary logs.
  QSet<QString> candidates;
  for (const auto& item : items) {
    const QString name = item.fileName();
    for (const auto& suffix : kSqliteSidecars) {
      if (name.endsWith(suffix)) candidates.insert(name.left(name.size() - suffix.size()));
    }
  }
  if (!candidates.isEmpty()) {
    QSet<QString> merged;
    for (auto& entry : *entries) {
      if (!entry.directory && candidates.contains(entry.name) &&
          sqliteDatabase(root, join(relative, entry.name))) {
        entry.snapshot = true;
        for (const auto& suffix : kSqliteSidecars) merged.insert(entry.name + suffix);
      }
    }
    entries->erase(std::remove_if(entries->begin(), entries->end(), [&](const Child& child) {
      return !child.directory && merged.contains(child.name);
    }), entries->end());
  }
  std::sort(entries->begin(), entries->end(),
            [](const Child& lhs, const Child& rhs) { return lhs.name < rhs.name; });
  return true;
}

struct Entry {
  QString source;
  QString destination;
  bool directory = false;
  Stamp stamp;
  QString snapshot;
};

struct Session {
  QUuid id;
  QVector<Entry> entries;
  qint64 total = 0;
  qint64 offset = 0;
  int fileIndex = 0;
  qint64 fileOffset = 0;
  int maxChunk = 0;
  qint64 touched = 0;
  std::unique_ptr<QTemporaryDir> snapshots;
  QFile file;
};

bool scan(const QString& root, const QString& source, const QString& destination,
          bool directory, bool snapshot, const Active& active, Session* session, QString* error) {
  if (!active->load()) return false;
  if (!validPath(source) || session->entries.size() >= kMaxEntries) {
    *error = QStringLiteral("日志目录超过支持的路径长度、深度或文件数量。");
    return false;
  }
  Entry entry{source, destination, directory, {}, {}};
  if (!directory) {
    if (snapshot) {
      if (!session->snapshots) {
        session->snapshots = std::make_unique<QTemporaryDir>(
            QDir::temp().filePath(QStringLiteral("ant-vehicle-logs-XXXXXX")));
      }
      if (!session->snapshots->isValid()) {
        *error = QStringLiteral("无法在车体创建日志快照目录。");
        return false;
      }
      entry.snapshot = QString::number(session->entries.size());
      if (!backupDatabase(root, source, session->snapshots->filePath(entry.snapshot),
                          active, error)) return false;
    }
    if (!fileStamp(snapshot ? session->snapshots->path() : root,
                   snapshot ? entry.snapshot : source, &entry.stamp)) {
      *error = QStringLiteral("无法读取车体日志 %1").arg(source);
      return false;
    }
    if (entry.stamp.size < 0 ||
        entry.stamp.size > std::numeric_limits<qint64>::max() - session->total) {
      *error = QStringLiteral("车体日志总大小超出范围。");
      return false;
    }
    session->total += entry.stamp.size;
  }
  if (!destination.isEmpty()) session->entries.push_back(std::move(entry));
  if (!directory) return true;

  QVector<Child> items;
  if (!children(root, source, &items)) {
    *error = QStringLiteral("无法读取车体日志目录 %1").arg(source);
    return false;
  }
  for (const Child& item : items) {
    if (!scan(root, join(source, item.name), join(destination, item.name), item.directory,
              item.snapshot, active, session, error)) return false;
  }
  return true;
}

bool readChunk(const QString& root, Session* session, char* output, int count, QString* error) {
  while (count > 0) {
    if (session->fileIndex >= session->entries.size()) return false;
    const Entry& entry = session->entries.at(session->fileIndex);
    if (entry.directory || entry.stamp.size == 0) {
      ++session->fileIndex;
      continue;
    }
    const int length = static_cast<int>(qMin<qint64>(count, entry.stamp.size - session->fileOffset));
    Stamp current;
    QFile* file = session->file.isOpen() ? nullptr : &session->file;
    const bool snapshot = !entry.snapshot.isEmpty();
    const QString& fileName = snapshot ? entry.snapshot : entry.source;
    const QString fileRoot = snapshot ? session->snapshots->path() : root;
    if (!fileStamp(fileRoot, fileName, &current, file) || !matches(current, entry.stamp) ||
        session->file.read(output, length) != length ||
        !fileStamp(fileRoot, fileName, &current) || !matches(current, entry.stamp)) {
      *error = QStringLiteral("车体日志已替换、截断或无法读取 %1").arg(entry.source);
      return false;
    }
    output += length;
    count -= length;
    session->fileOffset += length;
    if (session->fileOffset == entry.stamp.size) {
      session->file.close();
      session->fileOffset = 0;
      ++session->fileIndex;
    }
  }
  return true;
}

}  // namespace

class Service::Impl {
 public:
  Impl() {
    pool.setMaxThreadCount(1);
    expiry.setInterval(30000);
    QObject::connect(&expiry, &QTimer::timeout, &expiry, [this] {
      if (pending.load() < kMaxJobs) {
        pool.start(new Task([this] {
          const qint64 cutoff = QDateTime::currentMSecsSinceEpoch() - kSessionIdleMs;
          for (auto it = sessions.begin(); it != sessions.end();) {
            if (it->second->touched < cutoff) it = sessions.erase(it);
            else ++it;
          }
        }));
      }
    });
  }

  void handle(quint64 connection, const QString& rootPath, const QJsonObject& request,
              int limit, const Active& active, const Active& preparing, const Send& send) {
    const QString action = request.value(QStringLiteral("action")).toString();
    const QString token = request.value(QStringLiteral("id")).toString();
    const QUuid transfer(token);
    const int id = request.value(QStringLiteral("request")).toInt();
    if (transfer.isNull() || id <= 0) return;
    QJsonObject reply{{QStringLiteral("id"), token}, {QStringLiteral("request"), id},
                      {QStringLiteral("ok"), true}};
    const auto fail = [&](const QString& error) {
      reply.insert(QStringLiteral("ok"), false);
      reply.insert(QStringLiteral("error"), error);
      if (active->load()) send(controlFrame(reply));
    };
    auto existing = sessions.find(connection);

    if (action == QLatin1String("cancel")) {
      if (existing != sessions.end() && existing->second->id == transfer) sessions.erase(existing);
      return;
    }
    if (rootPath.isEmpty() || limit < 1024) {
      fail(QStringLiteral("车体日志目录未配置或文件通道单帧上限过小。"));
      return;
    }

    if (action == QLatin1String("list") || action == QLatin1String("begin")) {
      const auto pathValue = request.value(QStringLiteral("path"));
      const QString path = pathValue.toString();
      const QFileInfo info = pathValue.isString() ? sourceInfo(rootPath, path) : QFileInfo();
      if (!info.isDir() && !info.isFile()) {
        fail(QStringLiteral("车体日志路径不存在或不可访问。"));
        return;
      }
      if (action == QLatin1String("list")) {
        list(rootPath, path, limit, request, reply, active, send, fail);
        return;
      }

      if (existing != sessions.end() || sessions.size() >= kMaxSessions) {
        fail(QStringLiteral("车体日志服务忙，请稍后重试。"));
        return;
      }
      auto session = std::make_unique<Session>();
      session->id = transfer;
      session->maxChunk = qMin(kMaxChunk, limit - kDataHeaderBytes);
      QString error;
      const bool directory = info.isDir();
      if (!scan(rootPath, path, directory ? QString() : info.fileName(), directory,
                !directory && activeDatabase(rootPath, path), preparing, session.get(), &error)) {
        if (preparing->load()) fail(error);
        return;
      }
      reply.insert(QStringLiteral("directory"), directory);
      reply.insert(QStringLiteral("name"), path.isEmpty() ? QStringLiteral("车体日志") : info.fileName());
      reply.insert(QStringLiteral("total"), QString::number(session->total));
      reply.insert(QStringLiteral("count"), session->entries.size());
      reply.insert(QStringLiteral("chunk"), session->maxChunk);
      session->touched = QDateTime::currentMSecsSinceEpoch();
      if (active->load() && preparing->load() && send(controlFrame(reply))) {
        sessions.emplace(connection, std::move(session));
      }
      return;
    }

    if (existing == sessions.end() || existing->second->id != transfer) {
      fail(QStringLiteral("车体日志会话已结束，请重新接收。"));
      return;
    }
    Session& session = *existing->second;
    session.touched = QDateTime::currentMSecsSinceEpoch();
    if (action == QLatin1String("manifest")) {
      const int start = request.value(QStringLiteral("index")).toInt(-1);
      if (start < 0 || start >= session.entries.size()) {
        fail(QStringLiteral("车体日志清单页无效。"));
        return;
      }
      QJsonArray entries;
      int used = 256;
      int cursor = start;
      for (; cursor < session.entries.size() && entries.size() < 256; ++cursor) {
        const Entry& entry = session.entries.at(cursor);
        const QJsonObject item{{QStringLiteral("path"), entry.destination},
                               {QStringLiteral("directory"), entry.directory},
                               {QStringLiteral("size"), QString::number(entry.stamp.size)}};
        if (!appendEntry(&entries, item, limit, &used)) break;
      }
      if (cursor == start) {
        fail(QStringLiteral("日志文件名超过文件通道单帧上限。"));
        return;
      }
      reply.insert(QStringLiteral("entries"), entries);
      reply.insert(QStringLiteral("next"), cursor);
      if (active->load()) send(controlFrame(reply));
      return;
    }
    if (action == QLatin1String("read")) {
      bool ok = false;
      const qint64 offset = request.value(QStringLiteral("offset")).toString().toLongLong(&ok);
      const int length = request.value(QStringLiteral("length")).toInt();
      if (!ok || offset != session.offset || length <= 0 ||
          length > qMin(session.maxChunk, limit - kDataHeaderBytes) ||
          length > session.total - session.offset) {
        fail(QStringLiteral("车体日志分块范围无效。"));
        return;
      }
      QByteArray data(kDataHeaderBytes + length, Qt::Uninitialized);
      data.replace(0, 5, QByteArrayLiteral("VLG1D"));
      data.replace(5, 16, transfer.toRfc4122());
      qToBigEndian<quint32>(static_cast<quint32>(id), data.data() + 21);
      qToBigEndian<quint64>(static_cast<quint64>(offset), data.data() + 25);
      QString error;
      if (!readChunk(rootPath, &session, data.data() + kDataHeaderBytes, length, &error)) {
        sessions.erase(existing);
        fail(error.isEmpty() ? QStringLiteral("车体日志数据不完整。") : error);
        return;
      }
      session.offset += length;
      if (!active->load() || !send(data)) sessions.erase(existing);
      return;
    }
    if (action == QLatin1String("finish") && session.offset == session.total) {
      sessions.erase(existing);
      if (active->load()) send(controlFrame(reply));
      return;
    }
    fail(QStringLiteral("车体日志请求无效。"));
  }

  static bool appendEntry(QJsonArray* entries, const QJsonObject& entry, int limit, int* used) {
    const int bytes = QJsonDocument(entry).toJson(QJsonDocument::Compact).size() + 1;
    if (*used + bytes > limit) return false;
    entries->append(entry);
    *used += bytes;
    return true;
  }

  static void list(const QString& root, const QString& path, int limit, const QJsonObject& request,
                   QJsonObject reply, const Active& active, const Send& send,
                   const std::function<void(const QString&)>& fail) {
    QVector<Child> items;
    if (!children(root, path, &items)) {
      fail(QStringLiteral("无法读取车体日志目录。"));
      return;
    }
    const QString after = request.value(QStringLiteral("after")).toString();
    QJsonArray entries;
    int used = 256;
    bool more = false;
    QString last;
    for (const Child& item : items) {
      if (!active->load()) return;
      if (item.name <= after) continue;
      const QJsonObject entry{{QStringLiteral("name"), item.name},
                              {QStringLiteral("directory"), item.directory},
                              {QStringLiteral("size"), QString::number(item.size)},
                              {QStringLiteral("mtime"), QString::number(item.modified)}};
      // Leave space for the cursor, which may contain escaped characters.
      if (entries.size() >= 512 || !appendEntry(&entries, entry, limit - 256, &used)) {
        more = true;
        break;
      }
      last = item.name;
    }
    if (more && entries.isEmpty()) {
      fail(QStringLiteral("日志目录项超过文件通道单帧上限。"));
      return;
    }
    reply.insert(QStringLiteral("entries"), entries);
    if (more) reply.insert(QStringLiteral("after"), last);
    const QByteArray frame = controlFrame(reply);
    if (frame.size() <= limit) send(frame);
    else fail(QStringLiteral("日志目录页超过文件通道单帧上限。"));
  }

  QString root;
  QHash<quint64, Connection> connections;
  std::atomic<int> pending{0};
  std::map<quint64, std::unique_ptr<Session>> sessions;
  QThreadPool pool;
  QTimer expiry;
};

Service::Service() : impl_(new Impl) {}
Service::~Service() { stop(); }

void Service::setRoot(const QString& path) {
  const QString expanded = path.startsWith(QLatin1String("~/"))
                               ? QDir::home().filePath(path.mid(2)) : path;
  const QFileInfo info(expanded);
  const QString root = !expanded.isEmpty() && QDir::isAbsolutePath(expanded) &&
                               info.isDir() && info.isReadable()
                           ? info.canonicalFilePath() : QString();
  if (impl_->root == root) return;
  for (auto& connection : impl_->connections) connection.close();
  impl_->connections.clear();
  impl_->pool.start(new Task([this] { impl_->sessions.clear(); }));
  impl_->root = root;
  if (ready()) impl_->expiry.start();
  else impl_->expiry.stop();
}

bool Service::ready() const { return !impl_->root.isEmpty(); }

void Service::request(quint64 connection, const QByteArray& frame, int frameLimit, Send send) {
  if (!frame.startsWith("VLG1J") || frame.size() > 16384) return;
  const auto request = QJsonDocument::fromJson(frame.mid(5)).object();
  const int limit = qMin(frameLimit, request.value(QStringLiteral("max_body")).toInt());
  if (request.isEmpty()) return;
  auto& state = impl_->connections[connection];
  const QString action = request.value(QStringLiteral("action")).toString();
  const QUuid id(request.value(QStringLiteral("id")).toString());
  if (action == QLatin1String("cancel")) {
    if (state.downloadId != id || !state.preparing) return;
    state.preparing->store(false);
    state.preparing.reset();
  } else if (impl_->pending.load() >= kMaxJobs) {
    send(controlFrame({{QStringLiteral("id"), request.value(QStringLiteral("id"))},
                       {QStringLiteral("request"), request.value(QStringLiteral("request"))},
                       {QStringLiteral("ok"), false},
                       {QStringLiteral("error"), QStringLiteral("车体日志服务忙，请稍后重试。")}}));
    return;
  }
  Active preparing;
  if (action == QLatin1String("begin")) {
    if (state.preparing) state.preparing->store(false);
    state.downloadId = id;
    state.preparing = std::make_shared<std::atomic<bool>>(true);
    preparing = state.preparing;
  }
  impl_->pending.fetch_add(1);
  const QString root = impl_->root;
  impl_->pool.start(new Task([this, connection, root, request, limit, active = state.alive,
                              preparing, send = std::move(send)] {
    if (active->load()) impl_->handle(connection, root, request, limit, active, preparing, send);
    impl_->pending.fetch_sub(1);
  }));
}

void Service::disconnected(quint64 connection) {
  const auto it = impl_->connections.find(connection);
  if (it == impl_->connections.end()) return;
  it->close();
  impl_->connections.erase(it);
  impl_->pool.start(new Task([this, connection] { impl_->sessions.erase(connection); }));
}

void Service::stop() {
  impl_->expiry.stop();
  for (auto& connection : impl_->connections) connection.close();
  impl_->connections.clear();
  impl_->pool.waitForDone();
  impl_->sessions.clear();
  impl_->root.clear();
}

}  // namespace ant_vehicle_logs

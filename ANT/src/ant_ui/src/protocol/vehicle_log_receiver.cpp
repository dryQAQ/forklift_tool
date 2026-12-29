#include "ant_ui/protocol/vehicle_log_receiver.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQueue>
#include <QStorageInfo>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>
#include <QVector>
#include <QtEndian>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#elif defined(Q_OS_LINUX)
#include <cerrno>
#include <fcntl.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

#include "ant_ui/protocol/protocol_config.h"
#include "ant_ui/protocol/vehicle_client.h"

namespace ant_ui {
namespace protocol {
namespace {

constexpr int kDataHeaderBytes = 33;
constexpr int kMaxChunkBytes = 512 * 1024;
constexpr int kWindow = 8;
constexpr int kMaxEntries = 100000;

bool localName(const QString& name)
{
  if (name.isEmpty() || name == QLatin1String(".") || name == QLatin1String("..") ||
      name.contains(QLatin1Char('/')) || name.contains(QLatin1Char('\\')) ||
      name.contains(QChar(0)) || QDir::isAbsolutePath(name))
  {
    return false;
  }
#ifdef Q_OS_WIN
  if (name.size() > 255 || name.endsWith(QLatin1Char('.')) || name.endsWith(QLatin1Char(' ')))
  {
    return false;
  }
  for (const QChar ch : name)
  {
    if (ch.unicode() < 32 || QStringLiteral("<>:\"|?*").contains(ch)) return false;
  }
  const QString stem = name.section(QLatin1Char('.'), 0, 0).trimmed().toUpper();
  if (stem == QLatin1String("CON") || stem == QLatin1String("PRN") ||
      stem == QLatin1String("AUX") || stem == QLatin1String("NUL") ||
      stem == QLatin1String("CONIN$") || stem == QLatin1String("CONOUT$"))
  {
    return false;
  }
  if (stem.size() == 4 && (stem.startsWith(QLatin1String("COM")) || stem.startsWith(QLatin1String("LPT"))) &&
      QStringLiteral("0123456789¹²³").contains(stem.at(3)))
  {
    return false;
  }
#endif
  return true;
}

QString localPathKey(const QString& path)
{
#ifdef Q_OS_WIN
  return path.toCaseFolded();
#else
  return path;
#endif
}

bool renameNew(const QString& source, const QString& target, bool directory)
{
#ifdef Q_OS_WIN
  Q_UNUSED(directory);
  const auto native = [](const QString& path) {
    const QString windows = QDir::toNativeSeparators(path);
    return windows.startsWith(QStringLiteral("\\\\"))
               ? QStringLiteral("\\\\?\\UNC\\") + windows.mid(2)
               : QStringLiteral("\\\\?\\") + windows;
  };
  const auto from = native(source);
  const auto to = native(target);
  return MoveFileW(reinterpret_cast<LPCWSTR>(from.utf16()),
                   reinterpret_cast<LPCWSTR>(to.utf16())) != FALSE;
#elif defined(Q_OS_LINUX) && defined(SYS_renameat2)
  if (::syscall(SYS_renameat2, AT_FDCWD, QFile::encodeName(source).constData(),
                AT_FDCWD, QFile::encodeName(target).constData(), 1 /* RENAME_NOREPLACE */) == 0)
  {
    return true;
  }
  if (errno != ENOSYS && errno != EINVAL && errno != EOPNOTSUPP) return false;
#endif
  return directory ? QDir().rename(source, target) : QFile::rename(source, target);
}

bool sizeValue(const QJsonValue& value, qint64* size)
{
  bool ok = false;
  *size = value.toString().toLongLong(&ok);
  return ok && *size >= 0;
}

struct Entry
{
  QString path;
  qint64 size;
  bool directory;
};

struct Chunk
{
  int request;
  qint64 offset;
  int length;
};

}  // namespace

class VehicleLogReceiver::Worker final : public QObject
{
 public:
  Worker(VehicleLogReceiver* owner, VehicleClient* client)
    : owner_(owner), client_(client), timer_(new QTimer(this)),
      pace_(new QTimer(this)),
      frameLimit_(static_cast<int>(ProtocolConfig::instance().fileBodyBytes())),
      bytesPerMs_(ProtocolConfig::instance().vehicleLogRateMiB() * (1024.0 * 1024.0 / 1000.0))
  {
    output_.setParent(this);
    pace_->setSingleShot(true);
    pace_->setTimerType(Qt::PreciseTimer);
    QObject::connect(pace_, &QTimer::timeout, this, [this] {
      if (phase_ == Phase::Read) fillWindow();
    });
    timer_->setInterval(250);
    QObject::connect(timer_, &QTimer::timeout, this, [this] {
      if (cancelRequested_.load())
      {
        fail({});
      }
      else if (client_->vehicleLogConnection() != connection_)
      {
        fail(QStringLiteral("车体文件连接已断开或切换。"));
      }
      else if (responseTime_.elapsed() > (phase_ == Phase::Begin ? 120000 : 15000))
      {
        fail(QStringLiteral("等待车体日志响应超时。"));
      }
    });
  }

  void list(quint64 generation, quint64 connection, const QString& path)
  {
    reset();
    listGeneration_ = generation;
    source_ = path;
    beginOperation(connection, Phase::List);
    requestList({});
  }

  void abandonList()
  {
    if (phase_ == Phase::List) reset();
  }

  void start(quint64 connection, const QString& path, const QString& destination)
  {
    reset();
    source_ = path;
    destination_ = destination;
    beginOperation(connection, Phase::Begin);
    sendControl(QStringLiteral("begin"), {{QStringLiteral("path"), source_}});
  }

  void markCanceled() { cancelRequested_.store(true); }

  void cancel()
  {
    if (phase_ != Phase::Idle && phase_ != Phase::List) fail({});
  }

  void receive(quint64 connection, const QByteArray& data)
  {
    if (phase_ == Phase::Idle || connection != connection_) return;
    if (cancelRequested_.load())
    {
      fail({});
      return;
    }
    if (client_->vehicleLogConnection() != connection_)
    {
      fail(QStringLiteral("车体文件连接已断开或切换。"));
      return;
    }
    if (data.startsWith("VLG1D") && data.size() >= kDataHeaderBytes)
    {
      if (data.mid(5, 16) == binaryId_) receiveChunk(data);
      return;
    }
    if (!data.startsWith("VLG1J")) return;
    const QJsonObject reply = QJsonDocument::fromJson(data.mid(5)).object();
    if (reply.value(QStringLiteral("id")).toString() != id_) return;
    const int request = reply.value(QStringLiteral("request")).toInt();
    if (phase_ == Phase::Read)
    {
      if (std::any_of(pending_.cbegin(), pending_.cend(), [request](const Chunk& chunk) {
            return chunk.request == request;
          }))
      {
        fail(reply.value(QStringLiteral("error")).toString(QStringLiteral("车体日志数据无效。")));
      }
      return;
    }
    if (request != controlRequest_) return;
    if (!reply.value(QStringLiteral("ok")).toBool())
    {
      fail(reply.value(QStringLiteral("error")).toString(QStringLiteral("车体日志请求失败。")));
      return;
    }
    responseTime_.restart();
    switch (phase_)
    {
      case Phase::List: receiveList(reply); break;
      case Phase::Begin: receiveBegin(reply); break;
      case Phase::Manifest: receiveManifest(reply); break;
      case Phase::Finish: publish(); break;
      default: break;
    }
  }

 private:
  enum class Phase { Idle, List, Begin, Manifest, Read, Finish };

  void beginOperation(quint64 connection, Phase phase)
  {
    connection_ = connection;
    phase_ = phase;
    const QUuid uuid = QUuid::createUuid();
    id_ = uuid.toString(QUuid::WithoutBraces);
    binaryId_ = uuid.toRfc4122();
    responseTime_.start();
    timer_->start();
  }

  bool send(const QString& action, int request, QJsonObject body = {})
  {
    body.insert(QStringLiteral("action"), action);
    body.insert(QStringLiteral("id"), id_);
    body.insert(QStringLiteral("request"), request);
    body.insert(QStringLiteral("max_body"), frameLimit_);
    return client_->sendVehicleLogFrame(
        connection_, QByteArrayLiteral("VLG1J") + QJsonDocument(body).toJson(QJsonDocument::Compact));
  }

  void sendControl(const QString& action, const QJsonObject& body = {})
  {
    controlRequest_ = ++nextRequest_;
    responseTime_.restart();
    if (!send(action, controlRequest_, body))
    {
      fail(QStringLiteral("无法发送请求，车体文件连接已断开或切换。"));
    }
  }

  void requestList(const QString& after)
  {
    listCursor_ = after;
    sendControl(QStringLiteral("list"), {{QStringLiteral("path"), source_},
                                         {QStringLiteral("after"), after}});
  }

  void receiveList(const QJsonObject& reply)
  {
    const QJsonArray entries = reply.value(QStringLiteral("entries")).toArray();
    QString previous = listCursor_;
    for (const auto& value : entries)
    {
      const QJsonObject item = value.toObject();
      const QString name = item.value(QStringLiteral("name")).toString();
      qint64 size = 0;
      if (name <= previous || name == QLatin1String(".") || name == QLatin1String("..") ||
          name.contains(QLatin1Char('/')) || name.contains(QLatin1Char('\\')) ||
          !sizeValue(item.value(QStringLiteral("size")), &size) || listing_.size() >= kMaxEntries)
      {
        fail(QStringLiteral("车体日志目录项无效或超过数量上限。"));
        return;
      }
      const QString path = source_.isEmpty() ? name : source_ + QLatin1Char('/') + name;
      listing_.push_back({path, item.value(QStringLiteral("directory")).toBool(), size,
                          QDateTime::fromMSecsSinceEpoch(item.value(QStringLiteral("mtime")).toString().toLongLong()), {}});
      previous = name;
    }
    const QString cursor = reply.value(QStringLiteral("after")).toString();
    if (!cursor.isEmpty())
    {
      if (cursor != previous || cursor <= listCursor_)
      {
        fail(QStringLiteral("车体日志目录分页无效。"));
        return;
      }
      requestList(cursor);
      return;
    }
    finishList(true, {});
  }

  void receiveBegin(const QJsonObject& reply)
  {
    directory_ = reply.value(QStringLiteral("directory")).toBool();
    name_ = reply.value(QStringLiteral("name")).toString();
    expectedEntries_ = reply.value(QStringLiteral("count")).toInt(-1);
    chunkBytes_ = reply.value(QStringLiteral("chunk")).toInt();
    if (!localName(name_) || expectedEntries_ < 0 || expectedEntries_ > kMaxEntries ||
        (!directory_ && expectedEntries_ != 1) || chunkBytes_ <= 0 ||
        chunkBytes_ > qMin(kMaxChunkBytes, frameLimit_ - kDataHeaderBytes) ||
        !sizeValue(reply.value(QStringLiteral("total")), &total_))
    {
      fail(QStringLiteral("车体日志清单或本机文件名无效。"));
      return;
    }
    destination_ = QFileInfo(destination_).canonicalFilePath();
    const QStorageInfo disk(destination_);
    if (destination_.isEmpty() || !QFileInfo(destination_).isDir() ||
        !disk.isValid() || !disk.isReady() || disk.isReadOnly())
    {
      fail(QStringLiteral("本机保存位置不可用。"));
      return;
    }
    if (disk.bytesAvailable() < total_)
    {
      fail(QStringLiteral("本机保存位置的可用空间不足。"));
      return;
    }
    phase_ = Phase::Manifest;
    entries_.reserve(expectedEntries_);
    requestManifest();
  }

  void requestManifest()
  {
    if (entries_.size() == expectedEntries_)
    {
      if (manifestBytes_ != total_)
      {
        fail(QStringLiteral("车体日志清单大小与传输大小不符。"));
        return;
      }
      pathTypes_.clear();
      staging_ = std::make_unique<QTemporaryDir>(QDir(destination_).filePath(
          QStringLiteral(".ant-vehicle-logs-XXXXXX")));
      if (!staging_->isValid())
      {
        fail(QStringLiteral("无法在本机保存位置创建临时目录。"));
        return;
      }
      payload_ = staging_->filePath(QStringLiteral("payload"));
      if (directory_ && !QDir().mkdir(payload_))
      {
        fail(QStringLiteral("无法创建本机日志目录。"));
        return;
      }
      phase_ = Phase::Read;
      transferTime_.start();
      progressTime_.start();
      pacingTime_.start();
      sendCredit_ = chunkBytes_ * kWindow;
      postProgress();
      fillWindow();
      return;
    }
    sendControl(QStringLiteral("manifest"), {{QStringLiteral("index"), entries_.size()}});
  }

  void receiveManifest(const QJsonObject& reply)
  {
    const QJsonArray page = reply.value(QStringLiteral("entries")).toArray();
    if (page.isEmpty() || page.size() > expectedEntries_ - entries_.size() ||
        reply.value(QStringLiteral("next")).toInt(-1) != entries_.size() + page.size())
    {
      fail(QStringLiteral("车体日志清单分页无效。"));
      return;
    }
    for (const auto& value : page)
    {
      const QJsonObject item = value.toObject();
      const QString path = item.value(QStringLiteral("path")).toString();
      const bool directory = item.value(QStringLiteral("directory")).toBool();
      qint64 size = 0;
      const QString key = localPathKey(path);
      const int slash = path.lastIndexOf(QLatin1Char('/'));
      const QString parent = slash < 0 ? QString() : key.left(key.lastIndexOf(QLatin1Char('/')));
      if (path.toUtf8().size() > 2048 || !localName(path.mid(slash + 1)) ||
          (!parent.isEmpty() && !pathTypes_.value(parent)) ||
          (slash >= 0 && parent.isEmpty()) || pathTypes_.contains(key) ||
          (!directory_ && (directory || path != name_)) ||
          !sizeValue(item.value(QStringLiteral("size")), &size) ||
          (directory && size != 0) || size > total_ - manifestBytes_)
      {
        fail(QStringLiteral("无法在本机安全保存日志路径或存在名称冲突\n%1").arg(path));
        return;
      }
      pathTypes_.insert(key, directory);
      manifestBytes_ += size;
      entries_.push_back({path, size, directory});
    }
    requestManifest();
  }

  void fillWindow()
  {
    if (cancelRequested_.load())
    {
      fail({});
      return;
    }
    if (saved_ == total_ && pending_.isEmpty())
    {
      if (!writeData(nullptr, 0)) return;
      phase_ = Phase::Finish;
      sendControl(QStringLiteral("finish"));
      return;
    }
    const double elapsedMs = pacingTime_.nsecsElapsed() / 1000000.0;
    pacingTime_.restart();
    sendCredit_ = qMin<double>(chunkBytes_ * kWindow, sendCredit_ + elapsedMs * bytesPerMs_);
    while (pending_.size() < kWindow && requested_ < total_)
    {
      const int length = static_cast<int>(qMin<qint64>(chunkBytes_, total_ - requested_));
      if (sendCredit_ < length)
      {
        pace_->start(qMax(1, static_cast<int>(std::ceil((length - sendCredit_) / bytesPerMs_))));
        return;
      }
      const int request = ++nextRequest_;
      if (!send(QStringLiteral("read"), request,
                {{QStringLiteral("offset"), QString::number(requested_)},
                 {QStringLiteral("length"), length}}))
      {
        fail(QStringLiteral("文件通道已断开，无法继续接收车体日志。"));
        return;
      }
      pending_.enqueue({request, requested_, length});
      requested_ += length;
      sendCredit_ -= length;
    }
  }

  void receiveChunk(const QByteArray& data)
  {
    if (phase_ != Phase::Read || pending_.isEmpty()) return;
    const Chunk chunk = pending_.head();
    if (qFromBigEndian<quint32>(data.constData() + 21) != static_cast<quint32>(chunk.request) ||
        qFromBigEndian<quint64>(data.constData() + 25) != static_cast<quint64>(chunk.offset) ||
        data.size() != kDataHeaderBytes + chunk.length)
    {
      fail(QStringLiteral("车体日志分块编号、偏移或大小不符。"));
      return;
    }
    if (!writeData(data.constData() + kDataHeaderBytes, chunk.length)) return;
    pending_.dequeue();
    saved_ += chunk.length;
    responseTime_.restart();
    if (progressTime_.elapsed() >= 250 || saved_ == total_)
    {
      postProgress();
      progressTime_.restart();
    }
    fillWindow();
  }

  bool writeData(const char* bytes, int count)
  {
    while (entryIndex_ < entries_.size())
    {
      if (cancelRequested_.load())
      {
        fail({});
        return false;
      }
      const Entry& entry = entries_.at(entryIndex_);
      const QString path = directory_ ? QDir(payload_).filePath(entry.path) : payload_;
      if (entry.directory)
      {
        if (!QDir().mkdir(path))
        {
          fail(QStringLiteral("无法创建本机日志目录\n%1").arg(entry.path));
          return false;
        }
        ++entryIndex_;
        continue;
      }
      if (count == 0 && entry.size != 0) break;
      if (!output_.isOpen())
      {
        output_.setFileName(path);
        if (!output_.open(QIODevice::WriteOnly | QIODevice::NewOnly))
        {
          fail(QStringLiteral("无法创建本机日志文件\n%1\n%2").arg(entry.path, output_.errorString()));
          return false;
        }
      }
      const int length = static_cast<int>(qMin<qint64>(count, entry.size - entryOffset_));
      if (length > 0)
      {
        if (output_.write(bytes, length) != length)
        {
          fail(QStringLiteral("写入本机日志失败\n%1\n%2").arg(entry.path, output_.errorString()));
          return false;
        }
        bytes += length;
        entryOffset_ += length;
        count -= length;
      }
      if (entryOffset_ != entry.size) break;
      if (!output_.flush())
      {
        fail(QStringLiteral("保存本机日志失败\n%1\n%2").arg(entry.path, output_.errorString()));
        return false;
      }
      output_.close();
      entryOffset_ = 0;
      ++entryIndex_;
    }
    if (count != 0 || (bytes == nullptr && entryIndex_ != entries_.size()))
    {
      fail(QStringLiteral("接收的数据与车体日志清单不符。"));
      return false;
    }
    return true;
  }

  void publish()
  {
    const QFileInfo info(name_);
    const QString extension = directory_ || info.suffix().isEmpty()
                                  ? QString() : QLatin1Char('.') + info.suffix();
    const QString base = name_.left(name_.size() - extension.size());
    for (int number = 0; number < 10000; ++number)
    {
      if (cancelRequested_.load() || client_->vehicleLogConnection() != connection_)
      {
        fail(cancelRequested_.load() ? QString() : QStringLiteral("车体文件连接已断开或切换。"));
        return;
      }
      const QString name = number == 0 ? name_
                                      : QStringLiteral("%1 (%2)%3").arg(base).arg(number).arg(extension);
      const QString target = QDir(destination_).filePath(name);
      const QFileInfo previous(target);
      if (previous.exists() || previous.isSymLink()) continue;
      if (renameNew(payload_, target, directory_))
      {
        reset();
        QMetaObject::invokeMethod(owner_, [owner = owner_, target] { emit owner->finished(target, {}); },
                                  Qt::QueuedConnection);
        return;
      }
      const QFileInfo current(target);
      if (!current.exists() && !current.isSymLink()) break;
    }
    fail(QStringLiteral("无法将接收的日志保存到所选位置。"));
  }

  void postProgress()
  {
    const qint64 bytes = saved_;
    const qint64 total = total_;
    const double rate = bytes * 1000.0 / qMax<qint64>(1, transferTime_.elapsed());
    QMetaObject::invokeMethod(owner_, [owner = owner_, bytes, total, rate] {
      emit owner->progress(bytes, total, rate);
    }, Qt::QueuedConnection);
  }

  void finishList(bool ok, const QString& error)
  {
    const quint64 generation = listGeneration_;
    const auto entries = std::move(listing_);
    reset();
    QMetaObject::invokeMethod(owner_, [owner = owner_, generation, ok, entries, error] {
      if (generation != owner->listGeneration_ || !owner->listCallback_) return;
      auto callback = std::move(owner->listCallback_);
      owner->listCallback_ = {};
      callback(ok, entries, error);
    }, Qt::QueuedConnection);
  }

  void fail(QString error)
  {
    if (phase_ == Phase::Idle) return;
    if (phase_ == Phase::List)
    {
      finishList(false, error);
      return;
    }
    send(QStringLiteral("cancel"), ++nextRequest_);
    output_.close();
    if (staging_ && staging_->isValid() && !staging_->remove())
    {
      if (!error.isEmpty()) error += QLatin1Char('\n');
      error += QStringLiteral("无法清理本次接收的临时目录\n%1").arg(staging_->path());
    }
    reset();
    QMetaObject::invokeMethod(owner_, [owner = owner_, error] { emit owner->finished({}, error); },
                              Qt::QueuedConnection);
  }

  void reset()
  {
    timer_->stop();
    pace_->stop();
    output_.close();
    staging_.reset();
    phase_ = Phase::Idle;
    cancelRequested_.store(false);
    entries_.clear();
    pathTypes_.clear();
    listing_.clear();
    pending_.clear();
    nextRequest_ = controlRequest_ = expectedEntries_ = entryIndex_ = 0;
    total_ = requested_ = saved_ = entryOffset_ = manifestBytes_ = 0;
  }

  VehicleLogReceiver* owner_;
  VehicleClient* client_;
  QTimer* timer_;
  QTimer* pace_;
  const int frameLimit_;
  const double bytesPerMs_;
  double sendCredit_ = 0;
  std::atomic<bool> cancelRequested_{false};
  Phase phase_ = Phase::Idle;
  quint64 connection_ = 0;
  quint64 listGeneration_ = 0;
  QString id_, source_, destination_, listCursor_, name_, payload_;
  QByteArray binaryId_;
  int nextRequest_ = 0;
  int controlRequest_ = 0;
  int expectedEntries_ = 0;
  int entryIndex_ = 0;
  int chunkBytes_ = 0;
  bool directory_ = false;
  qint64 total_ = 0;
  qint64 manifestBytes_ = 0;
  qint64 requested_ = 0;
  qint64 saved_ = 0;
  qint64 entryOffset_ = 0;
  QList<view::FileEntry> listing_;
  QVector<Entry> entries_;
  QHash<QString, bool> pathTypes_;
  QQueue<Chunk> pending_;
  QFile output_;
  std::unique_ptr<QTemporaryDir> staging_;
  QElapsedTimer responseTime_, progressTime_, transferTime_, pacingTime_;
};

VehicleLogReceiver::VehicleLogReceiver(VehicleClient* client, QObject* parent)
  : QObject(parent), worker_(new Worker(this, client))
{
  worker_->moveToThread(&thread_);
  connect(&thread_, &QThread::finished, worker_, &QObject::deleteLater);
  connect(client, &VehicleClient::vehicleLogFrame, worker_,
          [worker = worker_](quint64 connection, const QByteArray& body) {
            worker->receive(connection, body);
          }, Qt::QueuedConnection);
  thread_.setObjectName(QStringLiteral("vehicle-log-receiver"));
  thread_.start();
}

VehicleLogReceiver::~VehicleLogReceiver()
{
  worker_->markCanceled();
  QMetaObject::invokeMethod(worker_, [worker = worker_] { worker->cancel(); },
                            Qt::BlockingQueuedConnection);
  thread_.quit();
  thread_.wait();
}

void VehicleLogReceiver::list(quint64 connection, const QString& path,
                              view::IRemoteFs::ListCallback callback)
{
  listCallback_ = std::move(callback);
  QMetaObject::invokeMethod(worker_, [worker = worker_, generation = ++listGeneration_, connection, path] {
    worker->list(generation, connection, path);
  }, Qt::QueuedConnection);
}

void VehicleLogReceiver::abandonList()
{
  ++listGeneration_;
  listCallback_ = {};
  QMetaObject::invokeMethod(worker_, [worker = worker_] { worker->abandonList(); },
                            Qt::QueuedConnection);
}

void VehicleLogReceiver::start(quint64 connection, const QString& source, const QString& destination)
{
  QMetaObject::invokeMethod(worker_, [worker = worker_, connection, source, destination] {
    worker->start(connection, source, destination);
  }, Qt::QueuedConnection);
}

void VehicleLogReceiver::cancel()
{
  worker_->markCanceled();
  QMetaObject::invokeMethod(worker_, [worker = worker_] { worker->cancel(); }, Qt::QueuedConnection);
}

}  // namespace protocol
}  // namespace ant_ui

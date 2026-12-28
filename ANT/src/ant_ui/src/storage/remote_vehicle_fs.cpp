#include "ant_ui/storage/remote_vehicle_fs.h"

#include "ant_ui/protocol/error_code.h"
#include "ant_ui/protocol/file_service_client.h"
#include "ant_ui/protocol/frame_codec.h"
#include "ant_ui/protocol/protocol_config.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QEventLoop>
#include <QFileInfo>
#include <QJsonArray>
#include <QMap>
#include <QTimer>

#include <algorithm>

#include "ant_ui/protocol/vehicle_client.h"

namespace ant_ui
{
namespace view
{
namespace
{

/** @brief 单次请求的最大等待（大文件分块会多次请求，单块给 5 s 足够）。 */
constexpr int kDefaultTimeoutMs = 5000;

/** @brief 同步等待的兜底余量：让 FileServiceClient 自己的超时先触发。 */
constexpr int kSyncGuardExtraMs = 200;

QString timeoutError(int timeoutMs)
{
  return QStringLiteral("[%1] 等待车体响应超时（%2 ms）")
      .arg(protocol::errorCodeText(protocol::ErrorCode::Timeout))
      .arg(timeoutMs);
}

QString emptyChunkError()
{
  return protocol::errorCodeMessage(protocol::ErrorCode::FileInterrupted) +
         QStringLiteral(" 文件在读取过程中变化");
}

struct AsyncReadContext : std::enable_shared_from_this<AsyncReadContext>
{
  protocol::FileServiceClient* service{nullptr};
  RemoteVehicleFs::ReadCallback callback;
  QString path;
  int chunkBytes{384 * 1024};
  int window{4};
  int timeoutMs{5000};
  qint64 total{-1};
  qint64 nextOffset{0};
  qint64 requestedUntil{0};
  int inFlight{0};
  bool finished{false};
  QMap<qint64, QByteArray> chunks;
  QByteArray data;

  void start()
  {
    auto self = shared_from_this();
    self->pump();
  }

  void pump()
  {
    if (finished) return;
    // 小文件（如 profile.yaml）只请求首块，得知总长后再并发，避免越界请求
    // 的 bad-offset 在首块之前返回而导致本次读取失败。
    while (inFlight < window && (total < 0 ? requestedUntil == 0 : requestedUntil < total))
    {
      const qint64 offset = requestedUntil;
      requestedUntil += chunkBytes;
      ++inFlight;
      auto self = shared_from_this();
      QJsonObject content;
      content.insert(QStringLiteral("action"), QStringLiteral("read"));
      content.insert(QStringLiteral("path"), path);
      content.insert(QStringLiteral("offset"), static_cast<double>(offset));
      content.insert(QStringLiteral("length"), chunkBytes);
      service->request(content, protocol::Channel::File, timeoutMs,
                       [self, offset](bool ok, const QJsonObject& response,
                                      const QByteArray& binary, const QString& error) {
                         self->onResponse(offset, ok, response, binary, error);
                       });
      if (finished) return;
    }
    if (inFlight == 0 && total >= 0 && nextOffset >= total)
    {
      finish(true, {});
    }
  }

  void onResponse(qint64 offset, bool ok, const QJsonObject& response,
                  const QByteArray& binary, const QString& error)
  {
    if (finished) return;
    --inFlight;
    if (!ok)
    {
      finish(false, error);
      return;
    }

    const qint64 reportedTotal =
        static_cast<qint64>(response.value(QStringLiteral("total")).toDouble(-1));
    if (reportedTotal < 0 || (total >= 0 && reportedTotal != total))
    {
      finish(false, emptyChunkError());
      return;
    }
    total = reportedTotal;

    const QByteArray chunk = binary;
    if (chunk.isEmpty() && (total < 0 || nextOffset < total))
    {
      finish(false, emptyChunkError());
      return;
    }
    chunks.insert(offset, chunk);

    while (chunks.contains(nextOffset))
    {
      const QByteArray piece = chunks.take(nextOffset);
      data.append(piece);
      nextOffset += piece.size();
    }

    if (total >= 0 && nextOffset >= total)
    {
      finish(true, {});
      return;
    }
    pump();
  }

  void finish(bool ok, const QString& error)
  {
    if (finished) return;
    finished = true;
    RemoteVehicleFs::ReadCallback cb = std::move(callback);
    chunks.clear();
    if (cb) cb(ok, ok ? data : QByteArray(), error);
  }
};

struct AsyncWriteContext : std::enable_shared_from_this<AsyncWriteContext>
{
  protocol::FileServiceClient* service{nullptr};
  RemoteVehicleFs::WriteCallback callback;
  QString path;
  QByteArray content;
  QByteArray hash;
  QByteArray expectedHash;
  int chunkBytes{384 * 1024};
  int timeoutMs{5000};
  qint64 offset{0};
  bool finished{false};

  void start()
  {
    sendNext();
  }

  void sendNext()
  {
    if (finished) return;
    if (offset >= content.size() && !content.isEmpty())
    {
      finish(true, {});
      return;
    }

    const QByteArray chunk = content.mid(static_cast<int>(offset), chunkBytes);
    QJsonObject request;
    request.insert(QStringLiteral("action"), QStringLiteral("write"));
    request.insert(QStringLiteral("path"), path);
    request.insert(QStringLiteral("offset"), static_cast<double>(offset));
    request.insert(QStringLiteral("total"), static_cast<double>(content.size()));
    request.insert(QStringLiteral("data"), QString::fromLatin1(chunk.toBase64()));
    request.insert(QStringLiteral("sha256"), QString::fromLatin1(hash.toHex()));
    if (offset == 0 && !expectedHash.isEmpty())
    {
      request.insert(QStringLiteral("expect_sha256"),
                     QString::fromLatin1(expectedHash.toHex()));
    }

    auto self = shared_from_this();
    service->request(request, protocol::Channel::File, timeoutMs,
                     [self, chunk](bool ok, const QJsonObject& response,
                                   const QByteArray& binary, const QString& error) {
                       Q_UNUSED(binary);
                       if (self->finished) return;
                       if (!ok)
                       {
                         self->finish(false, error);
                         return;
                       }
                       self->offset += chunk.size();
                       if (self->content.isEmpty() || self->offset >= self->content.size())
                       {
                         QString verifyError;
                         if (!RemoteVehicleFs::verifyWriteResponse(response, self->hash,
                                                                   &verifyError))
                         {
                           self->finish(false, verifyError);
                           return;
                         }
                         self->finish(true, {});
                         return;
                       }
                       self->sendNext();
                     });
  }

  void finish(bool ok, const QString& error)
  {
    if (finished) return;
    finished = true;
    RemoteVehicleFs::WriteCallback cb = std::move(callback);
    if (cb) cb(ok, error);
  }
};

}  // namespace

RemoteVehicleFs::RemoteVehicleFs(protocol::VehicleClient* client)
  : client_(client), service_(new protocol::FileServiceClient(client))
{
}

RemoteVehicleFs::~RemoteVehicleFs() = default;

void RemoteVehicleFs::deliverDecodedResponse(const QJsonObject& content,
                                             const QByteArray& binary)
{
  if (service_)
  {
    service_->onDecodedResponse(content, binary);
  }
}

void RemoteVehicleFs::listEntriesAsync(const QString& directory, ListCallback callback)
{
  if (!callback) return;
  QJsonObject content;
  content.insert(QStringLiteral("action"), QStringLiteral("list"));
  content.insert(QStringLiteral("path"), directory);

  service_->request(
      content, protocol::Channel::File, protocol::ProtocolConfig::instance().requestTimeoutMs(),
      [this, directory, callback = std::move(callback)](bool ok, const QJsonObject& response,
                                                        const QByteArray& binary,
                                                        const QString& error) {
        Q_UNUSED(binary);
        if (!ok)
        {
          callback(false, {}, error);
          return;
        }
        lastError_.clear();
        callback(true, parseListResponse(response, directory), QString());
      });
}

void RemoteVehicleFs::statAsync(
    const QString& path,
    std::function<void(bool, const FileEntry&, const QString&)> callback)
{
  if (!callback) return;
  QJsonObject content;
  content.insert(QStringLiteral("action"), QStringLiteral("stat"));
  content.insert(QStringLiteral("path"), path);

  service_->request(
      content, protocol::Channel::File, protocol::ProtocolConfig::instance().requestTimeoutMs(),
      [callback = std::move(callback), path](bool ok, const QJsonObject& response,
                                             const QByteArray& binary, const QString& error) {
        Q_UNUSED(binary);
        if (!ok)
        {
          callback(false, {}, error);
          return;
        }
        FileEntry entry;
        entry.path = path;
        entry.isDirectory = response.value(QStringLiteral("dir")).toBool(false);
        entry.size = static_cast<qint64>(response.value(QStringLiteral("size")).toDouble());
        entry.modified = QDateTime::fromMSecsSinceEpoch(
            static_cast<qint64>(response.value(QStringLiteral("mtime_ms")).toDouble()));
        entry.sha256 = response.value(QStringLiteral("sha256")).toString().toLatin1();
        callback(true, entry, QString());
      });
}

void RemoteVehicleFs::readAsync(const QString& path, ReadCallback callback)
{
  if (!callback) return;
  if (path.trimmed().isEmpty())
  {
    callback(false, {},
             protocol::errorCodeMessage(protocol::ErrorCode::FilePath) +
                 QStringLiteral(" 文件路径为空"));
    return;
  }

  auto context = std::make_shared<AsyncReadContext>();
  context->service = service_.get();
  context->callback = std::move(callback);
  context->path = path;
  context->chunkBytes = protocol::ProtocolConfig::instance().fileChunkBytes();
  context->window = protocol::ProtocolConfig::instance().fileWindow();
  context->timeoutMs = protocol::ProtocolConfig::instance().requestTimeoutMs();
  context->start();
}

void RemoteVehicleFs::writeAtomicallyAsync(const QString& path, const QByteArray& content,
                                           const QByteArray& expectedHash,
                                           WriteCallback callback)
{
  if (!callback) return;
  if (path.trimmed().isEmpty())
  {
    callback(false, protocol::errorCodeMessage(protocol::ErrorCode::FilePath) +
                        QStringLiteral(" 文件路径为空"));
    return;
  }

  auto context = std::make_shared<AsyncWriteContext>();
  context->service = service_.get();
  context->callback = std::move(callback);
  context->path = path;
  context->content = content;
  context->expectedHash = expectedHash;
  context->hash = QCryptographicHash::hash(content, QCryptographicHash::Sha256);
  context->chunkBytes = protocol::ProtocolConfig::instance().fileChunkBytes();
  context->timeoutMs = protocol::ProtocolConfig::instance().requestTimeoutMs();
  context->start();
}

QString RemoteVehicleFs::encodeError(const QJsonObject& response)
{
  const QString code = response.value(QStringLiteral("error")).toString();
  const QString message = response.value(QStringLiteral("message")).toString();
  const int numeric = response.value(QStringLiteral("code")).toInt(0);
  const QString prefix = numeric > 0 ? QStringLiteral("[%1] ").arg(protocol::errorCodeText(
                                                             static_cast<std::uint16_t>(numeric)))
                                     : QString();
  if (message.isEmpty())
  {
    return prefix + code;
  }
  return QStringLiteral("%1%2：%3").arg(prefix, code, message);
}

QJsonObject RemoteVehicleFs::request(const QJsonObject& content, int timeoutMs,
                                     QByteArray* binary) const
{
  lastError_.clear();
  if (binary != nullptr)
  {
    binary->clear();
  }

  if (client_ == nullptr)
  {
    lastError_ = QStringLiteral("[%1] 未连接车体")
                     .arg(protocol::errorCodeText(protocol::ErrorCode::Connection));
    return {};
  }

  // 生产路径设置收帧队列后 VehicleClient::frameReceived 不再发射；所有 fs
  // 响应由 FrameDispatcher 解码后经 MainWindow 投递到 deliverDecodedResponse()。
  // 同步等待也必须注册到 FileServiceClient 的请求表，不能再自己监听信号。
  const int effectiveTimeout =
      timeoutMs > 0 ? timeoutMs : protocol::ProtocolConfig::instance().requestTimeoutMs();

  QJsonObject response;
  bool done = false;
  bool timedOut = false;
  QString failure;

  QEventLoop loop;
  QTimer guard;
  guard.setSingleShot(true);
  QObject::connect(&guard, &QTimer::timeout, &loop, [&loop]() { loop.quit(); });
  guard.start(effectiveTimeout + kSyncGuardExtraMs);

  const quint64 token = service_->request(
      content, protocol::Channel::File, effectiveTimeout,
      [&response, &done, &timedOut, &failure, &loop, binary](
          bool ok, const QJsonObject& decoded, const QByteArray& decodedBinary,
          const QString& error) {
        if (done)
        {
          return;
        }
        done = true;
        response = decoded;
        if (binary != nullptr)
        {
          *binary = ok ? decodedBinary : QByteArray();
        }
        if (!ok)
        {
          failure = error;
          timedOut = failure.contains(QStringLiteral("[1005]")) ||
                     failure.contains(QStringLiteral("等待车体响应超时"));
        }
        loop.quit();
      });

  // 未连接/发送失败时 FileServiceClient 会同步回调，此时不必再跑事件循环。
  if (!done)
  {
    loop.exec();
  }
  guard.stop();

  if (!done)
  {
    // 兜底：FileServiceClient 的超时定时器没有触发（事件循环异常等）。
    timedOut = true;
    if (service_ != nullptr)
    {
      service_->cancel(token);
    }
  }

  if (timedOut)
  {
    if (binary != nullptr)
    {
      binary->clear();
    }
    lastError_ = timeoutError(effectiveTimeout);
    return {};
  }

  if (!failure.isEmpty())
  {
    lastError_ = failure;
  }
  else if (!response.value(QStringLiteral("ok")).toBool(false))
  {
    lastError_ = encodeError(response);
  }
  return response;
}

bool RemoteVehicleFs::exists(const QString& path) const
{
  FileEntry entry;
  return stat(path, &entry);
}

bool RemoteVehicleFs::stat(const QString& path, FileEntry* entry) const
{
  QJsonObject content;
  content.insert(QStringLiteral("action"), QStringLiteral("stat"));
  content.insert(QStringLiteral("path"), path);

  const QJsonObject response = request(content, 0);
  if (!response.value(QStringLiteral("ok")).toBool(false))
  {
    return false;
  }

  if (entry != nullptr)
  {
    entry->path = path;
    entry->isDirectory = response.value(QStringLiteral("dir")).toBool(false);
    entry->size = static_cast<qint64>(response.value(QStringLiteral("size")).toDouble());
    entry->modified = QDateTime::fromMSecsSinceEpoch(
        static_cast<qint64>(response.value(QStringLiteral("mtime_ms")).toDouble()));
    entry->sha256 = response.value(QStringLiteral("sha256")).toString().toLatin1();
  }
  return true;
}

QList<FileEntry> RemoteVehicleFs::parseListResponse(const QJsonObject& response,
                                                    const QString& directory)
{
  QList<FileEntry> entries;
  QString base = directory.trimmed();
  while (base.startsWith(QLatin1Char('/')))
  {
    base.remove(0, 1);
  }
  while (base.endsWith(QLatin1Char('/')))
  {
    base.chop(1);
  }

  for (const QJsonValue& value : response.value(QStringLiteral("entries")).toArray())
  {
    const QJsonObject object = value.toObject();
    const QString name = object.value(QStringLiteral("name")).toString();
    // 服务端只应返回单个文件名；客户端再做一次防御，避免 ".." 或分隔符
    // 被拼进路径后读到沙箱里的其它位置。
    if (name.isEmpty() || name == QStringLiteral(".") || name == QStringLiteral("..") ||
        name.contains(QLatin1Char('/')) || name.contains(QLatin1Char('\\')))
    {
      continue;
    }

    FileEntry entry;
    entry.path = base.isEmpty() ? name : base + QLatin1Char('/') + name;
    entry.isDirectory = object.value(QStringLiteral("dir")).toBool(false);
    entry.size = static_cast<qint64>(object.value(QStringLiteral("size")).toDouble());
    entry.modified = QDateTime::fromMSecsSinceEpoch(
        static_cast<qint64>(object.value(QStringLiteral("mtime_ms")).toDouble()));
    entries.append(entry);
  }
  return entries;
}

bool RemoteVehicleFs::listEntries(const QString& directory, QList<FileEntry>* entries,
                                  QString* error) const
{
  if (entries == nullptr)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("输出参数为空");
    }
    return false;
  }
  entries->clear();
  if (error != nullptr)
  {
    error->clear();
  }

  QJsonObject content;
  content.insert(QStringLiteral("action"), QStringLiteral("list"));
  content.insert(QStringLiteral("path"), directory);

  const QJsonObject response = request(content, 0);
  if (!response.value(QStringLiteral("ok")).toBool(false))
  {
    if (error != nullptr)
    {
      *error = lastError_;
    }
    return false;
  }

  *entries = parseListResponse(response, directory);
  return true;
}

QStringList RemoteVehicleFs::list(const QString& directory) const
{
  QList<FileEntry> entries;
  if (!listEntries(directory, &entries, nullptr))
  {
    return {};
  }

  QStringList names;
  names.reserve(entries.size());
  for (const FileEntry& entry : entries)
  {
    names.append(QFileInfo(entry.path).fileName());
  }
  return names;
}

QByteArray RemoteVehicleFs::read(const QString& path, QString* error) const
{
  QByteArray content;
  qint64 offset = 0;
  const int chunkBytes = protocol::ProtocolConfig::instance().fileChunkBytes();

  while (true)
  {
    QJsonObject request_content;
    request_content.insert(QStringLiteral("action"), QStringLiteral("read"));
    request_content.insert(QStringLiteral("path"), path);
    request_content.insert(QStringLiteral("offset"), static_cast<double>(offset));
    request_content.insert(QStringLiteral("length"), chunkBytes);

    // dispatcher 已把 data 从 content 中移除并单独解码为 binary；这里直接用
    // 原始字节，不能再从 response["data"] 做 base64 解码（生产路径会得到空内容）。
    QByteArray chunk;
    const QJsonObject response = request(request_content, 0, &chunk);
    if (!response.value(QStringLiteral("ok")).toBool(false))
    {
      if (error != nullptr)
      {
        *error = lastError_;
      }
      return {};
    }

    content.append(chunk);

    const qint64 total = static_cast<qint64>(response.value(QStringLiteral("total")).toDouble());
    offset += chunk.size();
    if (offset >= total || chunk.isEmpty())
    {
      break;
    }
  }

  return content;
}

bool RemoteVehicleFs::writeAtomically(const QString& path, const QByteArray& content,
                                      const QByteArray& expectedHash, QString* error)
{
  const QByteArray hash = QCryptographicHash::hash(content, QCryptographicHash::Sha256);
  const int chunkBytes = protocol::ProtocolConfig::instance().fileChunkBytes();
  // 末块要触发网关哈希 + 备份 + rename；高延迟现场按配置放宽，默认仍保留 2×5 s。
  const int writeTimeout =
      std::max(kDefaultTimeoutMs * 2, protocol::ProtocolConfig::instance().requestTimeoutMs());

  QJsonObject finalResponse;
  qint64 offset = 0;
  while (offset < content.size() || content.isEmpty())
  {
    const QByteArray chunk = content.mid(static_cast<int>(offset), chunkBytes);

    QJsonObject request_content;
    request_content.insert(QStringLiteral("action"), QStringLiteral("write"));
    request_content.insert(QStringLiteral("path"), path);
    request_content.insert(QStringLiteral("offset"), static_cast<double>(offset));
    request_content.insert(QStringLiteral("total"), static_cast<double>(content.size()));
    request_content.insert(QStringLiteral("data"), QString::fromLatin1(chunk.toBase64()));
    request_content.insert(QStringLiteral("sha256"), QString::fromLatin1(hash.toHex()));
    if (offset == 0 && !expectedHash.isEmpty())
    {
      request_content.insert(QStringLiteral("expect_sha256"),
                            QString::fromLatin1(expectedHash.toHex()));
    }

    // 大块写入给更长的超时
    finalResponse = request(request_content, writeTimeout);
    if (!finalResponse.value(QStringLiteral("ok")).toBool(false))
    {
      if (error != nullptr)
      {
        *error = lastError_;
      }
      return false;
    }

    offset += chunk.size();
    if (content.isEmpty())
    {
      break;
    }
  }

  QString verifyError;
  if (!verifyWriteResponse(finalResponse, hash, &verifyError))
  {
    if (error != nullptr)
    {
      *error = verifyError;
    }
    lastError_ = verifyError;
    return false;
  }
  return true;
}

bool RemoteVehicleFs::remove(const QString& path, QString* error)
{
  QJsonObject content;
  content.insert(QStringLiteral("action"), QStringLiteral("remove"));
  content.insert(QStringLiteral("path"), path);
  const QJsonObject response = request(content, 0);
  if (!response.value(QStringLiteral("ok")).toBool(false))
  {
    if (error != nullptr)
    {
      *error = lastError_;
    }
    return false;
  }
  if (error != nullptr)
  {
    error->clear();
  }
  return true;
}

bool RemoteVehicleFs::removeTree(const QString& path, QString* error)
{
  // 网关 remove action 对目录调用 removeRecursively，本身已支持整目录树。
  return remove(path, error);
}

bool RemoteVehicleFs::makeDirectory(const QString& path, QString* error)
{
  QJsonObject content;
  content.insert(QStringLiteral("action"), QStringLiteral("mkdir"));
  content.insert(QStringLiteral("path"), path);
  const QJsonObject response = request(content, 0);
  if (!response.value(QStringLiteral("ok")).toBool(false))
  {
    if (error != nullptr)
    {
      *error = lastError_;
    }
    return false;
  }
  if (error != nullptr)
  {
    error->clear();
  }
  return true;
}

bool RemoteVehicleFs::renamePath(const QString& from, const QString& to, QString* error)
{
  QJsonObject content;
  content.insert(QStringLiteral("action"), QStringLiteral("rename"));
  content.insert(QStringLiteral("path"), from);
  content.insert(QStringLiteral("to"), to);
  const QJsonObject response = request(content, 0);
  if (!response.value(QStringLiteral("ok")).toBool(false))
  {
    if (error != nullptr)
    {
      *error = lastError_;
    }
    return false;
  }
  if (error != nullptr)
  {
    error->clear();
  }
  return true;
}

bool RemoteVehicleFs::verifyWriteResponse(const QJsonObject& finalResponse,
                                          const QByteArray& expectedSha256, QString* error)
{
  // 末块 partial=true 表示网关只收下了部分分块：不能当成写成功。
  const QJsonValue partial = finalResponse.value(QStringLiteral("partial"));
  if (partial.isBool() && partial.toBool())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("车体写入未完成：网关只确认了部分分块");
    }
    return false;
  }

  // 网关返回整文件 SHA-256 时必须与提交内容一致；缺失（旧网关）时保持兼容。
  const QString returned = finalResponse.value(QStringLiteral("sha256")).toString().trimmed();
  if (!returned.isEmpty() && !expectedSha256.isEmpty())
  {
    const QString expected = QString::fromLatin1(expectedSha256.toHex());
    if (returned.compare(expected, Qt::CaseInsensitive) != 0)
    {
      if (error != nullptr)
      {
        *error = QStringLiteral("车体写入校验失败：网关返回的 SHA-256 与提交内容不一致");
      }
      return false;
    }
  }
  return true;
}

bool RemoteVehicleFs::backupDirectory(const QString& directory, const QString& backupPath,
                                      QString* error)
{
  // 备份在网关侧自动完成（写入前复制到 backups/）。这里保留接口，
  // 明确告知调用方无需重复操作，避免出现"以为备份了其实没备份"的错觉。
  Q_UNUSED(directory);
  Q_UNUSED(backupPath);
  if (error != nullptr)
  {
    *error = QStringLiteral("车体侧在写入前自动备份，无需显式调用");
  }
  return true;
}

bool RemoteVehicleFs::readDirectory(const QString& directory,
                                    QHash<QString, QByteArray>* files,
                                    QString* error) const
{
  if (files == nullptr)
  {
    return false;
  }
  files->clear();

  QList<FileEntry> entries;
  QString listError;
  if (!listEntries(directory, &entries, &listError))
  {
    if (error != nullptr)
    {
      *error = listError;
    }
    return false;
  }
  if (entries.isEmpty())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("目录为空或不存在：%1").arg(directory);
    }
    return false;
  }

  for (const FileEntry& entry : entries)
  {
    if (entry.isDirectory)
    {
      continue;  // 目录项不是地图文件，不能按文件读取
    }
    const QByteArray content = read(entry.path, error);
    if (content.isEmpty() && error != nullptr && !error->isEmpty())
    {
      return false;
    }
    files->insert(QFileInfo(entry.path).fileName(), content);
  }
  return true;
}

}  // namespace view
}  // namespace ant_ui

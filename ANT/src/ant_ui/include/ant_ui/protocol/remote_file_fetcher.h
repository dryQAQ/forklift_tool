/**
 * @file remote_file_fetcher.h
 * @brief 从车体按路径异步取文件（协议 v1.2 §5.5 的 fs 服务）
 *
 * 用于 `content.mode:"file"` 的路径帧：车体只给 `content.filepath`，内容由客户端按需分块拉取。
 * 与 `RemoteVehicleFs` 的区别：**不阻塞事件循环**——所有请求都由主线程的
 * 状态机驱动，界面在大文件读取期间保持可操作。
 *
 * 回调总在主线程触发；同一路径的并发请求共享一次下载；结果进 LRU 缓存。
 */
#ifndef ANT_UI_PROTOCOL_REMOTE_FILE_FETCHER_H
#define ANT_UI_PROTOCOL_REMOTE_FILE_FETCHER_H

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QMap>
#include <QObject>
#include <QString>

#include <functional>

#include "ant_ui/protocol/remote_file_cache.h"

class QTimer;
class QJsonObject;

namespace ant_ui
{
namespace protocol
{

class VehicleClient;

class RemoteFileFetcher : public QObject
{
public:
  using Callback = std::function<void(bool ok, const QByteArray& data, const QString& error)>;

  explicit RemoteFileFetcher(VehicleClient* client, QObject* parent = nullptr);
  ~RemoteFileFetcher() override;

  /**
   * @brief 读取整个文件。
   * @param path 车体侧路径（绝对，或相对 fs_root）
   * @param maxBytes 0 = 不限制（默认策略；可按需在调用方设置上限）
   * @return 请求令牌；同一路径已有请求时返回原令牌
   */
  quint64 fetch(const QString& path, qint64 maxBytes, Callback callback);

  /** @brief 取消所有未完成请求（回调收到"已取消"）。 */
  void cancelAll();

  /** @brief 投递已由 FrameDispatcher 解码的 fs 响应（GUI 不再 base64/JSON）。 */
  void deliverDecodedResponse(const QJsonObject& content, const QByteArray& binary);

  /** @brief 单块大小，与 RemoteVehicleFs 保持一致。 */
  static constexpr int kChunkSize = 384 * 1024;

  RemoteFileCache* cache() { return &cache_; }

private:
  struct Pending
  {
    QString path;
    QByteArray data;
    QMap<qint64, QByteArray> chunks;
    qint64 total{-1};
    qint64 maxBytes{0};
    qint64 nextOffset{0};
    qint64 requestedUntil{0};
    int inFlight{0};
    qint64 startedAtMs{0};
    int requestId{0};
    QList<Callback> callbacks;
    QTimer* timer{nullptr};
  };

  void onFrame(const QByteArray& body, quint16 reserved, int frameBytes);
  void onDecodedResponse(const QJsonObject& content, const QByteArray& binary);
  void onDisconnected();
  void requestChunk(quint64 token);
  void finish(quint64 token);
  void fail(quint64 token, const QString& error);
  void destroyPending(quint64 token);

  VehicleClient* client_{nullptr};
  RemoteFileCache cache_;
  QHash<quint64, Pending*> pending_;
  QHash<int, quint64> byRequest_;
  quint64 nextToken_{1};
};

}  // namespace protocol
}  // namespace ant_ui

#endif  // ANT_UI_PROTOCOL_REMOTE_FILE_FETCHER_H

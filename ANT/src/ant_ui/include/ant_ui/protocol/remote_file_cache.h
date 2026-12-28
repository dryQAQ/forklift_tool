/**
 * @file remote_file_cache.h
 * @brief 车体文件读取结果的小型 LRU 缓存（带 TTL）
 *
 * 只做纯内存逻辑，不依赖网络，便于单测。缓存上限只决定"重复路径要不要重新
 * 下载"，不影响单个文件是否可读。
 */
#ifndef ANT_UI_PROTOCOL_REMOTE_FILE_CACHE_H
#define ANT_UI_PROTOCOL_REMOTE_FILE_CACHE_H

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QString>

namespace ant_ui
{
namespace protocol
{

class RemoteFileCache
{
public:
  explicit RemoteFileCache(qint64 maxBytes = 64 * 1024 * 1024, int ttlMs = 30000);

  /** @brief 命中且未过期时返回 true 并拷出数据。 */
  bool lookup(const QString& path, qint64 nowMs, QByteArray* data) const;

  /** @brief 写入/覆盖；超过上限时按 LRU 淘汰。 */
  void insert(const QString& path, const QByteArray& data, qint64 nowMs);

  void clear();

  void setLimits(qint64 maxBytes, int ttlMs);
  qint64 bytes() const { return bytes_; }
  int count() const { return entries_.size(); }

private:
  struct Entry
  {
    QByteArray data;
    qint64 storedAtMs{0};
  };

  void touch(const QString& path);
  void trim();

  QHash<QString, Entry> entries_;
  /** @brief LRU 顺序：front 最旧，back 最新。 */
  QList<QString> order_;
  qint64 maxBytes_{64 * 1024 * 1024};
  int ttlMs_{30000};
  qint64 bytes_{0};
};

}  // namespace protocol
}  // namespace ant_ui

#endif  // ANT_UI_PROTOCOL_REMOTE_FILE_CACHE_H

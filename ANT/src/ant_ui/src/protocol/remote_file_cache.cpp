#include "ant_ui/protocol/remote_file_cache.h"

namespace ant_ui
{
namespace protocol
{

RemoteFileCache::RemoteFileCache(qint64 maxBytes, int ttlMs)
  : maxBytes_(maxBytes), ttlMs_(ttlMs)
{
}

bool RemoteFileCache::lookup(const QString& path, qint64 nowMs, QByteArray* data) const
{
  const auto it = entries_.constFind(path);
  if (it == entries_.constEnd())
  {
    return false;
  }
  // ttlMs <= 0 表示不过期
  if (ttlMs_ > 0 && nowMs - it->storedAtMs > ttlMs_)
  {
    return false;
  }
  if (data != nullptr)
  {
    *data = it->data;
  }
  return true;
}

void RemoteFileCache::insert(const QString& path, const QByteArray& data, qint64 nowMs)
{
  const auto existing = entries_.constFind(path);
  if (existing != entries_.constEnd())
  {
    bytes_ -= existing->data.size();
    entries_.erase(existing);
    order_.removeAll(path);
  }

  Entry entry;
  entry.data = data;
  entry.storedAtMs = nowMs;
  entries_.insert(path, entry);
  order_.append(path);
  bytes_ += data.size();

  trim();
}

void RemoteFileCache::clear()
{
  entries_.clear();
  order_.clear();
  bytes_ = 0;
}

void RemoteFileCache::setLimits(qint64 maxBytes, int ttlMs)
{
  maxBytes_ = maxBytes;
  ttlMs_ = ttlMs;
  trim();
}

void RemoteFileCache::touch(const QString& path)
{
  if (!order_.removeOne(path))
  {
    return;
  }
  order_.append(path);
}

void RemoteFileCache::trim()
{
  if (maxBytes_ <= 0)
  {
    // 0/负数表示不限量：不做淘汰
    return;
  }
  while (bytes_ > maxBytes_ && !order_.isEmpty())
  {
    const QString oldest = order_.takeFirst();
    const auto it = entries_.find(oldest);
    if (it == entries_.end())
    {
      continue;
    }
    bytes_ -= it->data.size();
    entries_.erase(it);
  }
}

}  // namespace protocol
}  // namespace ant_ui

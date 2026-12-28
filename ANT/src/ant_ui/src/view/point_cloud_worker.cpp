#include "ant_ui/view/point_cloud_worker.h"

#include <QFile>
#include <QFileInfo>
#include <QMetaObject>
#include <QPointer>
#include <QRunnable>

#include <memory>

namespace ant_ui
{
namespace view
{

class PointCloudFileTask : public QRunnable
{
public:
  PointCloudFileTask(PointCloudWorker* owner, quint64 token, QString path, QString format,
                     PointCloudWorker::FileCallback callback, std::size_t maxPoints)
    : owner_(owner)
    , token_(token)
    , path_(std::move(path))
    , format_(std::move(format))
    , callback_(std::move(callback))
    , maxPoints_(maxPoints)
  {
    setAutoDelete(true);
  }

  void run() override
  {
    PointCloudLoadResult result;
    QFile file(path_);
    if (!file.open(QIODevice::ReadOnly))
    {
      result.ok = false;
      result.error = QStringLiteral("无法读取点云文件：%1（%2）")
                         .arg(path_, file.errorString());
    }
    else
    {
      const QByteArray data = file.readAll();
      file.close();
      if (format_.isEmpty())
      {
        result = loadPointCloudData(data, QStringLiteral("pcd"), maxPoints_);
        if (!result.ok)
        {
          result = loadPointCloudData(data, QStringLiteral("ply"), maxPoints_);
        }
      }
      else
      {
        result = loadPointCloudData(data, format_, maxPoints_);
      }
      if (!result.ok && result.error.isEmpty())
      {
        result.error = QStringLiteral("点云解析失败：%1").arg(QFileInfo(path_).fileName());
      }
    }

    QPointer<PointCloudWorker> guard(owner_);
    QMetaObject::invokeMethod(
        owner_,
        [guard, token = token_, result = std::move(result),
         callback = std::move(callback_)]() mutable {
          if (guard)
          {
            guard->deliverFile(token, result, std::move(callback));
          }
        },
        Qt::QueuedConnection);
  }

private:
  PointCloudWorker* owner_{nullptr};
  quint64 token_{0};
  QString path_;
  QString format_;
  PointCloudWorker::FileCallback callback_;
  std::size_t maxPoints_{200000};
};


class PointCloudTask : public QRunnable
{
public:
  PointCloudTask(PointCloudWorker* owner, quint64 token, QByteArray data, QString format)
    : owner_(owner), token_(token), data_(std::move(data)), format_(std::move(format))
  {
    setAutoDelete(true);
  }

  void run() override
  {
    auto result = std::make_shared<PointCloudLoadResult>(loadPointCloudData(data_, format_));
    QPointer<PointCloudWorker> guard(owner_);
    QMetaObject::invokeMethod(
        owner_,
        [guard, token = token_, result]() {
          if (guard) guard->deliver(token, *result);
        },
        Qt::QueuedConnection);
  }

private:
  PointCloudWorker* owner_{nullptr};
  quint64 token_{0};
  QByteArray data_;
  QString format_;
};

class PointCloudPointsTask : public QRunnable
{
public:
  PointCloudPointsTask(PointCloudWorker* owner, quint64 token, QJsonArray points)
    : owner_(owner), token_(token), points_(std::move(points))
  {
    setAutoDelete(true);
  }

  void run() override
  {
    auto result = std::make_shared<PointCloudLoadResult>();
    int skipped = 0;
    result->cloud = loadPointCloudFromXyzArray(points_, &skipped);
    result->ok = true;
    result->format = QStringLiteral("xyz");
    result->skippedPoints = static_cast<std::size_t>(qMax(0, skipped));
    QPointer<PointCloudWorker> guard(owner_);
    QMetaObject::invokeMethod(
        owner_,
        [guard, token = token_, result]() {
          if (guard) guard->deliver(token, *result);
        },
        Qt::QueuedConnection);
  }

private:
  PointCloudWorker* owner_{nullptr};
  quint64 token_{0};
  QJsonArray points_;
};

PointCloudWorker::PointCloudWorker(QObject* parent) : QObject(parent)
{
  // 8 万点级 PCD 解析是 CPU 型任务；单 worker 足够，避免多帧并发抢 CPU/内存。
  pool_.setMaxThreadCount(1);
  pool_.setExpiryTimeout(30000);
}

PointCloudWorker::~PointCloudWorker()
{
  cancel();
  pool_.waitForDone();
}

quint64 PointCloudWorker::loadBytes(const QByteArray& data, const QString& formatHint)
{
  const quint64 token = nextToken_.fetch_add(1);
  latestToken_.store(token);
  pool_.start(new PointCloudTask(this, token, data, formatHint));
  return token;
}

quint64 PointCloudWorker::loadPoints(const QJsonArray& points)
{
  const quint64 token = nextToken_.fetch_add(1);
  latestToken_.store(token);
  pool_.start(new PointCloudPointsTask(this, token, points));
  return token;
}

quint64 PointCloudWorker::loadFile(const QString& path, const QString& formatHint,
                                   FileCallback callback, std::size_t maxPoints)
{
  const quint64 token = nextToken_.fetch_add(1);
  pool_.start(new PointCloudFileTask(this, token, path, formatHint, std::move(callback),
                                    maxPoints));
  return token;
}

void PointCloudWorker::cancel()
{
  latestToken_.fetch_add(1);
}

void PointCloudWorker::deliver(quint64 token, const PointCloudLoadResult& result)
{
  if (token != latestToken_.load())
  {
    return;
  }
  emit loaded(token, result);
}

void PointCloudWorker::deliverFile(quint64 token, const PointCloudLoadResult& result,
                                   FileCallback callback)
{
  Q_UNUSED(token);
  if (callback)
  {
    callback(result.ok, result);
  }
}

}  // namespace view
}  // namespace ant_ui

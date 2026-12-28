#include "ant_ui/view/viewport_image_export_job.h"

#include <QElapsedTimer>
#include <QImageWriter>
#include <QSaveFile>
#include <QThread>
#include <QTimer>

#include <cstring>

namespace ant_ui
{
namespace view
{
namespace
{

constexpr int kTileSize = 1024;
constexpr qint64 kRenderSliceNs = 16000000;  // 约 16 ms 一组，随后让出事件循环

}  // namespace

ViewportImageExportJob::ViewportImageExportJob(IMapView* view,
                                               const PointCloudExportSpec& spec,
                                               const QString& outputPath, QObject* parent)
    : QObject(parent),
      view_(view),
      spec_(spec),
      outputSize_(spec.outputSize),
      outputPath_(outputPath)
{
}

ViewportImageExportJob::~ViewportImageExportJob()
{
  if (writerThread_ != nullptr)
  {
    writerThread_->wait();
    delete writerThread_;
    writerThread_ = nullptr;
  }
  if (view_ != nullptr && view_->isViewportSnapshotActive())
  {
    view_->endViewportSnapshot();
  }
}

void ViewportImageExportJob::start()
{
  if (started_ || done_)
  {
    return;
  }
  started_ = true;

  if (view_ == nullptr)
  {
    finishWithError(QStringLiteral("画布尚未就绪，无法导出点云"));
    return;
  }
  if (outputSize_.width() <= 0 || outputSize_.height() <= 0)
  {
    finishWithError(QStringLiteral("点云导出尺寸无效"));
    return;
  }
  if (outputPath_.isEmpty())
  {
    finishWithError(QStringLiteral("输出路径为空"));
    return;
  }

  // 先分配最终成图，再冻结画布：分配失败时不需要恢复场景，也不留下取消风险。
  image_ = QImage(outputSize_, QImage::Format_ARGB32_Premultiplied);
  if (image_.isNull())
  {
    finishWithError(QStringLiteral("内存不足，无法创建 %1×%2 的导出成图")
                        .arg(outputSize_.width())
                        .arg(outputSize_.height()));
    return;
  }
  image_.fill(Qt::transparent);

  QString error;
  if (!view_->beginPointCloudExportSnapshot(spec_, &error))
  {
    image_ = QImage();
    finishWithError(error.isEmpty() ? QStringLiteral("无法开始点云导出") : error);
    return;
  }

  for (int y = 0; y < outputSize_.height(); y += kTileSize)
  {
    for (int x = 0; x < outputSize_.width(); x += kTileSize)
    {
      tiles_.append(
          QRect(x, y, std::min(kTileSize, outputSize_.width() - x),
                std::min(kTileSize, outputSize_.height() - y)));
    }
  }
  nextTile_ = 0;
  emit progressChanged(0, tiles_.size(), QStringLiteral("正在渲染点云…"));
  scheduleNextStep();
}

void ViewportImageExportJob::cancel()
{
  if (!started_ || done_ || writingPng_ || canceled_)
  {
    return;
  }
  finishCanceled();
}

void ViewportImageExportJob::finishCanceled()
{
  if (done_)
  {
    return;
  }
  canceled_ = true;
  if (view_ != nullptr && view_->isViewportSnapshotActive())
  {
    view_->endViewportSnapshot();
  }
  image_ = QImage();
  tiles_.clear();
  done_ = true;
  emit finished(false, true, outputPath_, QString());
}

void ViewportImageExportJob::finishWithError(const QString& error)
{
  if (view_ != nullptr && view_->isViewportSnapshotActive())
  {
    view_->endViewportSnapshot();
  }
  image_ = QImage();
  tiles_.clear();
  if (done_)
  {
    return;
  }
  done_ = true;
  emit finished(false, false, outputPath_,
                error.isEmpty() ? QStringLiteral("导出点云失败") : error);
}

void ViewportImageExportJob::scheduleNextStep()
{
  if (done_ || canceled_)
  {
    return;
  }
  QTimer::singleShot(0, this, [this]() { renderStep(); });
}

void ViewportImageExportJob::renderStep()
{
  if (done_ || canceled_)
  {
    return;
  }
  if (view_ == nullptr)
  {
    finishWithError(QStringLiteral("画布已关闭，导出已取消"));
    return;
  }

  if (nextTile_ >= tiles_.size())
  {
    emit progressChanged(tiles_.size(), tiles_.size(), QStringLiteral("正在绘制文字与站点标注…"));
    if (done_ || canceled_)
    {
      return;
    }
    QString error;
    if (!view_->composeViewportSnapshot(&image_, &error))
    {
      finishWithError(error.isEmpty() ? QStringLiteral("绘制导出标注失败") : error);
      return;
    }
    view_->endViewportSnapshot();
    startPngWriter();
    return;
  }

  QElapsedTimer budget;
  budget.start();
  while (nextTile_ < tiles_.size() && !canceled_)
  {
    const QRect tileRect = tiles_.at(nextTile_);
    QString error;
    QImage tile = view_->renderViewportSnapshotTile(tileRect, &error);
    if (tile.isNull() || tile.size() != tileRect.size())
    {
      finishWithError(error.isEmpty() ? QStringLiteral("渲染导出瓦片失败") : error);
      return;
    }
    if (tile.format() != image_.format())
    {
      tile = tile.convertToFormat(image_.format());
    }
    for (int row = 0; row < tile.height(); ++row)
    {
      std::memcpy(image_.scanLine(tileRect.y() + row) + tileRect.x() * 4,
                  tile.constScanLine(row), static_cast<std::size_t>(tile.width()) * 4);
    }
    ++nextTile_;
    emit progressChanged(nextTile_, tiles_.size(), QStringLiteral("正在渲染点云…"));
    if (done_ || canceled_)
    {
      return;
    }
    if (budget.nsecsElapsed() >= kRenderSliceNs)
    {
      break;
    }
  }

  if (canceled_)
  {
    finishCanceled();
    return;
  }
  scheduleNextStep();
}

void ViewportImageExportJob::startPngWriter()
{
  writingPng_ = true;
  emit writingStarted();
  emit progressChanged(tiles_.size(), tiles_.size(), QStringLiteral("正在写入 PNG…"));

  const QImage image = image_;
  image_ = QImage();
  const QString path = outputPath_;
  saveResult_ = std::make_shared<SaveResult>();
  std::shared_ptr<SaveResult> result = saveResult_;

  writerThread_ = QThread::create([image, path, result]() {
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
    {
      result->error = QStringLiteral("无法写入文件：%1\n%2")
                          .arg(path, file.errorString());
      return;
    }
    QImageWriter writer(&file, "png");
    if (!writer.write(image))
    {
      result->error = writer.errorString().isEmpty()
                          ? QStringLiteral("PNG 编码失败")
                          : QStringLiteral("PNG 编码失败：%1").arg(writer.errorString());
      file.cancelWriting();
      return;
    }
    if (!file.commit())
    {
      result->error = QStringLiteral("PNG 提交失败：%1").arg(file.errorString());
      return;
    }
    result->ok = true;
  });

  QThread* const thread = writerThread_;
  connect(thread, &QThread::finished, this, [this, thread]() {
    thread->wait();
    if (thread == writerThread_)
    {
      writerThread_ = nullptr;
    }
    thread->deleteLater();
    writingPng_ = false;
    const bool ok = saveResult_ != nullptr && saveResult_->ok;
    const QString error = saveResult_ != nullptr ? saveResult_->error : QString();
    saveResult_.reset();
    if (done_)
    {
      return;
    }
    done_ = true;
    emit finished(ok, false, outputPath_,
                  ok ? QString() : (error.isEmpty() ? QStringLiteral("写入 PNG 失败") : error));
  }, Qt::QueuedConnection);
  thread->start();
}

}  // namespace view
}  // namespace ant_ui

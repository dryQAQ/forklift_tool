#include "ant_ui/view/point_cloud_grid_export_worker.h"

#include <utility>

namespace ant_ui
{
namespace view
{

PointCloudGridExportWorker::PointCloudGridExportWorker(
    PointCloud cloud, PointCloudGridOptions options, QString outputFileName,
    QObject* parent)
  : QThread(parent),
    cloud_(std::move(cloud)),
    options_(options),
    outputFileName_(std::move(outputFileName))
{
  setObjectName(QStringLiteral("PointCloudGridExportWorker"));
}

PointCloudGridExportWorker::~PointCloudGridExportWorker()
{
  // 析构时不允许线程还在跑：控制器会在销毁前 wait，这里再兜底一次。
  wait();
}

void PointCloudGridExportWorker::run()
{
  const bool ok =
      buildPointCloudGrid(cloud_, options_, outputFileName_, &result_, &error_);
  emit exportFinished(ok, error_);
}

}  // namespace view
}  // namespace ant_ui

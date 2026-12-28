/**
 * @file point_cloud_grid_export_worker.h
 * @brief 点云栅格转换后台线程（只做 CPU 转换，不写文件）
 *
 * 文件写盘由 GUI 线程的 savePointCloudGrid() 完成：PNG 编码/Qt 图片插件
 * 不放在后台线程，避免非主线程 I/O 的兼容性问题。
 */
#ifndef ANT_UI_VIEW_POINT_CLOUD_GRID_EXPORT_WORKER_H
#define ANT_UI_VIEW_POINT_CLOUD_GRID_EXPORT_WORKER_H

#include <QString>
#include <QThread>

#include "ant_ui/view/point_cloud.h"
#include "ant_ui/view/point_cloud_grid_export.h"

namespace ant_ui
{
namespace view
{

class PointCloudGridExportWorker : public QThread
{
  Q_OBJECT

public:
  PointCloudGridExportWorker(PointCloud cloud,
                             PointCloudGridOptions options,
                             QString outputFileName,
                             QObject* parent = nullptr);
  ~PointCloudGridExportWorker() override;

  const PointCloudGridResult& result() const { return result_; }
  QString error() const { return error_; }

signals:
  /** @brief 转换结束（成功时 result() 有效；失败时 error() 为中文原因）。 */
  void exportFinished(bool ok, const QString& error);

protected:
  void run() override;

private:
  PointCloud cloud_;
  PointCloudGridOptions options_;
  QString outputFileName_;
  PointCloudGridResult result_;
  QString error_;
};

}  // namespace view
}  // namespace ant_ui

#endif  // ANT_UI_VIEW_POINT_CLOUD_GRID_EXPORT_WORKER_H

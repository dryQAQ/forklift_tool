/**
 * @file image_export_worker.h
 * @brief 图片导出后台线程 - 在独立线程中执行点云转图片转换
 */
#ifndef IMAGE_EXPORT_WORKER_H
#define IMAGE_EXPORT_WORKER_H

#include <QThread>
#include <QString>
#include <sensor_msgs/PointCloud2.h>
#include "forklift_nav_deploy/point_cloud/point_cloud_to_image.h"

namespace forklift_nav {

/**
 * @brief 图片导出后台线程
 *
 * 在独立线程中执行点云转图片的转换，避免阻塞UI线程
 */
class ImageExportWorker : public QThread {
    Q_OBJECT
public:
    explicit ImageExportWorker(const QString& filePath,
                              const PointCloudToImageConfig& config,
                              QObject* parent = nullptr);
    ~ImageExportWorker() override;

    void setPointCloud(const sensor_msgs::PointCloud2::Ptr& cloud);
    void setTransform(const PointCloudImageTransform& transform);

signals:
    void progressUpdated(int current, int total, const QString& status);
    void exportFinished(bool success, const QString& filePath, const QString& error);

protected:
    void run() override;

private:
    QString filePath_;
    PointCloudToImageConfig config_;
    PointCloudImageTransform transform_;
    sensor_msgs::PointCloud2::Ptr cloud_;
};

}  // namespace forklift_nav

#endif  // IMAGE_EXPORT_WORKER_H

/**
 * @file image_export_worker.cpp
 * @brief 图片导出后台线程实现
 */
#include "forklift_nav_deploy/ui/image_export_worker.h"
#include "forklift_nav_deploy/point_cloud/point_cloud_to_image.h"
#include <opencv2/opencv.hpp>

namespace forklift_nav {

ImageExportWorker::ImageExportWorker(const QString& filePath,
                                   const PointCloudToImageConfig& config,
                                   QObject* parent)
    : QThread(parent)
    , filePath_(filePath)
    , config_(config) {}

ImageExportWorker::~ImageExportWorker() {
    requestInterruption();
    wait();
}

void ImageExportWorker::setPointCloud(const sensor_msgs::PointCloud2::Ptr& cloud) {
    cloud_ = cloud;
}

void ImageExportWorker::run() {
    if (!cloud_ || cloud_->width * cloud_->height == 0) {
        emit exportFinished(false, filePath_, QStringLiteral("点云数据为空"));
        return;
    }

    emit progressUpdated(0, 100, QStringLiteral("正在转换点云为图片..."));

    try {
        PointCloudImageTransform transform;
        cv::Mat image = PointCloudToImage::convert(cloud_, config_, transform);

        if (image.empty()) {
            emit exportFinished(false, filePath_, QStringLiteral("点云转换图片失败"));
            return;
        }

        emit progressUpdated(70, 100, QStringLiteral("正在保存图片..."));

        if (PointCloudToImage::saveImage(image, filePath_, transform)) {
            emit progressUpdated(100, 100, QStringLiteral("导出完成"));
            emit exportFinished(true, filePath_, QString());
        } else {
            emit exportFinished(false, filePath_, QStringLiteral("无法保存图片到:\n%1").arg(filePath_));
        }
    } catch (const std::exception& e) {
        emit exportFinished(false, filePath_, QStringLiteral("转换失败: %1").arg(QString::fromStdString(e.what())));
    }
}

}  // namespace forklift_nav

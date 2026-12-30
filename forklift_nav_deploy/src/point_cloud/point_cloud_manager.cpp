/**
 * @file point_cloud_manager.cpp
 * @brief 点云管理器实现（已优化：后台线程加载 + OpenMP并行变换）
 */
#include "forklift_nav_deploy/point_cloud/point_cloud_manager.h"
#include "forklift_nav_deploy/utils/logger.h"

#include <fstream>
#include <sstream>
#include <cmath>
#include <cstring>
#include <limits>
#include <random>
#include <set>

#include <QFileInfo>
#include <QDir>
#include <QCoreApplication>
#include <QMetaType>

#include <ros/ros.h>
#include <pcl/io/pcd_io.h>
#include <pcl/point_types.h>
#include <pcl_conversions/pcl_conversions.h>
#include <yaml-cpp/yaml.h>
#include <Eigen/Geometry>

#ifdef _OPENMP
#include <omp.h>
#endif

namespace forklift_nav {

namespace {

bool matchesFloor(int floorFilter, int floor) {
    return floorFilter == PointCloudManager::kAllFloors || floor == floorFilter;
}

bool isVisibleOnFloor(const PointCloudConfig& config, int floorFilter) {
    return config.visible && matchesFloor(floorFilter, config.floor);
}

}  // namespace

// ==================== PointCloudLoadWorker 实现 ====================

PointCloudLoadWorker::PointCloudLoadWorker(QObject* parent)
    : QThread(parent) {}

PointCloudLoadWorker::~PointCloudLoadWorker() {
    requestCancel();
    wait();
}

bool PointCloudLoadWorker::startBatch(const PointCloudLoadRequest& request) {
    if (QThread::isRunning() || request.tasks.empty()) return false;
    {
        QMutexLocker locker(&requestMutex_);
        request_ = request;
    }
    cancelRequested_.store(false);
    QThread::start();
    return true;
}

void PointCloudLoadWorker::requestCancel() {
    cancelRequested_.store(true);
}

void PointCloudLoadWorker::run() {
    PointCloudLoadRequest request;
    {
        QMutexLocker locker(&requestMutex_);
        request = request_;
    }

    PointCloudBatchResult batch;
    batch.generationId = request.generationId;
    batch.totalCount = static_cast<int>(request.tasks.size());
    std::vector<sensor_msgs::PointCloud2::Ptr> clouds = request.existingVisibleClouds;
    batch.results.reserve(request.tasks.size());

    for (int i = 0; i < batch.totalCount; ++i) {
        if (cancelRequested_.load()) {
            batch.cancelled = true;
            break;
        }
        const PointCloudLoadTask& task = request.tasks[static_cast<size_t>(i)];
        PointCloudLoadResult result;
        result.config = task.config;
        result.success = loadPcdFile(task.filePath, task.config, result.cloud, &result.error);
        if (result.success && result.cloud) clouds.push_back(result.cloud);
        batch.results.push_back(result);
        emit batchLoadProgress(request.generationId, i + 1, batch.totalCount);
    }

    if (!batch.cancelled && !cancelRequested_.load()) {
        batch.combinedCloud = mergeClouds(clouds, 1);
        batch.displayCloud = mergeClouds(clouds, std::max(1, request.decimationFactor));
        if (cancelRequested_.load()) {
            batch.cancelled = true;
            batch.combinedCloud.reset();
            batch.displayCloud.reset();
        }
    } else {
        batch.cancelled = true;
    }
    emit batchLoadFinished(batch);
}

bool PointCloudLoadWorker::loadPcdFile(const QString& filePath, const PointCloudConfig& config,
                                       sensor_msgs::PointCloud2::Ptr& outCloud, QString* error) {
    try {
        pcl::PCLPointCloud2 pcl_cloud;
        if (pcl::io::loadPCDFile(filePath.toStdString(), pcl_cloud) < 0) {
            if (error) *error = QString("Failed to load: %1").arg(filePath);
            return false;
        }

        sensor_msgs::PointCloud2::Ptr cloud(new sensor_msgs::PointCloud2);
        pcl_conversions::fromPCL(pcl_cloud, *cloud);

        cloud->header.stamp = ros::Time::now();
        cloud->header.frame_id = "map";

        if (!validateXYZFloat32(*cloud, error)) return false;

        applyTransformParallel(*cloud, config);

        outCloud = cloud;
        return true;
    } catch (const std::exception& e) {
        if (error) *error = QString("Failed to load %1: %2").arg(filePath, e.what());
        return false;
    }
}

bool PointCloudLoadWorker::validateXYZFloat32(const sensor_msgs::PointCloud2& cloud, QString* error) {
    if (cloud.is_bigendian || cloud.point_step == 0) {
        if (error) *error = QStringLiteral("Unsupported PointCloud2 byte order or point step");
        return false;
    }
    const size_t width = cloud.width;
    const size_t height = cloud.height;
    if (width == 0 || height == 0 || width > std::numeric_limits<size_t>::max() / cloud.point_step) {
        if (error) *error = QStringLiteral("Invalid PointCloud2 dimensions or point step");
        return false;
    }
    const size_t minimumRowStep = width * cloud.point_step;
    const size_t rowStep = cloud.row_step;
    if (rowStep < minimumRowStep || height > std::numeric_limits<size_t>::max() / rowStep ||
        rowStep * height > cloud.data.size()) {
        if (error) *error = QStringLiteral("Invalid PointCloud2 dimensions or data length");
        return false;
    }
    bool x = false, y = false, z = false;
    for (const sensor_msgs::PointField& field : cloud.fields) {
        const bool coordinate = field.name == "x" || field.name == "y" || field.name == "z";
        if (!coordinate) continue;
        if (field.datatype != sensor_msgs::PointField::FLOAT32 ||
            field.offset + sizeof(float) > cloud.point_step) {
            if (error) *error = QStringLiteral("x/y/z fields must be FLOAT32 within point_step");
            return false;
        }
        if (field.name == "x") x = true;
        else if (field.name == "y") y = true;
        else z = true;
    }
    if (!x || !y || !z) {
        if (error) *error = QStringLiteral("Point cloud is missing FLOAT32 x/y/z fields");
        return false;
    }
    return true;
}

void PointCloudLoadWorker::applyTransformParallel(sensor_msgs::PointCloud2& cloud,
                                                  const PointCloudConfig& config) {
    int x_offset = -1, y_offset = -1, z_offset = -1;
    for (const auto& field : cloud.fields) {
        if (field.name == "x") x_offset = field.offset;
        else if (field.name == "y") y_offset = field.offset;
        else if (field.name == "z") z_offset = field.offset;
    }

    if (x_offset < 0 || y_offset < 0 || z_offset < 0) {
        return;
    }

    double qx = config.rotation[0];
    double qy = config.rotation[1];
    double qz = config.rotation[2];
    double qw = config.rotation[3];
    double tx = config.translation[0];
    double ty = config.translation[1];
    double tz = config.translation[2];

    double r00 = 1 - 2*(qy*qy + qz*qz);
    double r01 = 2*(qx*qy - qz*qw);
    double r02 = 2*(qx*qz + qy*qw);
    double r10 = 2*(qx*qy + qz*qw);
    double r11 = 1 - 2*(qx*qx + qz*qz);
    double r12 = 2*(qy*qz - qx*qw);
    double r20 = 2*(qx*qz - qy*qw);
    double r21 = 2*(qy*qz + qx*qw);
    double r22 = 1 - 2*(qx*qx + qy*qy);

    const size_t width = cloud.width;
    const size_t num_points = width * cloud.height;
    const size_t point_step = cloud.point_step;
    const size_t row_step = cloud.row_step;

#ifdef _OPENMP
    #pragma omp parallel for schedule(static) num_threads(omp_get_max_threads())
#endif
    for (size_t i = 0; i < num_points; ++i) {
        const size_t base = (i / width) * row_step + (i % width) * point_step;

        float px;
        float py;
        float pz;
        std::memcpy(&px, &cloud.data[base + x_offset], sizeof(float));
        std::memcpy(&py, &cloud.data[base + y_offset], sizeof(float));
        std::memcpy(&pz, &cloud.data[base + z_offset], sizeof(float));

        float rx = static_cast<float>(r00*px + r01*py + r02*pz + tx);
        float ry = static_cast<float>(r10*px + r11*py + r12*pz + ty);
        float rz = static_cast<float>(r20*px + r21*py + r22*pz + tz);

        std::memcpy(&cloud.data[base + x_offset], &rx, sizeof(float));
        std::memcpy(&cloud.data[base + y_offset], &ry, sizeof(float));
        std::memcpy(&cloud.data[base + z_offset], &rz, sizeof(float));
    }
}

sensor_msgs::PointCloud2Ptr PointCloudLoadWorker::mergeClouds(
        const std::vector<sensor_msgs::PointCloud2::Ptr>& clouds, int decimationFactor) {
    sensor_msgs::PointCloud2Ptr combined(new sensor_msgs::PointCloud2);
    pcl::PointCloud<pcl::PointXYZ> merged;
    for (const sensor_msgs::PointCloud2::Ptr& cloud : clouds) {
        if (!cloud || cloud->width * cloud->height == 0) continue;
        pcl::PointCloud<pcl::PointXYZ> pclCloud;
        pcl::fromROSMsg(*cloud, pclCloud);
        const size_t step = static_cast<size_t>(std::max(1, decimationFactor));
        for (size_t index = 0; index < pclCloud.size(); index += step) merged.push_back(pclCloud[index]);
    }
    pcl::toROSMsg(merged, *combined);
    combined->header.stamp = ros::Time::now();
    combined->header.frame_id = "map";
    return combined;
}

// ==================== PointCloudManager 实现 ====================

PointCloudManager& PointCloudManager::instance() {
    static PointCloudManager instance;
    return instance;
}

PointCloudManager::PointCloudManager(QObject* parent)
    : QObject(parent),
      loadWorker_(nullptr),
      currentFloor_(kAllFloors),
      decimation_factor_(8),
      loadingSuccessCount_(0),
      loadingTotalCount_(0),
      initialized_(false) {
    qRegisterMetaType<PointCloudBatchResult>("forklift_nav::PointCloudBatchResult");

    if (ros::ok()) {
        pointsMapPublisher_ = nh_.advertise<sensor_msgs::PointCloud2>("/points_map_deploy", 1, true);
        pointsMapDownsampledPublisher_ =
            nh_.advertise<sensor_msgs::PointCloud2>("/points_map_deploy_downsampled", 1, true);
        initialized_ = true;
        LOG_INFO("PointCloudManager: /points_map_deploy publishers initialized");

        ros::NodeHandle privateNh("~");
        int configuredDecimation = decimation_factor_;
        if (privateNh.getParam("pointcloud_decimation", configuredDecimation)) {
            decimation_factor_ = std::max(1, configuredDecimation);
        }
        LOG_INFO("PointCloudManager: pointcloud_decimation=%d (1 = no decimation)",
                 decimation_factor_);

        loadWorker_ = new PointCloudLoadWorker(this);
        connect(loadWorker_, &PointCloudLoadWorker::batchLoadProgress,
                this, &PointCloudManager::onBatchLoadProgress, Qt::QueuedConnection);
        connect(loadWorker_, &PointCloudLoadWorker::batchLoadFinished,
                this, &PointCloudManager::onBatchLoadFinished, Qt::QueuedConnection);
    }
}

PointCloudManager::~PointCloudManager() {
    if (loadWorker_) {
        loadWorker_->requestCancel();
        loadWorker_->wait();
    }
}

void PointCloudManager::loadSinglePcdAsync(const QString& filePath, int floor,
                                           const double translation[3],
                                           const double rotation[4]) {
    PointCloudLoadTask task;
    task.filePath = filePath;
    task.config.pcdFile = filePath;
    task.config.name = QFileInfo(filePath).baseName();
    task.config.floor = floor;
    task.config.visible = true;

    if (translation) {
        task.config.translation[0] = translation[0];
        task.config.translation[1] = translation[1];
        task.config.translation[2] = translation[2];
    }

    if (rotation) {
        task.config.rotation[0] = rotation[0];
        task.config.rotation[1] = rotation[1];
        task.config.rotation[2] = rotation[2];
        task.config.rotation[3] = rotation[3];
    }

    PointCloudLoadRequest request;
    request.tasks.push_back(task);
    startLoad(request);
}

void PointCloudManager::loadMultiplePcdAsync(const QString& yamlPath, const QString& pcdDir) {
    std::vector<PointCloudConfig> configs;
    if (!parseYamlConfig(yamlPath, configs)) {
        emit loadError("Failed to parse YAML config");
        emit loadFinished(false, QStringLiteral("Failed to parse YAML config"));
        return;
    }

    QString baseDir = pcdDir.isEmpty() ? QFileInfo(yamlPath).absolutePath() : pcdDir;

    PointCloudLoadRequest request;
    for (size_t i = 0; i < configs.size(); ++i) {
        PointCloudConfig& config = configs[i];
        QString fullPath = baseDir + "/" + config.pcdFile;
        config.pcdFile = fullPath;

        PointCloudLoadTask task;
        task.filePath = fullPath;
        task.config = config;

        request.tasks.push_back(task);
    }
    startLoad(request);
}

void PointCloudManager::loadDirectoryPcdAsync(const QString& dirPath, int floor) {
    QDir dir(dirPath);
    if (!dir.exists()) {
        emit loadError(QString("Directory does not exist: %1").arg(dirPath));
        emit loadFinished(false, QStringLiteral("Point cloud directory does not exist"));
        return;
    }

    QStringList filters;
    filters << "*.pcd" << "*.PCD";
    QFileInfoList files = dir.entryInfoList(filters, QDir::Files);

    if (files.isEmpty()) {
        emit loadError(QString("No PCD files found in: %1").arg(dirPath));
        emit loadFinished(false, QStringLiteral("No PCD files found"));
        return;
    }

    PointCloudLoadRequest request;
    for (const QFileInfo& fileInfo : files) {
        PointCloudLoadTask task;
        task.filePath = fileInfo.absoluteFilePath();
        task.config.pcdFile = fileInfo.absoluteFilePath();
        task.config.name = fileInfo.baseName();
        task.config.floor = floor;
        task.config.visible = true;

        request.tasks.push_back(task);
    }
    startLoad(request);
}

void PointCloudManager::loadFilesAsync(const QStringList& filePaths, int floor) {
    PointCloudLoadRequest request;
    for (const QString& filePath : filePaths) {
        const QFileInfo info(filePath);
        if (!info.exists() || !info.isFile()) {
            emit loadError(QString("PCD file does not exist: %1").arg(filePath));
            continue;
        }
        PointCloudLoadTask task;
        task.filePath = info.absoluteFilePath();
        task.config.pcdFile = task.filePath;
        task.config.name = info.baseName();
        task.config.floor = floor;
        task.config.visible = true;
        request.tasks.push_back(task);
    }
    if (request.tasks.empty()) {
        emit loadError(QStringLiteral("No valid PCD files selected"));
        emit loadFinished(false, QStringLiteral("No valid PCD files selected"));
        return;
    }
    startLoad(request);
}

bool PointCloudManager::startLoad(PointCloudLoadRequest request) {
    if (!initialized_ || !loadWorker_) {
        emit loadError(QStringLiteral("ROS not initialized"));
        emit loadFinished(false, QStringLiteral("ROS not initialized"));
        return false;
    }
    if (request.tasks.empty()) {
        emit loadError(QStringLiteral("No point cloud load tasks"));
        emit loadFinished(false, QStringLiteral("No point cloud load tasks"));
        return false;
    }

    {
        QMutexLocker locker(&loadMutex_);
        if (loadState_ != LoadState::Idle || loadWorker_->isRunning()) {
            emit loadError(QStringLiteral("A point cloud load is already in progress"));
            return false;
        }
        request.generationId = nextGenerationId_++;
        activeGenerationId_ = request.generationId;
        loadState_ = LoadState::Loading;
        loadingSuccessCount_ = 0;
        loadingTotalCount_ = static_cast<int>(request.tasks.size());
    }
    request.decimationFactor = std::max(1, decimation_factor_);
    request.existingVisibleClouds = snapshotVisibleClouds(request.tasks);
    if (!loadWorker_->startBatch(request)) {
        QMutexLocker locker(&loadMutex_);
        loadState_ = LoadState::Idle;
        emit loadError(QStringLiteral("Failed to start point cloud worker"));
        emit loadFinished(false, QStringLiteral("Failed to start point cloud worker"));
        return false;
    }
    emit loadStarted(request.generationId, loadingTotalCount_);
    emit loadProgress(0, loadingTotalCount_);
    return true;
}

bool PointCloudManager::loadSinglePcd(const QString& filePath, int floor,
                                      const double translation[3],
                                      const double rotation[4]) {
    if (!initialized_) {
        LOG_WARN("PointCloudManager: ROS not initialized");
        return false;
    }

    PointCloudConfig config;
    config.pcdFile = filePath;
    config.name = QFileInfo(filePath).baseName();
    config.floor = floor;
    config.visible = true;

    if (translation) {
        config.translation[0] = translation[0];
        config.translation[1] = translation[1];
        config.translation[2] = translation[2];
    }

    if (rotation) {
        config.rotation[0] = rotation[0];
        config.rotation[1] = rotation[1];
        config.rotation[2] = rotation[2];
        config.rotation[3] = rotation[3];
    }

    if (loadPcdFile(filePath, config)) {
        {
            QMutexLocker locker(&dataMutex_);
            configs_[config.name] = config;
            floorVisibility_[floor] = true;
        }
        publishAll();
        publishAllDownsampled();  // 发布降采样后的点云
        emit pointCloudLoaded(config.name, floor);
        return true;
    }

    return false;
}

bool PointCloudManager::loadMultiplePcd(const QString& yamlPath, const QString& pcdDir) {
    if (!initialized_) {
        LOG_WARN("PointCloudManager: ROS not initialized");
        emit loadError("ROS not initialized");
        return false;
    }

    std::vector<PointCloudConfig> configs;
    if (!parseYamlConfig(yamlPath, configs)) {
        emit loadError("Failed to parse YAML config");
        return false;
    }

    QString baseDir = pcdDir.isEmpty() ? QFileInfo(yamlPath).absolutePath() : pcdDir;

    int successCount = 0;
    emit loadProgress(0, configs.size());

    for (size_t i = 0; i < configs.size(); ++i) {
        PointCloudConfig& config = configs[i];

        QString fullPath = baseDir + "/" + config.pcdFile;
        config.pcdFile = fullPath;

        if (loadPcdFile(fullPath, config)) {
            QMutexLocker locker(&dataMutex_);
            configs_[config.name] = config;
            floorVisibility_[config.floor] = true;
            successCount++;
        }

        emit loadProgress(i + 1, configs.size());

        if (i % 5 == 0 && i > 0) {
            QCoreApplication::processEvents();
        }
    }

    if (successCount > 0) {
        publishAll();
        publishAllDownsampled();  // 发布降采样后的点云
        LOG_INFO("PointCloudManager: Loaded %d/%zu point clouds from YAML",
                 successCount, configs.size());
        emit loadFinished(true, QString("Loaded %1/%2 point clouds").arg(successCount).arg(configs.size()));
        return true;
    }

    emit loadError("Failed to load any point cloud from YAML");
    emit loadFinished(false, "Failed to load any point cloud");
    return false;
}

int PointCloudManager::loadDirectoryPcd(const QString& dirPath, int floor) {
    if (!initialized_) {
        LOG_WARN("PointCloudManager: ROS not initialized");
        return 0;
    }

    QDir dir(dirPath);
    if (!dir.exists()) {
        LOG_WARN("PointCloudManager: Directory does not exist: %s", dirPath.toStdString().c_str());
        return 0;
    }

    QStringList filters;
    filters << "*.pcd" << "*.PCD";
    QFileInfoList files = dir.entryInfoList(filters, QDir::Files);

    if (files.isEmpty()) {
        LOG_WARN("PointCloudManager: No PCD files found in: %s", dirPath.toStdString().c_str());
        return 0;
    }

    int successCount = 0;
    emit loadProgress(0, files.size());

    for (int i = 0; i < files.size(); ++i) {
        const QFileInfo& fileInfo = files[i];
        PointCloudConfig config;
        config.pcdFile = fileInfo.absoluteFilePath();
        config.name = fileInfo.baseName();
        config.floor = floor;
        config.visible = true;

        if (loadPcdFile(fileInfo.absoluteFilePath(), config)) {
            QMutexLocker locker(&dataMutex_);
            configs_[config.name] = config;
            floorVisibility_[floor] = true;
            successCount++;
        }

        emit loadProgress(i + 1, files.size());
    }

    if (successCount > 0) {
        publishAll();
        publishAllDownsampled();  // 发布降采样后的点云
        LOG_INFO("PointCloudManager: Loaded %d PCD files from directory: %s",
                 successCount, dirPath.toStdString().c_str());
    }

    return successCount;
}

bool PointCloudManager::loadPcdFile(const QString& filePath, PointCloudConfig& config) {
    try {
        pcl::PCLPointCloud2 pcl_cloud;
        if (pcl::io::loadPCDFile(filePath.toStdString(), pcl_cloud) < 0) {
            LOG_ERROR("PointCloudManager: Failed to load PCD file: %s",
                      filePath.toStdString().c_str());
            emit loadError(QString("Failed to load PCD file: %1").arg(filePath));
            return false;
        }

        sensor_msgs::PointCloud2::Ptr cloud(new sensor_msgs::PointCloud2);
        pcl_conversions::fromPCL(pcl_cloud, *cloud);

        cloud->header.stamp = ros::Time::now();
        cloud->header.frame_id = "map";

        applyTransformParallel(*cloud, config);

        {
            QMutexLocker locker(&dataMutex_);
            pointClouds_[config.name] = cloud;
        }

        LOG_INFO("PointCloudManager: Loaded PCD file: %s (%d points)",
                 filePath.toStdString().c_str(), cloud->width * cloud->height);

        return true;
    } catch (const std::exception& e) {
        LOG_ERROR("PointCloudManager: Exception loading PCD file: %s", e.what());
        emit loadError(QString("Exception: %1").arg(QString::fromStdString(e.what())));
        return false;
    }
}

bool PointCloudManager::parseYamlConfig(const QString& yamlPath, std::vector<PointCloudConfig>& configs) {
    try {
        YAML::Node root = YAML::LoadFile(yamlPath.toStdString());

        if (!root["transforms"] || !root["transforms"].IsSequence()) {
            LOG_WARN("PointCloudManager: YAML has no 'transforms' sequence");
            emit loadError("Invalid YAML: missing 'transforms' sequence");
            return false;
        }

        for (const auto& transform : root["transforms"]) {
            PointCloudConfig config;

            if (transform["from"]) {
                config.name = QString::fromStdString(transform["from"].as<std::string>());
                config.pcdFile = config.name + ".pcd";
            }

            if (transform["floor"]) {
                config.floor = transform["floor"].as<int>();
            }

            if (transform["translation"] && transform["translation"].IsSequence()) {
                auto& t = transform["translation"];
                config.translation[0] = t[0].as<double>();
                config.translation[1] = t[1].as<double>();
                config.translation[2] = t[2].as<double>();
            }

            if (transform["rotation"] && transform["rotation"].IsSequence()) {
                auto& r = transform["rotation"];
                config.rotation[0] = r[0].as<double>();
                config.rotation[1] = r[1].as<double>();
                config.rotation[2] = r[2].as<double>();
                config.rotation[3] = r[3].as<double>();
            }

            config.visible = true;
            configs.push_back(config);
        }

        return !configs.empty();
    } catch (const YAML::Exception& e) {
        LOG_ERROR("PointCloudManager: YAML parsing error: %s", e.what());
        emit loadError(QString("YAML parsing error: %1").arg(QString::fromStdString(e.what())));
        return false;
    } catch (const std::exception& e) {
        LOG_ERROR("PointCloudManager: Exception parsing YAML: %s", e.what());
        emit loadError(QString("Exception: %1").arg(QString::fromStdString(e.what())));
        return false;
    }
}

void PointCloudManager::applyTransformParallel(sensor_msgs::PointCloud2& cloud,
                                               const PointCloudConfig& config) {
    int x_offset = -1, y_offset = -1, z_offset = -1;
    for (const auto& field : cloud.fields) {
        if (field.name == "x") x_offset = field.offset;
        else if (field.name == "y") y_offset = field.offset;
        else if (field.name == "z") z_offset = field.offset;
    }

    if (x_offset < 0 || y_offset < 0 || z_offset < 0) {
        LOG_WARN("PointCloud: No x/y/z fields found");
        return;
    }

    double qx = config.rotation[0];
    double qy = config.rotation[1];
    double qz = config.rotation[2];
    double qw = config.rotation[3];
    double tx = config.translation[0];
    double ty = config.translation[1];
    double tz = config.translation[2];

    double r00 = 1 - 2*(qy*qy + qz*qz);
    double r01 = 2*(qx*qy - qz*qw);
    double r02 = 2*(qx*qz + qy*qw);
    double r10 = 2*(qx*qy + qz*qw);
    double r11 = 1 - 2*(qx*qx + qz*qz);
    double r12 = 2*(qy*qz - qx*qw);
    double r20 = 2*(qx*qz - qy*qw);
    double r21 = 2*(qy*qz + qx*qw);
    double r22 = 1 - 2*(qx*qx + qy*qy);

    size_t num_points = cloud.width * cloud.height;
    size_t point_step = cloud.point_step;

#ifdef _OPENMP
    #pragma omp parallel for schedule(static) num_threads(omp_get_max_threads())
#endif
    for (size_t i = 0; i < num_points; ++i) {
        size_t base = i * point_step;

        float px = *reinterpret_cast<float*>(&cloud.data[base + x_offset]);
        float py = *reinterpret_cast<float*>(&cloud.data[base + y_offset]);
        float pz = *reinterpret_cast<float*>(&cloud.data[base + z_offset]);

        float rx = static_cast<float>(r00*px + r01*py + r02*pz + tx);
        float ry = static_cast<float>(r10*px + r11*py + r12*pz + ty);
        float rz = static_cast<float>(r20*px + r21*py + r22*pz + tz);

        *reinterpret_cast<float*>(&cloud.data[base + x_offset]) = rx;
        *reinterpret_cast<float*>(&cloud.data[base + y_offset]) = ry;
        *reinterpret_cast<float*>(&cloud.data[base + z_offset]) = rz;
    }
}

// 静态版本，用于const成员函数中
void PointCloudManager::applyTransformParallelConst(sensor_msgs::PointCloud2& cloud,
                                                   const PointCloudConfig& config) {
    int x_offset = -1, y_offset = -1, z_offset = -1;
    for (const auto& field : cloud.fields) {
        if (field.name == "x") x_offset = field.offset;
        else if (field.name == "y") y_offset = field.offset;
        else if (field.name == "z") z_offset = field.offset;
    }

    if (x_offset < 0 || y_offset < 0 || z_offset < 0) {
        LOG_WARN("PointCloud: No x/y/z fields found");
        return;
    }

    double qx = config.rotation[0];
    double qy = config.rotation[1];
    double qz = config.rotation[2];
    double qw = config.rotation[3];
    double tx = config.translation[0];
    double ty = config.translation[1];
    double tz = config.translation[2];

    double r00 = 1 - 2*(qy*qy + qz*qz);
    double r01 = 2*(qx*qy - qz*qw);
    double r02 = 2*(qx*qz + qy*qw);
    double r10 = 2*(qx*qy + qz*qw);
    double r11 = 1 - 2*(qx*qx + qz*qz);
    double r12 = 2*(qy*qz - qx*qw);
    double r20 = 2*(qx*qz - qy*qw);
    double r21 = 2*(qy*qz + qx*qw);
    double r22 = 1 - 2*(qx*qx + qy*qy);

    size_t num_points = cloud.width * cloud.height;
    size_t point_step = cloud.point_step;

#ifdef _OPENMP
    #pragma omp parallel for schedule(static) num_threads(omp_get_max_threads())
#endif
    for (size_t i = 0; i < num_points; ++i) {
        size_t base = i * point_step;

        float px = *reinterpret_cast<float*>(&cloud.data[base + x_offset]);
        float py = *reinterpret_cast<float*>(&cloud.data[base + y_offset]);
        float pz = *reinterpret_cast<float*>(&cloud.data[base + z_offset]);

        float rx = static_cast<float>(r00*px + r01*py + r02*pz + tx);
        float ry = static_cast<float>(r10*px + r11*py + r12*pz + ty);
        float rz = static_cast<float>(r20*px + r21*py + r22*pz + tz);

        *reinterpret_cast<float*>(&cloud.data[base + x_offset]) = rx;
        *reinterpret_cast<float*>(&cloud.data[base + y_offset]) = ry;
        *reinterpret_cast<float*>(&cloud.data[base + z_offset]) = rz;
    }
}

void PointCloudManager::clearAll() {
    if (loadWorker_) {
        loadWorker_->requestCancel();
        QMutexLocker loadLocker(&loadMutex_);
        if (loadState_ == LoadState::Loading) loadState_ = LoadState::Cancelling;
    }

    {
        QMutexLocker locker(&dataMutex_);
        configs_.clear();
        pointClouds_.clear();
        floorVisibility_.clear();
    }

    sensor_msgs::PointCloud2 empty;
    empty.header.stamp = ros::Time::now();
    empty.header.frame_id = "map";
    empty.width = 0;
    empty.height = 0;
    pointsMapPublisher_.publish(empty);
    pointsMapDownsampledPublisher_.publish(empty);  // 清除降采样后的点云

    emit allPointCloudsCleared();
    LOG_INFO("PointCloudManager: All point clouds cleared");
}

void PointCloudManager::setFloorVisible(int floor, bool visible) {
    {
        QMutexLocker locker(&dataMutex_);
        floorVisibility_[floor] = visible;
    }
    publishAll();
    publishAllDownsampled();  // 发布降采样后的点云
    emit pointCloudVisibilityChanged(floor, visible);
}

void PointCloudManager::setCurrentFloor(int floor) {
    if (currentFloor_ != floor) {
        currentFloor_ = floor;
        LOG_INFO("PointCloudManager: Current floor filter set to %d", floor);
        publishAll();
        publishAllDownsampled();  // 发布降采样后的点云
    }
}

void PointCloudManager::setAllVisible(bool visible) {
    {
        QMutexLocker locker(&dataMutex_);
        for (auto& pair : configs_) {
            pair.second.visible = visible;
        }
    }
    publishAll();
    publishAllDownsampled();  // 发布降采样后的点云
}

bool PointCloudManager::setPointCloudVisible(const QString& name, bool visible) {
    bool found = false;
    {
        QMutexLocker locker(&dataMutex_);
        auto it = configs_.find(name);
        if (it != configs_.end()) {
            it->second.visible = visible;
            found = true;
        }
    }
    if (found) {
        publishAll();
        publishAllDownsampled();  // 发布降采样后的点云
    }
    return found;
}

int PointCloudManager::getPointCloudCount() const {
    QMutexLocker locker(&dataMutex_);
    return static_cast<int>(pointClouds_.size());
}

int PointCloudManager::getPointCloudCountByFloor(int floor) const {
    QMutexLocker locker(&dataMutex_);
    int count = 0;
    for (const auto& pair : configs_) {
        if (pair.second.floor == floor) {
            count++;
        }
    }
    return count;
}

QStringList PointCloudManager::getLoadedPointClouds() const {
    QMutexLocker locker(&dataMutex_);
    QStringList list;
    for (const auto& pair : configs_) {
        list << pair.first;
    }
    return list;
}

const PointCloudConfig* PointCloudManager::getConfig(const QString& name) const {
    QMutexLocker locker(&dataMutex_);
    auto it = configs_.find(name);
    if (it != configs_.end()) {
        return &it->second;
    }
    return nullptr;
}

std::map<QString, PointCloudConfig> PointCloudManager::getAllConfigs() const {
    QMutexLocker locker(&dataMutex_);
    return configs_;
}

bool PointCloudManager::hasData() const {
    QMutexLocker locker(&dataMutex_);
    return !pointClouds_.empty();
}

void PointCloudManager::publishAll() {
    sensor_msgs::PointCloud2Ptr combined = combinePointClouds();
    if (combined) {
        pointsMapPublisher_.publish(combined);
    }
}

sensor_msgs::PointCloud2Ptr PointCloudManager::combinePointClouds() const {
    sensor_msgs::PointCloud2Ptr combined(new sensor_msgs::PointCloud2);

    // 优化：只复制必要的数据（指针引用和可见性过滤），避免大对象拷贝
    std::vector<std::pair<QString, sensor_msgs::PointCloud2::Ptr>> visibleCloudData;
    int currentFloorCopy;
    bool hasData = false;

    {
        QMutexLocker locker(&dataMutex_);
        if (pointClouds_.empty()) {
            combined->header.stamp = ros::Time::now();
            combined->header.frame_id = "map";
            combined->width = 0;
            combined->height = 0;
            combined->point_step = 0;
            combined->row_step = 0;
            combined->data.clear();
            return combined;
        }

        hasData = true;
        currentFloorCopy = currentFloor_;

        // 只复制可见的点云数据（名称+指针）
        visibleCloudData.reserve(configs_.size());
        for (const auto& configPair : configs_) {
            const auto& name = configPair.first;
            const auto& config = configPair.second;

            if (isVisibleOnFloor(config, currentFloorCopy)) {
                auto cloudIt = pointClouds_.find(name);
                if (cloudIt != pointClouds_.end()) {
                    visibleCloudData.emplace_back(name, cloudIt->second);
                }
            }
        }
    }

    if (!hasData || visibleCloudData.empty()) {
        combined->header.stamp = ros::Time::now();
        combined->header.frame_id = "map";
        combined->width = 0;
        combined->height = 0;
        combined->point_step = 0;
        combined->row_step = 0;
        combined->data.clear();
        return combined;
    }

    // 只有一个点云时直接返回，避免不必要的合并
    if (visibleCloudData.size() == 1) {
        return visibleCloudData[0].second;
    }

    // 合并多个点云 - 优化版本，减少内存拷贝
    // 方案：先计算总点数预分配，再直接复制点数据
    size_t totalPoints = 0;
    for (const auto& cloudData : visibleCloudData) {
        if (cloudData.second && cloudData.second->width * cloudData.second->height > 0) {
            totalPoints += cloudData.second->width * cloudData.second->height;
        }
    }

    if (totalPoints == 0) {
        return combined;
    }

    pcl::PointCloud<pcl::PointXYZ> pcl_combined;
    pcl_combined.reserve(totalPoints);  // 一次性预分配所需空间

    for (const auto& cloudData : visibleCloudData) {
        if (!cloudData.second || cloudData.second->width * cloudData.second->height == 0) {
            continue;
        }
        pcl::PointCloud<pcl::PointXYZ> pcl_cloud;
        pcl::fromROSMsg(*cloudData.second, pcl_cloud);
        // 使用 insert 直接合并，避免 operator+= 的额外拷贝
        pcl_combined.insert(pcl_combined.end(), pcl_cloud.begin(), pcl_cloud.end());
    }

    pcl::toROSMsg(pcl_combined, *combined);
    combined->header.stamp = ros::Time::now();
    combined->header.frame_id = "map";

    return combined;
}

void PointCloudManager::publishAllDownsampled() {
    // 在后台线程完成降采样和合并，避免阻塞主线程
    sensor_msgs::PointCloud2Ptr combined = combinePointCloudsDownsampled();
    if (combined) {
        pointsMapDownsampledPublisher_.publish(combined);
    }
}

sensor_msgs::PointCloud2Ptr PointCloudManager::combinePointCloudsDownsampled() const {
    // 与 combinePointClouds 类似，但增加降采样处理
    sensor_msgs::PointCloud2Ptr combined(new sensor_msgs::PointCloud2);

    std::vector<std::pair<QString, sensor_msgs::PointCloud2::Ptr>> visibleCloudData;
    int currentFloorCopy;
    bool hasData = false;
    int decimation = 1;

    {
        QMutexLocker locker(&dataMutex_);
        if (pointClouds_.empty()) {
            combined->header.stamp = ros::Time::now();
            combined->header.frame_id = "map";
            combined->width = 0;
            combined->height = 0;
            combined->point_step = 0;
            combined->row_step = 0;
            combined->data.clear();
            return combined;
        }

        hasData = true;
        currentFloorCopy = currentFloor_;
        decimation = std::max(1, decimation_factor_);

        // 只复制可见的点云数据（名称+指针）
        visibleCloudData.reserve(configs_.size());
        for (const auto& configPair : configs_) {
            const auto& name = configPair.first;
            const auto& config = configPair.second;

            if (isVisibleOnFloor(config, currentFloorCopy)) {
                auto cloudIt = pointClouds_.find(name);
                if (cloudIt != pointClouds_.end()) {
                    visibleCloudData.emplace_back(name, cloudIt->second);
                }
            }
        }
    }

    if (!hasData || visibleCloudData.empty()) {
        combined->header.stamp = ros::Time::now();
        combined->header.frame_id = "map";
        combined->width = 0;
        combined->height = 0;
        combined->point_step = 0;
        combined->row_step = 0;
        combined->data.clear();
        return combined;
    }

    // 只有一个点云时直接降采样返回
    if (visibleCloudData.size() == 1) {
        return downsamplePointCloud(visibleCloudData[0].second, decimation);
    }

    // 合并多个点云
    pcl::PointCloud<pcl::PointXYZ> pcl_combined;
    // 根据降采样因子预分配空间
    size_t estimated_points = 100000 / decimation;
    pcl_combined.reserve(estimated_points);

    for (const auto& cloudData : visibleCloudData) {
        pcl::PointCloud<pcl::PointXYZ> pcl_cloud;
        pcl::fromROSMsg(*cloudData.second, pcl_cloud);

        // 边合并边降采样
        for (size_t i = 0; i < pcl_cloud.size(); i += decimation) {
            pcl_combined.push_back(pcl_cloud[i]);
        }
    }

    pcl::toROSMsg(pcl_combined, *combined);
    combined->header.stamp = ros::Time::now();
    combined->header.frame_id = "map";

    LOG_DEBUG("PointCloudManager: Published downsampled cloud with %zu points (decimation=%d)",
              pcl_combined.size(), decimation);

    return combined;
}

sensor_msgs::PointCloud2ConstPtr PointCloudManager::getCombinedPointCloud() const {
    return combinePointClouds();
}

sensor_msgs::PointCloud2Ptr PointCloudManager::getOriginalPointCloud(int floor) const {
    sensor_msgs::PointCloud2Ptr combined(new sensor_msgs::PointCloud2);

    // 获取需要合并的点云
    std::vector<sensor_msgs::PointCloud2::Ptr> cloudsToMerge;
    {
        QMutexLocker locker(&dataMutex_);
        if (pointClouds_.empty()) {
            combined->header.stamp = ros::Time::now();
            combined->header.frame_id = "map";
            combined->width = 0;
            combined->height = 0;
            combined->point_step = 0;
            combined->row_step = 0;
            combined->data.clear();
            return combined;
        }

        for (const auto& configPair : configs_) {
            const auto& config = configPair.second;

            if (isVisibleOnFloor(config, floor)) {
                auto cloudIt = pointClouds_.find(configPair.first);
                if (cloudIt != pointClouds_.end() && cloudIt->second) {
                    const auto& cloud = cloudIt->second;
                    if (cloud->width * cloud->height > 0) {
                        // 使用已加载的点云（已应用变换，未降采样）
                        cloudsToMerge.push_back(cloud);
                    }
                }
            }
        }
    }

    if (cloudsToMerge.empty()) {
        combined->header.stamp = ros::Time::now();
        combined->header.frame_id = "map";
        combined->width = 0;
        combined->height = 0;
        combined->point_step = 0;
        combined->row_step = 0;
        combined->data.clear();
        return combined;
    }

    // 只有一个点云时直接返回
    if (cloudsToMerge.size() == 1) {
        return cloudsToMerge[0];
    }

    // 合并多个点云
    pcl::PointCloud<pcl::PointXYZ> pcl_combined;

    for (const auto& cloud : cloudsToMerge) {
        pcl::PointCloud<pcl::PointXYZ> pcl_cloud;
        pcl::fromROSMsg(*cloud, pcl_cloud);
        pcl_combined += pcl_cloud;  // 使用 += 进行合并
    }

    pcl::toROSMsg(pcl_combined, *combined);
    combined->header.stamp = ros::Time::now();
    combined->header.frame_id = "map";

    LOG_INFO("PointCloudManager: Generated original cloud with %zu points", pcl_combined.size());

    return combined;
}

bool PointCloudManager::loadOriginalPcdFile(const QString& filePath, const PointCloudConfig& config,
                                            sensor_msgs::PointCloud2::Ptr& outCloud) const {
    try {
        pcl::PCLPointCloud2 pcl_cloud;
        if (pcl::io::loadPCDFile(filePath.toStdString(), pcl_cloud) < 0) {
            return false;
        }

        sensor_msgs::PointCloud2::Ptr cloud(new sensor_msgs::PointCloud2);
        pcl_conversions::fromPCL(pcl_cloud, *cloud);

        cloud->header.stamp = ros::Time::now();
        cloud->header.frame_id = "map";

        // 应用坐标变换
        applyTransformParallelConst(*cloud, config);

        // 不进行降采样
        outCloud = cloud;
        return true;
    } catch (const std::exception& e) {
        LOG_ERROR("PointCloudManager: Failed to load original PCD: %s", e.what());
        return false;
    }
}

void PointCloudManager::publishPointCloud(const QString& name, const sensor_msgs::PointCloud2& cloud) {
    if (pointsMapPublisher_.getNumSubscribers() > 0) {
        pointsMapPublisher_.publish(cloud);
    }
}

sensor_msgs::PointCloud2Ptr PointCloudManager::downsamplePointCloud(
        const sensor_msgs::PointCloud2::Ptr& cloud,
        int decimation_factor) const {

    if (!cloud || cloud->width * cloud->height == 0) {
        return cloud;
    }

    if (decimation_factor <= 1) {
        return cloud;
    }

    sensor_msgs::PointCloud2Ptr downsampled(new sensor_msgs::PointCloud2);
    *downsampled = *cloud;

    size_t num_points = cloud->width * cloud->height;
    size_t num_out_points = (num_points + decimation_factor - 1) / decimation_factor;

    downsampled->width = static_cast<uint32_t>(num_out_points);
    downsampled->height = 1;
    downsampled->row_step = num_out_points * cloud->point_step;
    downsampled->data.resize(num_out_points * cloud->point_step);

    size_t out_idx = 0;
    for (size_t i = 0; i < num_points; i += decimation_factor) {
        std::memcpy(&downsampled->data[out_idx * cloud->point_step],
                    &cloud->data[i * cloud->point_step],
                    cloud->point_step);
        out_idx++;
    }

    return downsampled;
}

bool PointCloudManager::isLoading() const {
    QMutexLocker locker(&loadMutex_);
    return loadState_ != LoadState::Idle;
}

void PointCloudManager::cancelLoading() {
    if (loadWorker_) {
        {
            QMutexLocker locker(&loadMutex_);
            if (loadState_ == LoadState::Idle) return;
            loadState_ = LoadState::Cancelling;
        }
        loadWorker_->requestCancel();
    }
}

sensor_msgs::PointCloud2Ptr PointCloudManager::getPointCloudWithoutFloor(int floor,
                                                                         double gridSize,
                                                                         double heightThreshold,
                                                                         double nearGridTargetDensity,
                                                                         double farGridTargetDensity,
                                                                         double gridBoundarySize) const {
    sensor_msgs::PointCloud2Ptr originalCloud = getOriginalPointCloud(floor);
    if (!originalCloud || originalCloud->width * originalCloud->height == 0) {
        return originalCloud;
    }

    return removeFloorByGrid(originalCloud, gridSize, heightThreshold,
                             nearGridTargetDensity, farGridTargetDensity, gridBoundarySize);
}

sensor_msgs::PointCloud2Ptr PointCloudManager::removeFloorByGrid(
        const sensor_msgs::PointCloud2::Ptr& cloud,
        double gridSize,
        double heightThreshold,
        double nearGridTargetDensity,
        double farGridTargetDensity,
        double gridBoundarySize) const {

    if (!cloud || cloud->width * cloud->height == 0) {
        return cloud;
    }

    // 查找 x, y, z 字段偏移
    int x_offset = -1, y_offset = -1, z_offset = -1;
    for (const auto& field : cloud->fields) {
        if (field.name == "x") x_offset = field.offset;
        else if (field.name == "y") y_offset = field.offset;
        else if (field.name == "z") z_offset = field.offset;
    }

    if (x_offset < 0 || y_offset < 0 || z_offset < 0) {
        LOG_WARN("PointCloudManager: Missing x/y/z fields for floor removal");
        return cloud;
    }

    const uint8_t* data = cloud->data.data();
    size_t point_step = cloud->point_step;
    size_t num_points = cloud->width * cloud->height;

    // 第一遍: 统计每个网格的最低高度
    std::map<std::pair<int, int>, double> gridMinZ;

    for (size_t i = 0; i < num_points; ++i) {
        size_t base = i * point_step;
        if (base + sizeof(float) * 3 > cloud->data.size()) break;

        const float* point = reinterpret_cast<const float*>(&data[base]);
        float x = point[x_offset / sizeof(float)];
        float y = point[y_offset / sizeof(float)];
        float z = point[z_offset / sizeof(float)];

        if (std::isnan(x) || std::isnan(y) || std::isnan(z)) continue;

        // 计算网格索引
        int gridX = static_cast<int>(std::floor(x / gridSize));
        int gridY = static_cast<int>(std::floor(y / gridSize));
        std::pair<int, int> gridKey = std::make_pair(gridX, gridY);

        // 更新该网格的最低高度
        auto it = gridMinZ.find(gridKey);
        if (it == gridMinZ.end()) {
            gridMinZ[gridKey] = z;
        } else {
            it->second = std::min(it->second, static_cast<double>(z));
        }
    }

    LOG_INFO("PointCloudManager: Found %zu unique grids, filtering ground points",
             gridMinZ.size());

    // 第二遍: 过滤掉地面点，并按网格统计剩余点数
    std::vector<pcl::PointXYZ, Eigen::aligned_allocator<pcl::PointXYZ>> filteredPoints;
    filteredPoints.reserve(num_points);

    std::map<std::pair<int, int>, std::vector<pcl::PointXYZ, Eigen::aligned_allocator<pcl::PointXYZ>>> gridPoints;
    std::map<std::pair<int, int>, std::pair<float, float>> gridZRange;

    for (size_t i = 0; i < num_points; ++i) {
        size_t base = i * point_step;
        if (base + sizeof(float) * 3 > cloud->data.size()) break;

        const float* point = reinterpret_cast<const float*>(&data[base]);
        float x = point[x_offset / sizeof(float)];
        float y = point[y_offset / sizeof(float)];
        float z = point[z_offset / sizeof(float)];

        if (std::isnan(x) || std::isnan(y) || std::isnan(z)) continue;

        // 计算网格索引
        int gridX = static_cast<int>(std::floor(x / gridSize));
        int gridY = static_cast<int>(std::floor(y / gridSize));
        std::pair<int, int> gridKey = std::make_pair(gridX, gridY);

        // 获取该网格的最低高度
        auto it = gridMinZ.find(gridKey);
        if (it != gridMinZ.end()) {
            double minZ = it->second;
            // 如果点的高度 >= 最低高度 + 阈值，则保留
            // 即：去除 最低高度 到 最低高度+阈值 之间的点
            if (z > minZ + heightThreshold) {
                filteredPoints.emplace_back(x, y, z);
                gridPoints[gridKey].emplace_back(x, y, z);
                auto& zRange = gridZRange[gridKey];
                if (gridPoints[gridKey].size() == 1) {
                    zRange.first = z;
                    zRange.second = z;
                } else {
                    zRange.first = std::min(zRange.first, z);
                    zRange.second = std::max(zRange.second, z);
                }
            }
        } else {
            // 没有找到网格信息的点，保留
            filteredPoints.emplace_back(x, y, z);
            gridPoints[gridKey].emplace_back(x, y, z);
            auto& zRange = gridZRange[gridKey];
            if (gridPoints[gridKey].size() == 1) {
                zRange.first = z;
                zRange.second = z;
            } else {
                zRange.first = std::min(zRange.first, z);
                zRange.second = std::max(zRange.second, z);
            }
        }
    }

    LOG_INFO("PointCloudManager: Ground removal: %zu -> %zu points (threshold=%.3fm, grid=%.2fm)",
             num_points, filteredPoints.size(), heightThreshold, gridSize);

    // 密度增强：按网格补点
    if (nearGridTargetDensity > 0.0 && farGridTargetDensity > 0.0 && gridBoundarySize > 0.0) {
        size_t supplementCount = 0;
        for (const auto& gridPair : gridPoints) {
            const auto& gridKey = gridPair.first;
            const auto& points = gridPair.second;
            if (points.empty()) {
                continue;
            }

            const float gridCenterX = static_cast<float>((gridKey.first + 0.5) * gridSize);
            const float gridCenterY = static_cast<float>((gridKey.second + 0.5) * gridSize);
            double targetDensity = std::fabs(gridCenterX) <= gridBoundarySize &&
                                   std::fabs(gridCenterY) <= gridBoundarySize
                                       ? nearGridTargetDensity
                                       : farGridTargetDensity;
            int targetCount = static_cast<int>(std::round(targetDensity * gridSize * gridSize));
            if (targetCount <= 0) {
                continue;
            }

            int currentCount = static_cast<int>(points.size());
            if (currentCount >= targetCount) {
                continue;
            }

            const auto& zRange = gridZRange[gridKey];
            const float zMin = zRange.first;
            const float zMax = zRange.second > zMin ? zRange.second : zMin + 0.05f;
            const float halfGrid = static_cast<float>(gridSize * 0.5f);
            const float xMin = gridCenterX - halfGrid;
            const float xMax = gridCenterX + halfGrid;
            const float yMin = gridCenterY - halfGrid;
            const float yMax = gridCenterY + halfGrid;
            const float zRangeSize = zMax - zMin;
            const float zHalfRange = zRangeSize > 0.0f ? zRangeSize * 0.5f : 0.025f;

            std::mt19937 rng(static_cast<unsigned int>(
                ((static_cast<uint64_t>(gridKey.first) * 73856093) ^
                 (static_cast<uint64_t>(gridKey.second) * 19349663)) &
                0xFFFFFFFFu));
            std::uniform_real_distribution<float> distX(xMin, xMax);
            std::uniform_real_distribution<float> distY(yMin, yMax);
            std::uniform_real_distribution<float> distZ(zMin - zHalfRange,
                                                        zMax + zHalfRange);

            int need = targetCount - currentCount;
            for (int i = 0; i < need; ++i) {
                float newX = distX(rng);
                float newY = distY(rng);
                float newZ = distZ(rng);
                filteredPoints.emplace_back(newX, newY, newZ);
                supplementCount++;
            }
        }

        if (supplementCount > 0) {
            LOG_INFO("PointCloudManager: Density supplement added %zu points, final count=%zu",
                     supplementCount, filteredPoints.size());
        }
    }

    // 构建输出点云
    sensor_msgs::PointCloud2Ptr output(new sensor_msgs::PointCloud2);
    pcl::PointCloud<pcl::PointXYZ> pcl_cloud;
    pcl_cloud.points = filteredPoints;
    pcl_cloud.width = static_cast<uint32_t>(filteredPoints.size());
    pcl_cloud.height = 1;
    pcl_cloud.is_dense = true;

    pcl::toROSMsg(pcl_cloud, *output);
    output->header.stamp = ros::Time::now();
    output->header.frame_id = cloud->header.frame_id;

    return output;
}

void PointCloudManager::onBatchLoadProgress(quint64 generationId, int current, int total) {
    QMutexLocker locker(&loadMutex_);
    if (generationId != activeGenerationId_ || loadState_ == LoadState::Idle) return;
    emit loadProgress(current, total);
}

void PointCloudManager::onBatchLoadFinished(const PointCloudBatchResult& result) {
    {
        QMutexLocker locker(&loadMutex_);
        if (result.generationId != activeGenerationId_) return;
        loadState_ = LoadState::Idle;
    }

    if (result.cancelled) {
        emit loadCancelled(result.generationId);
        emit loadBatchFinished(result.generationId, false, 0, result.totalCount, QStringList());
        emit loadFinished(false, QStringLiteral("Point cloud loading cancelled"));
        return;
    }

    int successCount = 0;
    QStringList failedFiles;
    QStringList errors;
    {
        QMutexLocker locker(&dataMutex_);
        for (const PointCloudLoadResult& item : result.results) {
            if (item.success && item.cloud) {
                pointClouds_[item.config.name] = item.cloud;
                configs_[item.config.name] = item.config;
                floorVisibility_[item.config.floor] = true;
                ++successCount;
            } else {
                failedFiles.push_back(item.config.pcdFile);
                if (!item.error.isEmpty()) errors.push_back(item.error);
            }
        }
        loadingSuccessCount_ = successCount;
        loadingTotalCount_ = result.totalCount;
    }

    for (const PointCloudLoadResult& item : result.results) {
        if (item.success && item.cloud) emit pointCloudLoaded(item.config.name, item.config.floor);
    }
    for (const QString& error : errors) emit loadError(error);

    // Both clouds have already been prepared in the worker, so publishing is cheap here.
    if (successCount > 0) {
        if (result.combinedCloud) pointsMapPublisher_.publish(result.combinedCloud);
        if (result.displayCloud) pointsMapDownsampledPublisher_.publish(result.displayCloud);
    }
    emit loadBatchFinished(result.generationId, successCount > 0, successCount,
                           result.totalCount, failedFiles);
    emit loadFinished(successCount > 0,
                      QString("Loaded %1/%2 point clouds").arg(successCount).arg(result.totalCount));
    if (successCount == 0) emit loadError(QStringLiteral("Failed to load any point cloud"));
}

std::vector<sensor_msgs::PointCloud2::Ptr> PointCloudManager::snapshotVisibleClouds(
        const std::vector<PointCloudLoadTask>& replacingTasks) const {
    std::set<QString> replacingNames;
    for (const PointCloudLoadTask& task : replacingTasks) replacingNames.insert(task.config.name);
    std::vector<sensor_msgs::PointCloud2::Ptr> clouds;
    QMutexLocker locker(&dataMutex_);
    for (const auto& entry : configs_) {
        const PointCloudConfig& config = entry.second;
        if (!isVisibleOnFloor(config, currentFloor_) ||
            replacingNames.count(entry.first) != 0) {
            continue;
        }
        const auto cloud = pointClouds_.find(entry.first);
        if (cloud != pointClouds_.end() && cloud->second) clouds.push_back(cloud->second);
    }
    return clouds;
}

}  // namespace forklift_nav

/**
 * @file point_cloud_manager.h
 * @brief 点云管理器 - 模块化点云加载和发布功能（已优化：后台线程加载 + OpenMP并行变换）
 */
#ifndef POINT_CLOUD_MANAGER_H
#define POINT_CLOUD_MANAGER_H

#include <QObject>
#include <QString>
#include <QStringList>
#include <QThread>
#include <QMutex>
#include <QMutexLocker>
#include <QtGlobal>
#include <atomic>
#include <map>
#include <vector>
#include <string>
#include <memory>

#include <ros/ros.h>
#include <sensor_msgs/PointCloud2.h>
#include <tf/transform_listener.h>

namespace forklift_nav {

/**
 * @brief 单个点云文件配置
 */
struct PointCloudConfig {
    QString pcdFile;           // PCD文件路径
    QString name;               // 点云名称
    int floor;                  // 对应楼层
    double translation[3];      // 平移 [x, y, z]
    double rotation[4];         // 四元数 [x, y, z, w]
    bool visible;               // 是否可见

    PointCloudConfig()
        : floor(1), visible(true) {
        translation[0] = translation[1] = translation[2] = 0.0;
        rotation[0] = rotation[1] = rotation[2] = 0.0;
        rotation[3] = 1.0;
    }
};

/**
 * @brief 单个点云加载任务
 */
struct PointCloudLoadTask {
    QString filePath;
    PointCloudConfig config;
};

/**
 * @brief 单个点云加载结果
 */
struct PointCloudLoadResult {
    PointCloudConfig config;
    bool success = false;
    QString error;
    sensor_msgs::PointCloud2::Ptr cloud;
};

/** A self-contained request submitted to the background loader. */
struct PointCloudLoadRequest {
    quint64 generationId = 0;
    std::vector<PointCloudLoadTask> tasks;
    std::vector<sensor_msgs::PointCloud2::Ptr> existingVisibleClouds;
    int decimationFactor = 1;
};

/** Results and display messages produced entirely off the GUI thread. */
struct PointCloudBatchResult {
    quint64 generationId = 0;
    bool cancelled = false;
    int totalCount = 0;
    std::vector<PointCloudLoadResult> results;
    sensor_msgs::PointCloud2::Ptr combinedCloud;
    sensor_msgs::PointCloud2::Ptr displayCloud;
};

/**
 * @brief 点云加载 Worker（后台线程）
 *
 * 在独立线程中执行点云加载、变换操作，避免阻塞主线程。
 */
class PointCloudLoadWorker : public QThread {
    Q_OBJECT

public:
    explicit PointCloudLoadWorker(QObject* parent = nullptr);
    ~PointCloudLoadWorker() override;

    /** Configure one batch before starting the inherited QThread. */
    bool startBatch(const PointCloudLoadRequest& request);

    /** Cooperative cancellation. The GUI thread never waits here. */
    void requestCancel();

signals:
    void batchLoadProgress(quint64 generationId, int current, int total);
    void batchLoadFinished(const PointCloudBatchResult& result);

protected:
    void run() override;

private:
    /**
     * @brief 加载单个PCD文件（工作线程中执行）
     */
    bool loadPcdFile(const QString& filePath, const PointCloudConfig& config,
                     sensor_msgs::PointCloud2::Ptr& outCloud, QString* error);

    /**
     * @brief 应用坐标变换（OpenMP并行版本）
     */
    void applyTransformParallel(sensor_msgs::PointCloud2& cloud, const PointCloudConfig& config);

    static bool validateXYZFloat32(const sensor_msgs::PointCloud2& cloud, QString* error);
    static sensor_msgs::PointCloud2Ptr mergeClouds(
        const std::vector<sensor_msgs::PointCloud2::Ptr>& clouds, int decimationFactor);

    PointCloudLoadRequest request_;
    QMutex requestMutex_;
    std::atomic<bool> cancelRequested_{false};
};

/**
 * @brief 点云管理器
 *
 * 负责：
 * 1. 加载单个或多个PCD文件（后台线程）
 * 2. 解析YAML配置文件中的变换参数
 * 3. 将PCD转换为sensor_msgs::PointCloud2并发布到/points_map_deploy话题
 * 4. 管理点云显示状态
 *
 * @note 已优化：使用后台线程加载，OpenMP并行变换
 */
class PointCloudManager : public QObject {
    Q_OBJECT

public:
    // Zero is reserved for the runtime "all floors" filter. Negative values are valid floors.
    static constexpr int kAllFloors = 0;

    static PointCloudManager& instance();

    /**
     * @brief 加载单个PCD文件（异步，后台线程执行）
     * @param filePath PCD文件路径
     * @param floor 对应楼层
     * @param translation 平移参数 [x, y, z]
     * @param rotation 四元数 [x, y, z, w]
     */
    void loadSinglePcdAsync(const QString& filePath, int floor = 1,
                            const double translation[3] = nullptr,
                            const double rotation[4] = nullptr);

    /**
     * @brief 加载多个PCD文件（异步，后台线程执行）
     * @param yamlPath YAML配置文件路径
     * @param pcdDir PCD文件所在目录（相对于YAML）
     */
    void loadMultiplePcdAsync(const QString& yamlPath, const QString& pcdDir = QString());

    /**
     * @brief 从目录加载所有PCD文件（异步，后台线程执行）
     * @param dirPath 目录路径
     * @param floor 楼层号
     */
    void loadDirectoryPcdAsync(const QString& dirPath, int floor = 1);

    /** Submit selected PCD files through the same asynchronous path as YAML imports. */
    void loadFilesAsync(const QStringList& filePaths, int floor = 1);

    /** Submit a fully specified load request. Returns false when another batch is active. */
    bool startLoad(PointCloudLoadRequest request);

    /**
     * @brief 同步加载单个PCD文件（保留兼容性，小文件用）
     * @return 是否加载成功
     */
    bool loadSinglePcd(const QString& filePath, int floor = 1,
                       const double translation[3] = nullptr,
                       const double rotation[4] = nullptr);

    /**
     * @brief 同步加载多个PCD文件（保留兼容性）
     * @return 是否加载成功
     */
    bool loadMultiplePcd(const QString& yamlPath, const QString& pcdDir = QString());

    /**
     * @brief 同步从目录加载所有PCD文件（保留兼容性）
     * @return 成功加载的数量
     */
    int loadDirectoryPcd(const QString& dirPath, int floor = 1);

    /**
     * @brief 清除所有已加载的点云
     */
    void clearAll();

    /**
     * @brief 设置楼层点云显示状态
     * @param floor 楼层
     * @param visible 是否显示
     */
    void setFloorVisible(int floor, bool visible);

    /**
     * @brief 设置当前选中的楼层（用于过滤显示）
     * @param floor 楼层号，0表示显示全部楼层；非零值为实际楼层
     */
    void setCurrentFloor(int floor);

    /**
     * @brief 获取当前选中的楼层
     */
    int getCurrentFloor() const { return currentFloor_; }

    /**
     * @brief 设置所有点云显示状态
     * @param visible 是否显示
     */
    void setAllVisible(bool visible);

    /**
     * @brief 设置单个点云显示状态
     * @param name 点云名称
     * @param visible 是否显示
     * @return 是否设置成功
     */
    bool setPointCloudVisible(const QString& name, bool visible);

    /**
     * @brief 获取当前加载的点云数量
     */
    int getPointCloudCount() const;

    /**
     * @brief 获取指定楼层的点云数量
     */
    int getPointCloudCountByFloor(int floor) const;

    /**
     * @brief 获取已加载的点云列表
     */
    QStringList getLoadedPointClouds() const;

    /**
     * @brief 获取点云配置
     */
    const PointCloudConfig* getConfig(const QString& name) const;

    /**
     * @brief 获取所有点云配置的线程安全快照
     */
    std::map<QString, PointCloudConfig> getAllConfigs() const;

    /**
     * @brief 是否有点云数据
     */
    bool hasData() const;

    /**
     * @brief 发布所有可见的点云
     */
    void publishAll();

    /**
     * @brief 发布降采样后的所有可见点云（在后台线程完成降采样）
     */
    void publishAllDownsampled();

    /**
     * @brief 获取当前点云数据的ROS消息（已降采样）
     */
    sensor_msgs::PointCloud2ConstPtr getCombinedPointCloud() const;

    /**
     * @brief 获取原始点云数据（未降采样，用于高精度导出）
     * @param floor 楼层过滤，0表示全部楼层；非零值为实际楼层
     * @return 原始点云数据
     */
    sensor_msgs::PointCloud2Ptr getOriginalPointCloud(int floor = kAllFloors) const;

    /**
     * @brief 获取去除地面后的点云数据
     * @param floor 楼层过滤，0表示全部楼层；非零值为实际楼层
     * @param gridSize 网格大小（米），按xy划分区域的尺寸
     * @param heightThreshold 地面去除高度阈值（米），默认0.1m（10cm）
     * @param nearGridTargetDensity 近区域目标密度（个/平方米）
     * @param farGridTargetDensity 远区域目标密度（个/平方米）
     * @param gridBoundarySize 近远区域边界（米），<=0 表示不启用密度增强
     * @return 去除地面后的点云数据
     */
    sensor_msgs::PointCloud2Ptr getPointCloudWithoutFloor(int floor = kAllFloors,
                                                          double gridSize = 1.0,
                                                          double heightThreshold = 0.1,
                                                          double nearGridTargetDensity = 0.0,
                                                          double farGridTargetDensity = 0.0,
                                                          double gridBoundarySize = 1.0) const;

    /**
     * @brief 检查是否正在加载
     */
    bool isLoading() const;

    /**
     * @brief 请求取消当前加载，不阻塞 GUI 线程
     */
    void cancelLoading();

signals:
    void pointCloudLoaded(const QString& name, int floor);
    void pointCloudRemoved(const QString& name);
    void pointCloudVisibilityChanged(int floor, bool visible);
    void allPointCloudsCleared();
    void loadError(const QString& error);
    void loadStarted(quint64 generationId, int total);
    void loadProgress(int current, int total);
    void loadBatchFinished(quint64 generationId, bool success, int successCount,
                           int totalCount, const QStringList& failedFiles);
    void loadCancelled(quint64 generationId);
    void loadFinished(bool success, const QString& message);

private:
    explicit PointCloudManager(QObject* parent = nullptr);
    ~PointCloudManager() override;

    PointCloudManager(const PointCloudManager&) = delete;
    PointCloudManager& operator=(const PointCloudManager&) = delete;

    /**
     * @brief 内部加载PCD文件并转换为PointCloud2（同步版本）
     */
    bool loadPcdFile(const QString& filePath, PointCloudConfig& config);

    /**
     * @brief 解析YAML配置文件
     */
    bool parseYamlConfig(const QString& yamlPath, std::vector<PointCloudConfig>& configs);

    /**
     * @brief 应用坐标变换（优化：OpenMP并行）
     */
    void applyTransformParallel(sensor_msgs::PointCloud2& cloud, const PointCloudConfig& config);

    /**
     * @brief 应用坐标变换（const版本，使用可修改的本地拷贝）
     */
    static void applyTransformParallelConst(sensor_msgs::PointCloud2& cloud, const PointCloudConfig& config);

    /**
     * @brief 合并所有可见点云
     */
    sensor_msgs::PointCloud2Ptr combinePointClouds() const;

    /**
     * @brief 合并并降采样所有可见点云（用于后台线程发布）
     */
    sensor_msgs::PointCloud2Ptr combinePointCloudsDownsampled() const;

    /**
     * @brief 发布单个点云
     */
    void publishPointCloud(const QString& name, const sensor_msgs::PointCloud2& cloud);

    /**
     * @brief 下采样点云数据
     */
    sensor_msgs::PointCloud2Ptr downsamplePointCloud(const sensor_msgs::PointCloud2::Ptr& cloud,
                                                    int decimation_factor) const;

    /**
     * @brief 加载原始PCD文件（不降采样）
     */
    bool loadOriginalPcdFile(const QString& filePath, const PointCloudConfig& config,
                            sensor_msgs::PointCloud2::Ptr& outCloud) const;

    /**
     * @brief 去除地面点云（按区域划分，去除每个区域最低高度到最低高度+threshold的点）
     * @param cloud 输入点云
     * @param gridSize 网格大小（米）
     * @param heightThreshold 高度阈值（米）
     * @param nearGridTargetDensity 近区域目标密度（个/平方米）
     * @param farGridTargetDensity 远区域目标密度（个/平方米）
     * @param gridBoundarySize 近远区域边界（米），<=0 表示不启用密度增强
     * @return 去除地面后的点云
     */
    sensor_msgs::PointCloud2Ptr removeFloorByGrid(const sensor_msgs::PointCloud2::Ptr& cloud,
                                                  double gridSize,
                                                  double heightThreshold,
                                                  double nearGridTargetDensity = 0.0,
                                                  double farGridTargetDensity = 0.0,
                                                  double gridBoundarySize = 1.0) const;

    /**
     * @brief 处理后台加载完成的结果（在主线程执行）
     */
    void onBatchLoadProgress(quint64 generationId, int current, int total);
    void onBatchLoadFinished(const PointCloudBatchResult& result);
    std::vector<sensor_msgs::PointCloud2::Ptr> snapshotVisibleClouds(
        const std::vector<PointCloudLoadTask>& replacingTasks) const;

    ros::NodeHandle nh_;
    ros::Publisher pointsMapPublisher_;
    ros::Publisher pointsMapDownsampledPublisher_;  // 降采样后的点云发布器

    PointCloudLoadWorker* loadWorker_;

    mutable QMutex dataMutex_;
    std::map<QString, PointCloudConfig> configs_;
    std::map<QString, sensor_msgs::PointCloud2::Ptr> pointClouds_;
    std::map<int, bool> floorVisibility_;
    int currentFloor_;
    int decimation_factor_;
    int loadingSuccessCount_;
    int loadingTotalCount_;
    enum class LoadState { Idle, Loading, Cancelling };
    mutable QMutex loadMutex_;
    LoadState loadState_ = LoadState::Idle;
    quint64 nextGenerationId_ = 1;
    quint64 activeGenerationId_ = 0;

    mutable bool initialized_;
};

}  // namespace forklift_nav

Q_DECLARE_METATYPE(forklift_nav::PointCloudBatchResult)

#endif  // POINT_CLOUD_MANAGER_H

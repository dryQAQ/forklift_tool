/**
 * @file virtual_path_handler.h
 * @brief 虚拟路径功能处理器
 * 
 * 提供虚拟路径（推荐路径）功能，支持：
 * - 根据框选的站点生成虚拟路径
 * - 发布虚拟路径到RViz显示
 * - 切换路径方向（双向/单向）
 * - 将虚拟路径转换为真实路径
 */
#ifndef VIRTUAL_PATH_HANDLER_H
#define VIRTUAL_PATH_HANDLER_H

#include <QObject>
#include <QPointF>
#include <QTimer>
#include <vector>
#include <set>
#include <ros/publisher.h>
#include <ros/node_handle.h>
#include <visualization_msgs/Marker.h>

namespace forklift_nav {

class MapManager;

/**
 * @brief 虚拟路径处理器
 * 
 * 封装虚拟路径模式的所有状态和逻辑：
 * - 管理虚拟路径列表
 * - 生成、发布、清除虚拟路径
 * - 切换路径方向
 * - 将虚拟路径转换为真实路径
 */
class VirtualPathHandler : public QObject {
    Q_OBJECT

public:
    explicit VirtualPathHandler(QObject* parent = nullptr);
    ~VirtualPathHandler() override;

    // 设置地图管理器
    void setMapManager(MapManager* manager);

    // 生成虚拟路径（根据框选的站点）
    void generatePaths(const std::vector<int>& stationIds);

    // 发布虚拟路径到RViz
    void publish();

    // 清除虚拟路径
    void clear();

    // 循环切换方向
    void cycleDirection();

    // 转换为真实路径
    void convertToReal();

    // 刷新虚拟路径显示（站点位置改变后调用）
    void refreshPaths();

    // 检查是否有虚拟路径
    bool hasPaths() const { return !virtualPaths_.empty(); }

    // 立即发布（同步方式，用于快速切换方向）
    void publishImmediate();

signals:
    void pathsChanged();
    void pathsConverted(const std::vector<std::pair<int, int>>& addedPaths);

private:
    // 虚拟路径结构
    struct VirtualPath {
        int fromId;
        int toId;
        enum class Direction { BIDIRECTIONAL, TO_TARGET, FROM_TARGET } direction;
        bool isStraight;
    };

    void publishPaths();
    void clearDisplay();
    void executeDelayedPublish(const std::vector<VirtualPath>& pathsToPublish);

    // 辅助函数
    visualization_msgs::Marker createArrowMarker(double x1, double y1, double x2, double y2, int id, bool isStraight);
    visualization_msgs::Marker createTransparentMarker(int id);

    MapManager* mapManager_;
    std::vector<VirtualPath> virtualPaths_;
    ros::NodeHandle nh_;
    ros::Publisher virtualPathPub_;
    QTimer* delayedPublishTimer_;  // 延迟发布定时器
};

} // namespace forklift_nav

#endif // VIRTUAL_PATH_HANDLER_H

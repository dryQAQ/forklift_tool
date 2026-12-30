/**
 * @file rviz_marker_publisher.h
 * @brief RViz标记发布器
 *
 * 提供地图编辑模式的RViz标记发布功能，包括：
 * - 站点标记：文字标签、Yaw箭头、Pitch箭头、Roll箭头、黄色球体
 * - 路径标记：根据类型显示不同颜色
 * - 清除所有标记
 */
#ifndef RVIZ_MARKER_PUBLISHER_H
#define RVIZ_MARKER_PUBLISHER_H

#include <QObject>
#include <QTimer>
#include <QSet>
#include <ros/publisher.h>
#include <ros/node_handle.h>
#include <visualization_msgs/MarkerArray.h>
#include <geometry_msgs/Point.h>
#include <vector>
#include <memory>

namespace forklift_nav {

class MapManager;
class RvizEmbedWidget;
struct Station;
struct OutgoingPath;
enum class EPathType;

/**
 * @brief 框选整体旋转的"原位置"幽灵标记数据
 *
 * 整体旋转预览期间，站点本体已移到新位置，为便于对比旋转前后，
 * 用蓝色半透明球体 + 朝向箭头在基线位置绘制"原位置"幽灵标记。
 * 数据来自进入预览时的基线快照，不参与旋转变换、不标脏、不进撤销栈。
 */
struct GroupRotateOriginMarker {
    int stationId = -1;
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    double qx = 0.0;
    double qy = 0.0;
    double qz = 0.0;
    double qw = 1.0;
};

/**
 * @brief 框选整体旋转的"原位置"路线段（两端基线坐标）
 *
 * 用于在基线位置绘制选区涉及的路网连线，便于观察旋转后路径如何变化。
 */
struct GroupRotateOriginPath {
    double fromX = 0.0;
    double fromY = 0.0;
    double fromZ = 0.0;
    double toX = 0.0;
    double toY = 0.0;
    double toZ = 0.0;
};

/**
 * @brief RViz标记发布器
 *
 * 封装所有RViz标记的发布逻辑：
 * - 站点标记（文字、箭头、球体）
 * - 路径标记（根据类型着色）
 * - 标记清除
 */
class RvizMarkerPublisher : public QObject {
    Q_OBJECT

public:
    explicit RvizMarkerPublisher(QObject* parent = nullptr);
    ~RvizMarkerPublisher() override;

    /**
     * @brief 设置地图管理器
     */
    void setMapManager(MapManager* manager);

    /**
     * @brief 设置RViz部件
     */
    void setRvizWidget(RvizEmbedWidget* widget);

    /**
     * @brief 发布所有标记
     * @param currentFloor 当前楼层
     */
    void publish(int currentFloor);

    /**
     * @brief 清除所有标记
     */
    void clearAll();

    /**
     * @brief 增量刷新指定站点（仅更新位置，不重绘所有标记）
     * @param stationIds 需要更新的站点ID列表
     */
    void updateStations(const std::vector<int>& stationIds);

    /**
     * @brief 删除指定路径的标记（用于局部更新，删除指定路径标记）
     * @param paths 要删除的路径列表 (fromId, toId)
     */
    void deletePaths(const std::vector<std::pair<int, int>>& paths);

    /**
     * @brief 添加指定路径的标记（用于局部更新，添加路径标记）
     * @param paths 要添加的路径列表 (fromId, toId)
     */
    void addPaths(const std::vector<std::pair<int, int>>& paths);

    /**
     * @brief 发布曲线路径预览标记
     * @param startPos 起点位置
     * @param endPos 终点位置
     * @param cp1 控制点1位置
     * @param cp2 控制点2位置
     * @param curvePoints 曲线采样点
     * @param stationPositions 虚拟站点位置 (x, y, z)
     */
    void publishCurvePathPreview(const QPointF& startPos, const QPointF& endPos,
                                const QPointF& cp1, const QPointF& cp2,
                                const std::vector<QPointF>& curvePoints,
                                const std::vector<QVector3D>& stationPositions);

    /**
     * @brief 清除曲线路径预览标记
     */
    void clearCurvePathPreview();

    /**
     * @brief 发布多选站点预览标记（用于曲线编辑时突出显示中间站点）
     * @param stationIds 需要突出显示的站点ID列表
     */
    void publishMultiSelectPreview(const std::vector<int>& stationIds);

    /**
     * @brief 清除多选站点预览标记
     */
    void clearMultiSelectPreview();

    /**
     * @brief 发布框选整体旋转的"原位置"幽灵标记（蓝色球体 + 朝向箭头 + 路线连线）
     * @param markers 各站点在旋转前的位姿（来自基线快照）
     * @param paths   选区内涉及的路线段（两端基线坐标）
     */
    void publishGroupRotateOrigin(const std::vector<GroupRotateOriginMarker>& markers,
                                  const std::vector<GroupRotateOriginPath>& paths);

    /**
     * @brief 清除框选整体旋转的"原位置"幽灵标记
     */
    void clearGroupRotateOrigin();

    /**
     * @brief 设置在基础地图标记中需要临时隐藏的站点
     * @param stationIds 需要隐藏本体显示的站点ID列表
     */
    void setTemporarilyHiddenStations(const std::vector<int>& stationIds);

    /**
     * @brief 清除临时隐藏站点集合
     */
    void clearTemporarilyHiddenStations();

    /**
     * @brief 获取发布者是否有效
     */
    bool isValid() const;

    /**
     * @brief 获取当前楼层
     */
    int getCurrentFloor() const { return currentFloor_; }

    /**
     * @brief 设置当前楼层
     */
    void setCurrentFloor(int floor) { currentFloor_ = floor; }

    /**
     * @brief 强制立即刷新所有待处理的更新
     */
    void flushPendingUpdates();

signals:
    void publishCompleted(int totalMarkers, int stationCount, int pathCount);

private:
    // 初始化发布者
    void initializePublishers();

    // 清除所有标记
    void deleteAllMarkers();

    // 发布站点标记
    void publishStationMarkers(const std::vector<Station*>& stations, int currentFloor, int& stationCount);

    // 发布单个站点标记
    void publishSingleStationMarker(const Station* station, int& markerId);

    // 发布路径标记
    void publishPathMarkers(const std::vector<Station*>& stations, int currentFloor);

    // 发布单个路径标记
    void publishSinglePathMarker(const Station* fromStation, const OutgoingPath& path,
                                int currentFloor, int& markerId);

    // 计算欧拉角
    void computeEulerAngles(double qx, double qy, double qz, double qw,
                           double& yaw, double& pitch, double& roll);

    // 计算旋转矩阵
    void computeRotationMatrix(double qx, double qy, double qz, double qw,
                              double& r00, double& r01, double& r02,
                              double& r10, double& r11, double& r12,
                              double& r20, double& r21, double& r22);

    // 执行待处理的更新（双缓冲核心）
    void doUpdateStations(const QSet<int>& stationIds);

    MapManager* mapManager_;
    RvizEmbedWidget* rvizWidget_;
    int currentFloor_;  // 当前楼层

    // 双缓冲机制
    QSet<int> pendingStationIds_;  // 待更新的站点ID集合
    QTimer* flushTimer_;  // 批量刷新定时器
    QSet<int> temporarilyHiddenStationIds_;  // 曲线编辑期间临时隐藏的基础站点本体

    // 发布者
    ros::NodeHandle nh_;
    ros::Publisher markerPub_;
    ros::Publisher curvePreviewPub_;  // 独立的曲线预览发布者
    ros::Publisher multiSelectPub_;  // 多选站点预览发布者
    ros::Publisher groupRotateOriginPub_;  // 整体旋转"原位置"幽灵标记发布者
    bool initialized_;
};

} // namespace forklift_nav

#endif // RVIZ_MARKER_PUBLISHER_H

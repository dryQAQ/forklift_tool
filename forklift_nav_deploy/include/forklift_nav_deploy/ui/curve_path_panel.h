/**
 * @file curve_path_panel.h
 * @brief 曲线路径编辑浮动面板
 *
 * 提供在RViz中直接交互编辑曲线路径的功能：
 * - 浮动面板显示参数配置
 * - 在RViz中实时预览曲线、控制点和虚拟站点
 * - Ctrl+左键拖拽控制点调整曲线形状
 * - 点击确定后创建虚拟站点和路径
 */
#ifndef CURVE_PATH_PANEL_H
#define CURVE_PATH_PANEL_H

#include <QWidget>
#include <QFrame>
#include <QLabel>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QRadioButton>
#include <QPushButton>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPointF>
#include <QPoint>
#include <QTimer>
#include <QVector3D>
#include <vector>

namespace forklift_nav {

class MapManager;
class RvizMarkerPublisher;
class OperationManager;

/**
 * @brief 曲线路径编辑浮动面板
 *
 * 放置在RViz旁边，提供参数配置和交互控制。
 * 所有可视化（曲线、控制点、虚拟站点）都在RViz中显示。
 */
class CurvePathPanel : public QFrame {
    Q_OBJECT

public:
    /**
     * @brief 构造函数
     * @param parent 父控件
     */
    explicit CurvePathPanel(QWidget* parent = nullptr);

    /**
     * @brief 设置地图管理器
     */
    void setMapManager(MapManager* manager);

    /**
     * @brief 设置操作管理器（用于撤销/恢复）
     */
    void setOperationManager(OperationManager* manager);

    /**
     * @brief 设置RViz标记发布器
     */
    void setMarkerPublisher(RvizMarkerPublisher* publisher);

    /**
     * @brief 设置当前楼层
     */
    void setCurrentFloor(int floor);

    /**
     * @brief 显示面板
     */
    void showPanel();

    /**
     * @brief 隐藏面板
     */
    void hidePanel();

    /**
     * @brief 面板是否可见
     */
    bool isPanelVisible() const { return isVisible(); }

    /**
     * @brief 获取创建的站点ID列表
     */
    std::vector<int> getCreatedStationIds() const { return createdStationIds_; }

    /**
     * @brief 获取创建的路径列表
     */
    std::vector<std::pair<int, int>> getCreatedPaths() const { return createdPaths_; }

    /**
     * @brief 获取控制点位置
     */
    QPointF getControlPoint1() const { return controlPoint1_; }
    QPointF getControlPoint2() const { return controlPoint2_; }

    /**
     * @brief 设置控制点位置
     */
    void setControlPoints(const QPointF& cp1, const QPointF& cp2);

    /**
     * @brief 设置初始站点ID（用于框选两个站点后打开面板）
     * @param startId 起始站点ID，-1表示不设置
     * @param endId 终点站点ID，-1表示不设置
     */
    void setInitialStationIds(int startId, int endId);

    /**
     * @brief 设置多选站点列表（用于框选多个站点后打开曲线编辑）
     * 曲线将穿过所有框选的点，使用距离最远的两个点作为起点和终点
     * @param stationIds 框选的站点ID列表
     */
    void setSelectedStationIds(const std::vector<int>& stationIds);

    /**
     * @brief 根据一组已连接站点进入二次编辑模式
     * @param stationIds 按路径顺序排列的站点ID列表，首尾作为起终点，中间点参与重新拟合
     */
    void setEditStationSequence(const std::vector<int>& stationIds);

    /**
     * @brief 获取当前曲线编辑模式下需要保留显示的端点站点ID
     * 多选模式返回最远的两个站点；二次编辑模式返回首尾站点。
     */
    std::vector<int> getPreviewEndpointStationIds() const;

private:
    std::vector<int> getOrderedStationIdsForFitting(const std::vector<int>& stationIds) const;
    std::vector<int> getTopologyOrderedStationIds(const std::vector<int>& stationIds) const;
    bool isNoOpCurveReedit(const std::vector<QVector3D>& middleStationPositions, int startId, int endId) const;
    void resetControlPoints();

signals:
    /**
     * @brief 曲线创建完成信号
     */
    void curvePathCreated(const std::vector<int>& stationIds,
                          const std::vector<std::pair<int, int>>& paths);

    /**
     * @brief 取消信号
     */
    void curvePathCancelled();

    /**
     * @brief 预览更新请求信号
     */
    void previewUpdateRequested();

    /**
     * @brief 控制点改变信号 - 当控制点位置改变时发出
     */
    void controlPointsChanged(const QPointF& cp1, const QPointF& cp2);

public slots:
    /**
     * @brief 更新预览（在RViz中重新绘制）
     */
    void updatePreview();

    /**
     * @brief 更新控制点坐标显示
     */
    void updateControlPointDisplay(const QPointF& cp1, const QPointF& cp2);

private slots:
    void onStartStationIdChanged();
    void onEndStationIdChanged();
    void onControlPoint1XChanged();
    void onControlPoint1YChanged();
    void onControlPoint2XChanged();
    void onControlPoint2YChanged();
    void onSegmentSpacingChanged();
    void onConfirmClicked();
    void onCancelClicked();
    void onResetControlPointsClicked();
    void onAutoOptimizeClicked();  // 一键部署最优曲线路径

private:
    // 计算最优控制点位置（基于相邻站点的方向）
    QPointF calculateOptimalControlPoint1() const;
    QPointF calculateOptimalControlPoint2() const;

    // 调整控制点以穿过多选站点
    void adjustControlPointsForMultiSelect();
    QPointF clampToRange(const QPointF& point, const QPointF& center, double maxOffset);
    // 节流定时器（限制预览更新频率为5Hz）
    QTimer* previewThrottleTimer_;
    bool previewDirty_;  // 标记是否有待处理的更新

    // 常量
    static constexpr int TITLE_BAR_HEIGHT = 40;  // 标题栏高度，用于拖拽判断
    static constexpr int PREVIEW_THROTTLE_MS = 200;  // 5Hz = 200ms间隔

    // 初始化UI
    void setupUi();

    // 鼠标事件处理（用于面板拖拽）
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void hideEvent(QHideEvent* event) override;  // 窗口隐藏事件
    bool isDragging_;
    QPoint dragStartPos_;
    QPoint windowStartPos_;

    // 验证输入
    bool validateInputs();

    // 生成曲线采样点
    std::vector<QPointF> generateCurvePoints();

    // 初始化默认控制点
    void initializeDefaultControlPoints();

    // 沿曲线按间距插入站点 (返回 x, y, z)
    std::vector<QVector3D> insertStationsAlongCurve(double spacing) const;

    // 计算站点朝向
    double calculateYaw(const QPointF& prev, const QPointF& current) const;

    // 更新曲线信息显示
    void updateCurveInfo();

    // 发布预览标记到RViz
    void publishPreviewMarkers();

    // 计算贝塞尔曲线点
    QPointF calculateBezierPoint(float t, const QPointF& p0, const QPointF& p1,
                                 const QPointF& p2, const QPointF& p3) const;

    // 地图管理器
    MapManager* mapManager_;

    // 操作管理器（用于撤销/恢复）
    OperationManager* operationManager_;

    // RViz标记发布器
    RvizMarkerPublisher* markerPublisher_;

    // 当前楼层
    int currentFloor_;

    // UI组件
    QLabel* titleLabel_;
    QSpinBox* startStationIdBox_;
    QSpinBox* endStationIdBox_;
    QDoubleSpinBox* cp1XSpinBox_;
    QDoubleSpinBox* cp1YSpinBox_;
    QDoubleSpinBox* cp2XSpinBox_;
    QDoubleSpinBox* cp2YSpinBox_;
    QDoubleSpinBox* segmentSpacingBox_;
    QLabel* stationCountLabel_;
    QLabel* curveLengthLabel_;
    QPushButton* confirmBtn_;
    QPushButton* cancelBtn_;
    QPushButton* resetCpBtn_;
    QPushButton* autoOptimizeBtn_;  // 一键部署最优曲线路径按钮

    // 端点位置
    QPointF startPosition_;
    QPointF endPosition_;
    double startZ_;
    double endZ_;
    bool endpointsValid_;

    // 控制点位置
    QPointF controlPoint1_;
    QPointF controlPoint2_;

    // 创建结果
    std::vector<int> createdStationIds_;
    std::vector<std::pair<int, int>> createdPaths_;
    std::vector<std::pair<int, int>> deletedPaths_;  // 被删除的原有路径

    // 多选站点列表（用于曲线穿过所有框选点）
    std::vector<int> selectedStationIds_;

    // 曲线采样点缓存
    std::vector<QPointF> sampledPoints_;
};

} // namespace forklift_nav

#endif // CURVE_PATH_PANEL_H

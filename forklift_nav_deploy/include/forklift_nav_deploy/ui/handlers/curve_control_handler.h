/**
 * @file curve_control_handler.h
 * @brief 曲线控制点拖拽处理器
 *
 * 处理在RViz中拖拽曲线控制点的功能：
 * - 检测Ctrl+左键点击控制点
 * - 拖拽时实时更新控制点位置
 * - 发布预览标记到RViz
 */
#ifndef CURVE_CONTROL_HANDLER_H
#define CURVE_CONTROL_HANDLER_H

#include <QObject>
#include <QPointF>
#include <vector>
#include <ros/publisher.h>
#include <ros/node_handle.h>

namespace forklift_nav {

class CurvePathPanel;
class RvizEmbedWidget;

/**
 * @brief 曲线控制点拖拽状态
 */
enum class CurveControlState {
    INACTIVE,      // 未激活
    DRAGGING_CP1,  // 正在拖拽控制点1
    DRAGGING_CP2   // 正在拖拽控制点2
};

/**
 * @brief 曲线控制点拖拽处理器
 *
 * 管理曲线控制点的交互：
 * - 检测鼠标点击是否在控制点上
 * - 处理拖拽事件
 * - 与CurvePathPanel同步状态
 */
class CurveControlHandler : public QObject {
    Q_OBJECT

public:
    explicit CurveControlHandler(QObject* parent = nullptr);
    ~CurveControlHandler() override;

    /**
     * @brief 设置RViz部件
     */
    void setRvizWidget(RvizEmbedWidget* widget);

    /**
     * @brief 设置关联的面板
     */
    void setCurvePathPanel(CurvePathPanel* panel);

    /**
     * @brief 激活控制点编辑模式
     */
    void activate();

    /**
     * @brief 停用控制点编辑模式
     */
    void deactivate();

    /**
     * @brief 是否处于激活状态
     */
    bool isActive() const { return isActive_; }

    /**
     * @brief 是否正在拖拽
     */
    bool isDragging() const { return currentState_ != CurveControlState::INACTIVE; }

    /**
     * @brief 设置控制点位置
     */
    void setControlPoints(const QPointF& cp1, const QPointF& cp2);

    /**
     * @brief 获取控制点位置
     */
    QPointF getControlPoint1() const { return controlPoint1_; }
    QPointF getControlPoint2() const { return controlPoint2_; }

    /**
     * @brief 开始拖拽
     * @param worldPos 世界坐标位置
     * @return true 如果成功开始拖拽
     */
    bool startDrag(const QPointF& worldPos);

    /**
     * @brief 更新拖拽位置
     * @param worldPos 世界坐标位置
     */
    void updateDrag(const QPointF& worldPos);

    /**
     * @brief 结束拖拽
     */
    void endDrag();

    /**
     * @brief 清除控制点
     */
    void clearControlPoints();

signals:
    /**
     * @brief 控制点位置改变信号
     */
    void controlPointChanged(const QPointF& cp1, const QPointF& cp2);

    /**
     * @brief 拖拽开始信号
     */
    void dragStarted();

    /**
     * @brief 拖拽结束信号
     */
    void dragEnded();

private:
    /**
     * @brief 检测点击位置是否在控制点热区内
     * @param worldPos 世界坐标位置
     * @return 1=CP1, 2=CP2, 0=不在任何控制点上
     */
    int hitTestControlPoint(const QPointF& worldPos);

    /**
     * @brief 发布控制点标记到RViz
     */
    void publishControlPointMarkers();

    /**
     * @brief 清除控制点标记
     */
    void clearControlPointMarkers();

    // 常量
    static constexpr double CONTROL_POINT_HIT_RADIUS = 0.5;  // 控制点热区半径（米）

    // 状态
    bool isActive_;
    CurveControlState currentState_;

    // 控制点位置
    QPointF controlPoint1_;
    QPointF controlPoint2_;

    // RViz部件
    RvizEmbedWidget* rvizWidget_;

    // 关联面板
    CurvePathPanel* curvePathPanel_;

    // ROS
    ros::NodeHandle nh_;
    ros::Publisher controlPointPub_;
};

} // namespace forklift_nav

#endif // CURVE_CONTROL_HANDLER_H

/**
 * @file ruler_measure_handler.h
 * @brief 测距功能处理器
 * 
 * 提供地图测距功能，支持：
 * - 点击设置起点
 * - 移动鼠标实时显示距离
 * - 点击固定终点
 * - 发布测距线到RViz显示
 */
#ifndef RULER_MEASURE_HANDLER_H
#define RULER_MEASURE_HANDLER_H

#include <QObject>
#include <QPointF>
#include <QLabel>
#include <QPointer>
#include <ros/node_handle.h>
#include <ros/publisher.h>

namespace forklift_nav {

class RvizEmbedWidget;

/**
 * @brief 测距功能处理器
 * 
 * 封装测距模式的所有状态和逻辑：
 * - 管理起点、终点位置
 * - 创建和管理测距信息标签
 * - 发布测距线到RViz
 * 
 * 使用方式：
 * 1. 创建实例，设置parent和rvizWidget
 * 2. 调用 start() 开始测距模式
 * 3. 处理鼠标事件，调用 onMouseMove() 和 onLeftClick()
 * 4. 调用 finish() 结束测距模式
 */
class RulerMeasureHandler : public QObject {
    Q_OBJECT

public:
    explicit RulerMeasureHandler(QWidget* parent = nullptr);
    ~RulerMeasureHandler() override;

    // 设置RViz部件（用于发布marker）
    void setRvizWidget(RvizEmbedWidget* widget);

    // 测距控制
    void start();
    void finish();
    bool isActive() const { return isActive_; }

    // 鼠标事件处理
    void onMouseMove(const QPointF& worldPos);
    void onLeftClick(const QPointF& worldPos);

    // 获取当前状态
    bool hasSecondClick() const { return rulerHasSecondClick_; }
    QPointF getStartPos() const { return rulerStartPos_; }
    QPointF getEndPos() const { return rulerEndPos_; }

signals:
    // 测距状态变化信号
    void measurementStarted();
    void measurementFinished();
    void measurementUpdated(const QPointF& start, const QPointF& end, double distance);

private:
    void publishRulerLine();
    void clearRulerLine();
    void updateInfoLabel();

    // 状态
    bool isActive_;
    bool rulerHasSecondClick_;
    bool rulerWaitingForSecondClick_;

    // 位置
    QPointF rulerStartPos_;
    QPointF rulerEndPos_;

    // UI
    // 父控件是画布（不是本对象），画布先于本对象销毁时指针会自动置空：
    // 用裸指针在析构里 deleteLater() 会踩已释放内存（用过一次测距后退出即崩）。
    QPointer<QLabel> rulerInfoLabel_;
    RvizEmbedWidget* rvizWidget_;
    ros::NodeHandle nh_;
    ros::Publisher rulerPub_;
};

} // namespace forklift_nav

#endif // RULER_MEASURE_HANDLER_H

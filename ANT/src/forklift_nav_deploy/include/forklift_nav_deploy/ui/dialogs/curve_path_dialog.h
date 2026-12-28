/**
 * @file curve_path_dialog.h
 * @brief 曲线路径编辑对话框
 *
 * 提供基于贝塞尔曲线的路径创建功能：
 * - 按站点序号指定起点和终点
 * - 通过拖拽控制点调整曲线形状
 * - 沿曲线按间距插入中间站点
 */
#ifndef CURVE_PATH_DIALOG_H
#define CURVE_PATH_DIALOG_H

#include <QDialog>
#include <QWidget>
#include <QLabel>
#include <QLineEdit>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QPushButton>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPointF>
#include <vector>
#include <memory>
#include "forklift_nav_deploy/core/enums.h"

namespace forklift_nav {

class MapManager;

/**
 * @brief 曲线预览画布
 *
 * 用于在对话框内实时预览贝塞尔曲线和控制点。
 * 支持 Ctrl+左键 拖拽控制点。
 */
class CurveCanvasWidget : public QWidget {
    Q_OBJECT

public:
    explicit CurveCanvasWidget(QWidget* parent = nullptr);

    // 设置曲线端点
    void setEndpoints(const QPointF& start, const QPointF& end);

    // 设置控制点
    void setControlPoints(const QPointF& cp1, const QPointF& cp2);

    // 获取控制点
    QPointF getControlPoint1() const { return controlPoint1_; }
    QPointF getControlPoint2() const { return controlPoint2_; }

    // 获取采样点数量
    int getSamplePointCount() const { return static_cast<int>(sampledPoints_.size()); }

    // 获取沿曲线插入的虚拟站点位置
    std::vector<QPointF> getInsertedStationPositions() const;

signals:
    void controlPoint1Changed(const QPointF& pos);
    void controlPoint2Changed(const QPointF& pos);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    // 计算贝塞尔曲线上的点
    QPointF calculateBezierPoint(float t, const QPointF& p0, const QPointF& p1,
                                   const QPointF& p2, const QPointF& p3) const;

    // 更新采样点
    void updateSampledPoints();

    // 初始化默认控制点
    void initializeDefaultControlPoints();

    // 坐标转换：世界坐标 -> 画布坐标
    QPointF worldToCanvas(const QPointF& worldPos) const;

    // 坐标转换：画布坐标 -> 世界坐标
    QPointF canvasToWorld(const QPointF& canvasPos) const;

    // 计算控制点热区半径（像素）
    static constexpr int CONTROL_POINT_HIT_RADIUS = 12;

    // 端点
    QPointF startPoint_;
    QPointF endPoint_;

    // 控制点
    QPointF controlPoint1_;
    QPointF controlPoint2_;

    // 采样点
    std::vector<QPointF> sampledPoints_;

    // 拖拽状态
    enum class DragMode { NONE, CONTROL_POINT_1, CONTROL_POINT_2 };
    DragMode dragMode_ = DragMode::NONE;

    // 世界坐标范围（用于坐标转换）
    QRectF worldBounds_;
    QPointF canvasOffset_;
    double canvasScale_;
};

/**
 * @brief 曲线路径对话框
 *
 * 提供创建曲线路径的用户界面：
 * - 输入起点和终点站点序号
 * - 选择路径方向（单向/双向）
 * - 通过画布拖拽控制点调整曲线
 * - 设置沿曲线的站点分割间距
 * - 点击确定后创建虚拟站点和路径
 */
class CurvePathDialog : public QDialog {
    Q_OBJECT

public:
    explicit CurvePathDialog(QWidget* parent = nullptr);
    ~CurvePathDialog() override;

    // 设置管理器
    void setMapManager(MapManager* manager);
    void setCurrentFloor(int floor) { currentFloor_ = floor; }

    // 获取创建的站点ID列表
    std::vector<int> getCreatedStationIds() const { return createdStationIds_; }

    // 获取创建的路径列表 (起点ID, 终点ID)
    std::vector<std::pair<int, int>> getCreatedPaths() const { return createdPaths_; }

signals:
    // 曲线创建完成信号
    void curvePathCreated(const std::vector<int>& stationIds,
                          const std::vector<std::pair<int, int>>& paths);

private slots:
    void onStartStationIdChanged();
    void onEndStationIdChanged();
    void onControlPoint1Changed();
    void onControlPoint2Changed();
    void onSegmentSpacingChanged();
    void onPreviewClicked();
    void onConfirmClicked();
    void updatePreview();
    void updateCurveInfo();

private:
    // 初始化UI
    void setupUi();

    // 初始化默认控制点
    void initializeDefaultControlPoints(const QPointF& start, const QPointF& end, QPointF& cp1, QPointF& cp2);

    // 验证输入
    bool validateInputs();

    // 获取站点位置
    QPointF getStationPosition(int stationId) const;

    // 生成曲线采样点
    std::vector<QPointF> generateCurvePoints() const;

    // 沿曲线按间距插入站点
    std::vector<QPointF> insertStationsAlongCurve(double spacing);

    // 计算站点朝向（基于曲线切线方向）
    double calculateYaw(const QPointF& prev, const QPointF& current) const;

    // 执行创建操作
    void executeCreation();

    // 地图管理器
    MapManager* mapManager_;
    int currentFloor_;

    // UI组件
    QSpinBox* startStationIdBox_;
    QSpinBox* endStationIdBox_;
    CurveCanvasWidget* previewCanvas_;
    QDoubleSpinBox* cp1XSpinBox_;
    QDoubleSpinBox* cp1YSpinBox_;
    QDoubleSpinBox* cp2XSpinBox_;
    QDoubleSpinBox* cp2YSpinBox_;
    QDoubleSpinBox* segmentSpacingBox_;
    QLabel* stationCountLabel_;
    QLabel* curveLengthLabel_;
    QPushButton* previewBtn_;
    QPushButton* confirmBtn_;
    QPushButton* cancelBtn_;

    // 站点位置缓存
    QPointF startPosition_;
    QPointF endPosition_;

    // 创建结果
    std::vector<int> createdStationIds_;
    std::vector<std::pair<int, int>> createdPaths_;
    std::vector<std::pair<int, int>> deletedPaths_;  // 被删除的原有路径
};

} // namespace forklift_nav

#endif // CURVE_PATH_DIALOG_H

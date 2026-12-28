/**
 * @file map_canvas_widget.h
 * @brief 地图画布组件
 */
#ifndef MAP_CANVAS_WIDGET_H
#define MAP_CANVAS_WIDGET_H

#include <QWidget>
#include <QPainter>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QKeyEvent>
#include <vector>
#include <unordered_map>
#include "forklift_nav_deploy/core/enums.h"

namespace forklift_nav {

class MapManager;
class Station;

class MapCanvasWidget : public QWidget {
    Q_OBJECT

public:
    explicit MapCanvasWidget(QWidget* parent = nullptr);
    void setMapManager(MapManager* manager);
    void setEditMode(EditMode mode);
    void centerOnStation(int stationId);
    void zoomToFit();

signals:
    void stationClicked(int stationId, Qt::MouseButton button);
    void stationMoved(int stationId, const QPointF& newPos);
    void pathCreated(int fromId, int toId);
    void stationDeleteRequested(int stationId);  // 站点删除请求，外部处理（通过 OperationManager）

public slots:
    void refresh();
    void updateMarkerId(int oldId, int newId);
    void removeMarker(int stationId);
    void highlightStation(int stationId);
    void setCurrentFloor(int floor);
    void showAllFloors(bool show);

private:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

    void drawStations(QPainter& painter);
    void drawPaths(QPainter& painter);
    void drawStationOrientation(QPainter& painter);  // 绘制站点朝向(yaw/pitch/roll)
    void drawRegions(QPainter& painter);
    void drawGrid(QPainter& painter);
    void drawSelectionBox(QPainter& painter);
    void drawArrowHead(QPainter& painter, const QPointF& from, const QPointF& to, const QColor& color);
    
    QPointF mapToScene(const QPoint& pos) const;
    QPoint mapToWidget(const QPointF& scenePos) const;
    
    int hitTestStation(const QPoint& pos);
    std::vector<int> hitTestStations(const QRect& rect);
    
    void startDrag(int stationId, const QPoint& pos);
    void updateDrag(const QPoint& pos);
    void endDrag();
    void updateCursor();

    MapManager* mapManager_;
    EditMode editMode_;
    
    // 视图变换
    QPointF offset_;
    double scale_;
    
    // 交互状态
    int selectedStationId_;
    int hoveredStationId_;
    int pathStartStationId_;
    bool isDragging_;
    bool isBoxSelecting_;
    QPoint lastMousePos_;
    QPoint boxStartPos_;
    QPoint boxEndPos_;
    
    // 楼层过滤
    int currentFloor_;
    bool showAllFloors_;
    
    // 颜色配置
    static const QColor COLOR_STATION_NORMAL;
    static const QColor COLOR_STATION_SELECTED;
    static const QColor COLOR_STATION_HOVERED;
    static const QColor COLOR_STATION_CHARGE;
    static const QColor COLOR_STATION_CARPORT;
    static const QColor COLOR_PATH_NORMAL;
    static const QColor COLOR_PATH_REVERSE;
    static const QColor COLOR_PATH_RAMP;
    static const QColor COLOR_GRID;
    static const QColor COLOR_BACKGROUND;
    static const QColor COLOR_YAW;       // Yaw颜色（黄色）
    static const QColor COLOR_PITCH;     // Pitch颜色（蓝色）
    static const QColor COLOR_ROLL;      // Roll颜色（绿色）
    
    static const double STATION_RADIUS;
    static const double PATH_ARROW_SIZE;
    static const double ORIENTATION_ARROW_SIZE;
    static const double GRID_SIZE;
};

} // namespace forklift_nav

#endif // MAP_CANVAS_WIDGET_H

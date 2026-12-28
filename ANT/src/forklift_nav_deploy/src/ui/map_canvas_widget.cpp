/**
 * @file map_canvas_widget.cpp
 * @brief 地图画布组件实现
 */
#include "forklift_nav_deploy/ui/map_canvas_widget.h"
#include "forklift_nav_deploy/manager/map_manager.h"
#include "forklift_nav_deploy/core/station.h"
#include <QPainter>
#include <QPainterPath>
#include <QDebug>
#include <algorithm>
#include <cmath>

namespace forklift_nav {

// 颜色配置
const QColor MapCanvasWidget::COLOR_STATION_NORMAL = QColor(100, 180, 100);
const QColor MapCanvasWidget::COLOR_STATION_SELECTED = QColor(255, 200, 0);
const QColor MapCanvasWidget::COLOR_STATION_HOVERED = QColor(150, 220, 150);
const QColor MapCanvasWidget::COLOR_STATION_CHARGE = QColor(255, 150, 0);
const QColor MapCanvasWidget::COLOR_STATION_CARPORT = QColor(100, 150, 255);
const QColor MapCanvasWidget::COLOR_PATH_NORMAL = QColor(100, 200, 100);
const QColor MapCanvasWidget::COLOR_PATH_REVERSE = QColor(255, 100, 100);
const QColor MapCanvasWidget::COLOR_PATH_RAMP = QColor(200, 100, 200);
const QColor MapCanvasWidget::COLOR_GRID = QColor(200, 200, 200);
const QColor MapCanvasWidget::COLOR_BACKGROUND = QColor(255, 255, 255);
const QColor MapCanvasWidget::COLOR_YAW = QColor(255, 216, 0);       // 金黄色Yaw
const QColor MapCanvasWidget::COLOR_PITCH = QColor(0, 128, 255);    // 蓝色Pitch
const QColor MapCanvasWidget::COLOR_ROLL = QColor(0, 200, 0);       // 绿色Roll

const double MapCanvasWidget::STATION_RADIUS = 12.0;
const double MapCanvasWidget::PATH_ARROW_SIZE = 10.0;
const double MapCanvasWidget::ORIENTATION_ARROW_SIZE = 8.0;
const double MapCanvasWidget::GRID_SIZE = 1.0;

MapCanvasWidget::MapCanvasWidget(QWidget* parent)
    : QWidget(parent)
    , mapManager_(nullptr)
    , editMode_(EditMode::SELECT)
    , scale_(50.0)
    , selectedStationId_(-1)
    , hoveredStationId_(-1)
    , pathStartStationId_(-1)
    , isDragging_(false)
    , isBoxSelecting_(false)
    , currentFloor_(1)
    , showAllFloors_(true)
{
    setBackgroundRole(QPalette::Base);
    setAutoFillBackground(true);
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setMinimumSize(400, 300);
}

void MapCanvasWidget::setMapManager(MapManager* manager) {
    mapManager_ = manager;
    if (mapManager_) {
        connect(mapManager_, &MapManager::dataChanged, this, &MapCanvasWidget::refresh);
        connect(mapManager_, &MapManager::idChanged, this, &MapCanvasWidget::updateMarkerId);
        connect(mapManager_, &MapManager::stationDeleted, this, &MapCanvasWidget::removeMarker);
        connect(mapManager_, &MapManager::stationMoved, this, &MapCanvasWidget::refresh);
        connect(mapManager_, &MapManager::stationAdded, this, &MapCanvasWidget::refresh);
        connect(mapManager_, &MapManager::stationAdded, this, &MapCanvasWidget::highlightStation);
    }
    refresh();
}

void MapCanvasWidget::setEditMode(EditMode mode) {
    editMode_ = mode;
    pathStartStationId_ = -1;
    update();
}

void MapCanvasWidget::centerOnStation(int stationId) {
    if (!mapManager_) return;
    auto station = mapManager_->getStation(stationId);
    if (!station) return;
    
    QPointF center(mapToWidget(QPointF(station->pose.position.x, station->pose.position.y)));
    offset_ = QPointF(width() / 2.0, height() / 2.0) - center * scale_;
    update();
}

void MapCanvasWidget::zoomToFit() {
    if (!mapManager_) return;
    auto data = mapManager_->getData();
    if (!data || data->stations.empty()) return;
    
    double minX = std::numeric_limits<double>::max();
    double minY = std::numeric_limits<double>::max();
    double maxX = std::numeric_limits<double>::lowest();
    double maxY = std::numeric_limits<double>::lowest();
    
    for (const auto& station : data->stations) {
        minX = std::min(minX, station.pose.position.x);
        minY = std::min(minY, station.pose.position.y);
        maxX = std::max(maxX, station.pose.position.x);
        maxY = std::max(maxY, station.pose.position.y);
    }
    
    double contentWidth = maxX - minX + 20;
    double contentHeight = maxY - minY + 20;
    
    scale_ = std::min(width() / contentWidth, height() / contentHeight);
    offset_ = QPointF(10, 10);
    update();
}

void MapCanvasWidget::refresh() {
    update();
}

void MapCanvasWidget::updateMarkerId(int oldId, int newId) {
    if (selectedStationId_ == oldId) selectedStationId_ = newId;
    if (hoveredStationId_ == oldId) hoveredStationId_ = newId;
    if (pathStartStationId_ == oldId) pathStartStationId_ = newId;
    update();
}

void MapCanvasWidget::removeMarker(int stationId) {
    if (selectedStationId_ == stationId) selectedStationId_ = -1;
    if (hoveredStationId_ == stationId) hoveredStationId_ = -1;
    if (pathStartStationId_ == stationId) pathStartStationId_ = -1;
    update();
}

void MapCanvasWidget::highlightStation(int stationId) {
    selectedStationId_ = stationId;
    centerOnStation(stationId);
    update();
}

void MapCanvasWidget::setCurrentFloor(int floor) {
    currentFloor_ = floor;
    update();
}

void MapCanvasWidget::showAllFloors(bool show) {
    showAllFloors_ = show;
    update();
}

void MapCanvasWidget::paintEvent(QPaintEvent* event) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    
    // 背景
    painter.fillRect(rect(), COLOR_BACKGROUND);
    
    // 应用变换
    painter.setWorldTransform(QTransform().translate(offset_.x(), offset_.y()).scale(scale_, -scale_));
    
    // 绘制
    drawGrid(painter);
    drawRegions(painter);
    drawPaths(painter);
    drawStationOrientation(painter);  // 绘制站点朝向(yaw/pitch/roll)
    drawStations(painter);
    
    // 绘制框选
    if (isBoxSelecting_) drawSelectionBox(painter);
}

void MapCanvasWidget::drawStations(QPainter& painter) {
    if (!mapManager_) return;
    auto data = mapManager_->getData();
    if (!data) return;
    
    for (const auto& station : data->stations) {
        // 楼层过滤
        if (!showAllFloors_ && station.floor != currentFloor_) continue;
        
        QPointF pos(station.pose.position.x, station.pose.position.y);
        
        // 选择颜色
        QColor color = COLOR_STATION_NORMAL;
        if (station.id == selectedStationId_) color = COLOR_STATION_SELECTED;
        else if (station.id == hoveredStationId_) color = COLOR_STATION_HOVERED;
        else if (station.charge) color = COLOR_STATION_CHARGE;
        else if (station.carport) color = COLOR_STATION_CARPORT;
        
        // 绘制站点
        painter.setBrush(QBrush(color));
        painter.setPen(QPen(color.darker(), 0.02));
        painter.drawEllipse(pos, STATION_RADIUS / scale_, STATION_RADIUS / scale_);
        
        // 绘制ID标签（白色背景加黑色文字确保可见）
        painter.setPen(Qt::black);
        painter.setBackground(Qt::white);
        painter.setBackgroundMode(Qt::OpaqueMode);
        QFont font = painter.font();
        font.setPointSizeF(10 / scale_);
        painter.setFont(font);
        painter.drawText(pos + QPointF(STATION_RADIUS / scale_, -STATION_RADIUS / scale_), 
                        QString::number(station.id));
        painter.setBackgroundMode(Qt::TransparentMode);
    }
}

void MapCanvasWidget::drawPaths(QPainter& painter) {
    if (!mapManager_) return;
    auto data = mapManager_->getData();
    if (!data) return;

    for (const auto& station : data->stations) {
        // 楼层过滤
        if (!showAllFloors_ && station.floor != currentFloor_) continue;
        
        QPointF fromPos(station.pose.position.x, station.pose.position.y);
        
        for (const auto& path : station.outgoingPaths) {
            auto toStation = mapManager_->getStation(path.toStationId);
            if (!toStation) continue;
            
            // 楼层过滤
            if (!showAllFloors_ && toStation->floor != currentFloor_) continue;
            
            QPointF toPos(toStation->pose.position.x, toStation->pose.position.y);
            
            // 选择颜色
            QColor color = COLOR_PATH_NORMAL;
            if (path.type == EPathType::REVERSE) color = COLOR_PATH_REVERSE;
            else if (path.type == EPathType::RAMP) color = COLOR_PATH_RAMP;
            
            // 绘制路线
            painter.setPen(QPen(color, 0.08));
            painter.drawLine(fromPos, toPos);
            
            // 绘制箭头
            drawArrowHead(painter, fromPos, toPos, color);
        }
    }
}

void MapCanvasWidget::drawStationOrientation(QPainter& painter) {
    if (!mapManager_) return;
    auto data = mapManager_->getData();
    if (!data) return;
    
    for (const auto& station : data->stations) {
        // 楼层过滤
        if (!showAllFloors_ && station.floor != currentFloor_) continue;
        
        QPointF centerPos(station.pose.position.x, station.pose.position.y);
        
        // 从四元数计算yaw、pitch、roll
        double qx = station.pose.orientation.x;
        double qy = station.pose.orientation.y;
        double qz = station.pose.orientation.z;
        double qw = station.pose.orientation.w;
        
        // Yaw (绕Z轴旋转)
        double yaw = std::atan2(2.0 * (qw * qz + qx * qy), 1.0 - 2.0 * (qy * qy + qz * qz));
        
        // Pitch (绕Y轴旋转)
        double sinp = 2.0 * (qw * qy - qz * qx);
        double pitch = 0.0;
        if (std::fabs(sinp) >= 1.0) {
            pitch = std::copysign(M_PI / 2.0, sinp);
        } else {
            pitch = std::asin(sinp);
        }
        
        // Roll (绕X轴旋转)
        double sinr = 2.0 * (qw * qx + qy * qz);
        double cosr = 1.0 - 2.0 * (qx * qx + qy * qy);
        double roll = std::atan2(sinr, cosr);
        
        double arrowLen = ORIENTATION_ARROW_SIZE / scale_;
        
        // ========== Yaw箭头（黄色，站点朝向，沿yaw方向）==========
        QPointF yawEnd = centerPos + QPointF(std::cos(yaw) * arrowLen * 1.5, 
                                            std::sin(yaw) * arrowLen * 1.5);
        painter.setPen(QPen(COLOR_YAW, 0.08));
        painter.drawLine(centerPos, yawEnd);
        drawArrowHead(painter, centerPos, yawEnd, COLOR_YAW);
        
        // ========== Pitch箭头（蓝色，垂直于yaw方向，z方向反映俯仰角）==========
        // 垂直于yaw的方向
        double perpX = -std::sin(yaw);
        double perpY = std::cos(yaw);
        // Pitch在yaw方向的xy分量 * cos(pitch)，z分量用虚线暗示
        double pitchX = std::cos(yaw) * arrowLen * 1.2;
        double pitchY = std::sin(yaw) * arrowLen * 1.2;
        QPointF pitchEnd = centerPos + QPointF(pitchX, pitchY);
        painter.setPen(QPen(COLOR_PITCH, 0.08));
        painter.drawLine(centerPos, pitchEnd);
        drawArrowHead(painter, centerPos, pitchEnd, COLOR_PITCH);
        // 画虚线表示z方向分量
        if (std::fabs(pitch) > 0.05) {
            painter.setPen(QPen(COLOR_PITCH, 0.04));
            QPen pen = painter.pen();
            pen.setStyle(Qt::DashLine);
            painter.setPen(pen);
            QPointF pitchZEnd = pitchEnd + QPointF(0, std::sin(pitch) * arrowLen * 0.8);
            painter.drawLine(pitchEnd, pitchZEnd);
        }
        
        // ========== Roll箭头（绿色，yaw方向+90度，z方向反映翻滚角）==========
        // 沿yaw+90度的方向
        double rollX = std::cos(yaw + M_PI / 2.0) * arrowLen * 1.0;
        double rollY = std::sin(yaw + M_PI / 2.0) * arrowLen * 1.0;
        QPointF rollEnd = centerPos + QPointF(rollX, rollY);
        painter.setPen(QPen(COLOR_ROLL, 0.08));
        painter.drawLine(centerPos, rollEnd);
        drawArrowHead(painter, centerPos, rollEnd, COLOR_ROLL);
        // 画虚线表示z方向分量（翻滚角）
        if (std::fabs(roll) > 0.05) {
            painter.setPen(QPen(COLOR_ROLL, 0.04));
            QPen pen = painter.pen();
            pen.setStyle(Qt::DashLine);
            painter.setPen(pen);
            QPointF rollZEnd = rollEnd + QPointF(0, std::sin(roll) * arrowLen * 0.8);
            painter.drawLine(rollEnd, rollZEnd);
        }
    }
}

void MapCanvasWidget::drawArrowHead(QPainter& painter, const QPointF& from, const QPointF& to, const QColor& color) {
    QLineF line(to, from);
    double angle = std::atan2(-line.dy(), line.dx());
    double arrowSize = PATH_ARROW_SIZE / scale_;
    
    QPointF arrowP1 = to + QPointF(std::cos(angle + M_PI / 3) * arrowSize, 
                                   std::sin(angle + M_PI / 3) * arrowSize);
    QPointF arrowP2 = to + QPointF(std::cos(angle - M_PI / 3) * arrowSize, 
                                   std::sin(angle - M_PI / 3) * arrowSize);
    
    painter.setBrush(color);
    painter.setPen(Qt::NoPen);
    painter.drawPolygon(QPolygonF() << to << arrowP1 << arrowP2);
}

void MapCanvasWidget::drawRegions(QPainter& painter) {
    // TODO: 实现区域绘制
}

void MapCanvasWidget::drawGrid(QPainter& painter) {
    painter.setPen(QPen(COLOR_GRID, 0.01));
    
    // 绘制网格
    for (double x = -100; x <= 100; x += GRID_SIZE) {
        painter.drawLine(QPointF(x, -100), QPointF(x, 100));
    }
    for (double y = -100; y <= 100; y += GRID_SIZE) {
        painter.drawLine(QPointF(-100, y), QPointF(100, y));
    }
}

void MapCanvasWidget::drawSelectionBox(QPainter& painter) {
    QPoint topLeft = boxStartPos_;
    QPoint bottomRight = boxEndPos_;
    
    if (topLeft.x() > bottomRight.x()) std::swap(topLeft.rx(), bottomRight.rx());
    if (topLeft.y() > bottomRight.y()) std::swap(topLeft.ry(), bottomRight.ry());
    
    QRect rect(topLeft, bottomRight);
    
    painter.setPen(QPen(Qt::blue, 1));
    painter.setBrush(QBrush(QColor(100, 149, 237, 50)));
    painter.drawRect(rect);
}

QPointF MapCanvasWidget::mapToScene(const QPoint& pos) const {
    return QPointF((pos.x() - offset_.x()) / scale_, -(pos.y() - offset_.y()) / scale_);
}

QPoint MapCanvasWidget::mapToWidget(const QPointF& scenePos) const {
    return QPoint(static_cast<int>(scenePos.x() * scale_ + offset_.x()), 
                  static_cast<int>(-scenePos.y() * scale_ + offset_.y()));
}

int MapCanvasWidget::hitTestStation(const QPoint& pos) {
    if (!mapManager_) return -1;
    auto data = mapManager_->getData();
    if (!data) return -1;
    
    QPointF scenePos = mapToScene(pos);
    
    // 从后往前遍历（后绘制的在上层）
    for (auto it = data->stations.rbegin(); it != data->stations.rend(); ++it) {
        if (!showAllFloors_ && it->floor != currentFloor_) continue;
        
        QPointF stationPos(it->pose.position.x, it->pose.position.y);
        double dist = (scenePos - stationPos).manhattanLength();
        
        if (dist <= STATION_RADIUS / scale_) {
            return it->id;
        }
    }
    
    return -1;
}

std::vector<int> MapCanvasWidget::hitTestStations(const QRect& rectArg) {
    std::vector<int> result;
    
    if (!mapManager_) return result;
    auto data = mapManager_->getData();
    if (!data) return result;
    
    // 规范化矩形
    QRect rect = rectArg;
    if (rect.width() < 0) {
        QPoint temp = rect.topLeft();
        rect.setTopLeft(rect.bottomRight());
        rect.setBottomRight(temp);
    }
    
    for (const auto& station : data->stations) {
        if (!showAllFloors_ && station.floor != currentFloor_) continue;
        
        QPoint widgetPos = mapToWidget(QPointF(station.pose.position.x, station.pose.position.y));
        
        if (rect.contains(widgetPos)) {
            result.push_back(station.id);
        }
    }
    
    return result;
}

void MapCanvasWidget::mousePressEvent(QMouseEvent* event) {
    lastMousePos_ = event->pos();
    
    int stationId = hitTestStation(event->pos());
    
    if (event->button() == Qt::LeftButton) {
        switch (editMode_) {
            case EditMode::SELECT:
                if (stationId >= 0) {
                    selectedStationId_ = stationId;
                    emit stationClicked(stationId, Qt::LeftButton);
                } else {
                    selectedStationId_ = -1;
                }
                break;
                
            case EditMode::BOX_SELECT:
                isBoxSelecting_ = true;
                boxStartPos_ = event->pos();
                boxEndPos_ = event->pos();
                break;
                
            case EditMode::ADD_STATION:
                if (stationId < 0) {
                    QPointF scenePos = mapToScene(event->pos());
                    int newId = mapManager_->addStation(currentFloor_, scenePos.x(), scenePos.y());
                    selectedStationId_ = newId;
                    emit stationClicked(newId, Qt::LeftButton);
                }
                break;
                
            case EditMode::DRAW_PATH:
                if (stationId >= 0) {
                    if (pathStartStationId_ < 0) {
                        pathStartStationId_ = stationId;
                    } else {
                        emit pathCreated(pathStartStationId_, stationId);
                        pathStartStationId_ = -1;
                    }
                }
                break;
                
            case EditMode::DELETE:
                if (stationId >= 0) {
                    // 通过信号请求外部删除（外部通过 OperationManager 执行，确保统一日志）
                    emit stationDeleteRequested(stationId);
                }
                break;
        }
    } else if (event->button() == Qt::RightButton) {
        if (stationId >= 0) {
            selectedStationId_ = stationId;
            emit stationClicked(stationId, Qt::RightButton);
        }
    } else if (event->button() == Qt::MiddleButton) {
        // 按住中键开始拖动平移
        isDragging_ = true;
    }
    
    update();
}

void MapCanvasWidget::mouseMoveEvent(QMouseEvent* event) {
    int stationId = hitTestStation(event->pos());
    if (stationId != hoveredStationId_) {
        hoveredStationId_ = stationId;
        update();
    }
    
    // 中键拖动平移
    if (event->buttons() & Qt::MiddleButton) {
        updateDrag(event->pos());
    } else if (event->buttons() & Qt::LeftButton) {
        if (isBoxSelecting_) {
            boxEndPos_ = event->pos();
            update();
        }
    }
    
    updateCursor();
}

void MapCanvasWidget::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        if (isBoxSelecting_) {
            isBoxSelecting_ = false;
            auto selected = hitTestStations(QRect(boxStartPos_, boxEndPos_));
            if (!selected.empty()) {
                selectedStationId_ = selected[0];
                emit stationClicked(selectedStationId_, Qt::LeftButton);
            }
            update();
        }
    } else if (event->button() == Qt::MiddleButton) {
        // 释放中键结束拖动
        isDragging_ = false;
    }
}

void MapCanvasWidget::wheelEvent(QWheelEvent* event) {
    double factor = event->angleDelta().y() > 0 ? 1.1 : 0.9;
    QPointF mousePos = mapToScene(event->pos());
    scale_ *= factor;
    QPointF newMousePos = mapToScene(event->pos());
    offset_ += (newMousePos - mousePos) * scale_;
    update();
}

void MapCanvasWidget::keyPressEvent(QKeyEvent* event) {
    switch (event->key()) {
        case Qt::Key_Space:
            isDragging_ = true;
            break;
        case Qt::Key_Escape:
            selectedStationId_ = -1;
            pathStartStationId_ = -1;
            update();
            break;
        case Qt::Key_Delete:
            if (selectedStationId_ >= 0) {
                // 通过信号请求外部删除（外部通过 OperationManager 执行，确保统一日志）
                emit stationDeleteRequested(selectedStationId_);
                selectedStationId_ = -1;
            }
            break;
    }
}

void MapCanvasWidget::startDrag(int stationId, const QPoint& pos) {
    Q_UNUSED(stationId);
    Q_UNUSED(pos);
    isDragging_ = false;
}

void MapCanvasWidget::updateDrag(const QPoint& pos) {
    QPoint delta = pos - lastMousePos_;
    offset_ += delta;
    lastMousePos_ = pos;
    update();
}

void MapCanvasWidget::endDrag() {
    isDragging_ = false;
}

void MapCanvasWidget::updateCursor() {
    if (isDragging_) {
        setCursor(Qt::ClosedHandCursor);
    } else if (editMode_ == EditMode::ADD_STATION && hitTestStation(mapFromGlobal(QCursor::pos())) < 0) {
        setCursor(Qt::CrossCursor);
    } else if (editMode_ == EditMode::DRAW_PATH && pathStartStationId_ >= 0) {
        setCursor(Qt::CrossCursor);
    } else if (hoveredStationId_ >= 0) {
        setCursor(Qt::PointingHandCursor);
    } else {
        setCursor(Qt::ArrowCursor);
    }
}

} // namespace forklift_nav

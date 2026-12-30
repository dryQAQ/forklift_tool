/**
 * @file box_selection_handler.cpp
 * @brief 框选功能处理器实现
 */
#include "forklift_nav_deploy/ui/handlers/box_selection_handler.h"
#include "forklift_nav_deploy/ui/rviz_embed_widget.h"
#include "forklift_nav_deploy/ui/map_selection_geometry.h"
#include "forklift_nav_deploy/manager/map_manager.h"
#include "forklift_nav_deploy/utils/logger.h"

#include <visualization_msgs/MarkerArray.h>
#include <geometry_msgs/Point.h>
#include <ros/ros.h>

namespace forklift_nav {

BoxSelectionHandler::BoxSelectionHandler(QObject* parent)
    : QObject(parent),
      isSelecting_(false),
      hasPublishedHighlight_(false),
      mapManager_(nullptr),
      rvizWidget_(nullptr),
      currentFloor_(1) {
}

BoxSelectionHandler::~BoxSelectionHandler() {
    // 析构期禁止 emit 信号：
    // 本对象通常由 QWidget::~QWidget() 的 deleteChildren() 删除，
    // 此时接收方的子控件（如 EditorModeWidget 的浮层面板）可能已被先一步销毁，
    // 若在此 emit selectionChanged 会让回调访问悬垂指针并崩溃。
    // 因此直接清理内部状态，不调用会 emit 的 clearSelection()。
    isSelecting_ = false;
    selectionContainer_.clear();
    hasPublishedHighlight_ = false;
    clearHighlights();
}

void BoxSelectionHandler::setMapManager(MapManager* manager) {
    mapManager_ = manager;
}

void BoxSelectionHandler::setRvizWidget(RvizEmbedWidget* widget) {
    rvizWidget_ = widget;
    if (!highlightPub_) {
        highlightPub_ = nh_.advertise<visualization_msgs::MarkerArray>("selection_highlight_markers", 10, true);
    }
}

void BoxSelectionHandler::startSelection(const QPoint& screenPos) {
    LOG_DEBUG("BoxSelectionHandler::startSelection at screen (%d, %d)", screenPos.x(), screenPos.y());

    // 清除前一次框选的点和选中容器
    selectionContainer_.clear();
    clearHighlights();
    emit selectionChanged();

    isSelecting_ = true;
    startScreenPos_ = screenPos;
    currentScreenPos_ = screenPos;
}

void BoxSelectionHandler::updateSelection(const QPoint& screenPos) {
    if (!isSelecting_) return;
    currentScreenPos_ = screenPos;
}

void BoxSelectionHandler::finishSelection() {
    LOG_DEBUG("BoxSelectionHandler::finishSelection");
    if (!isSelecting_) return;

    std::vector<int> selectedIds = getStationsInScreenRect(startScreenPos_, currentScreenPos_);
    isSelecting_ = false;

    highlightStations(selectedIds);
    addToSelection(selectedIds);

    emit selectionCompleted(selectedIds);
}

void BoxSelectionHandler::cancelSelection() {
    isSelecting_ = false;
}

void BoxSelectionHandler::addToSelection(const std::vector<int>& stationIds) {
    for (int id : stationIds) {
        selectionContainer_.insert(id);
    }
    emit selectionChanged();
}

void BoxSelectionHandler::removeFromSelection(const std::vector<int>& stationIds) {
    for (int id : stationIds) {
        selectionContainer_.erase(id);
    }
    emit selectionChanged();
}

void BoxSelectionHandler::clearSelection() {
    cancelSelection();
    if (rvizWidget_) rvizWidget_->cancelBoxSelection();
    selectionContainer_.clear();
    clearHighlights();
    emit selectionChanged();
}

bool BoxSelectionHandler::isInSelection(int stationId) const {
    return selectionContainer_.find(stationId) != selectionContainer_.end();
}

bool BoxSelectionHandler::toggleStation(int stationId) {
    if (!mapManager_ || mapManager_->getStation(stationId) == nullptr) return false;

    auto it = selectionContainer_.find(stationId);
    const bool nowSelected = (it == selectionContainer_.end());
    if (nowSelected) {
        selectionContainer_.insert(stationId);
    } else {
        selectionContainer_.erase(it);
    }

    highlightStations(getSelectedStationIds());
    emit selectionChanged();
    LOG_DEBUG("BoxSelectionHandler::toggleStation: station %d selected=%d, total=%d",
              stationId, nowSelected ? 1 : 0, selectionCount());
    return nowSelected;
}

std::vector<int> BoxSelectionHandler::getSelectedStationIds() const {
    return std::vector<int>(selectionContainer_.begin(), selectionContainer_.end());
}

std::vector<int> BoxSelectionHandler::getStationsInScreenRect(const QPoint& p1, const QPoint& p2) const {
    std::vector<int> result;
    if (!mapManager_ || !rvizWidget_) return result;

    const MapData* data = mapManager_->getData();
    if (!data) return result;

    const QPolygonF polygon = rvizWidget_->screenRectToMap(p1, p2);
    if (polygon.isEmpty()) return result;

    for (const auto& station : data->stations) {
        if (station.floor != currentFloor_) continue;
        double x = station.pose.position.x;
        double y = station.pose.position.y;
        if (mapSelectionContains(polygon, QPointF(x, y))) {
            result.push_back(station.id);
        }
    }
    return result;
}

bool BoxSelectionHandler::canFitAsCurve(const std::vector<int>& stationIds) const {
    if (stationIds.size() < 2 || !mapManager_) return false;

    const MapData* data = mapManager_->getData();
    if (!data) return false;

    std::vector<QPointF> positions;
    for (int id : stationIds) {
        const Station* station = data->getStation(id);
        if (station) {
            positions.push_back(QPointF(station->pose.position.x, station->pose.position.y));
        }
    }

    if (positions.size() < 2) return false;

    double sumX = 0, sumY = 0;
    for (const auto& p : positions) {
        sumX += p.x();
        sumY += p.y();
    }
    double n = positions.size();
    double meanX = sumX / n;
    double meanY = sumY / n;

    // 计算 X 和 Y 的方差
    double varX = 0, varY = 0;
    for (const auto& p : positions) {
        varX += (p.x() - meanX) * (p.x() - meanX);
        varY += (p.y() - meanY) * (p.y() - meanY);
    }

    // 【修复】如果 X 方差太小（近似垂直线），改用垂直方向的拟合
    if (varX < 1e-6) {
        // 垂直排列，检查 Y 方向的变化
        double ssTot = varY;
        if (ssTot < 1e-6) return false;  // 所有点几乎重合

        // 计算 Y 方向的残差（X 方向的残差应该很小）
        double ssRes = 0;
        for (const auto& p : positions) {
            double xFit = meanX;  // 垂直线，X 应该是均值
            ssRes += (p.x() - xFit) * (p.x() - xFit);
        }

        double rSquared = 1 - ssRes / varX;  // 这里 varX 虽然小，但点都在均值附近
        // 实际上对于垂直排列，只要 X 的方差小就是好的拟合
        rSquared = (varX < 0.01) ? 1.0 : (1 - ssRes / varX);  // 放宽条件

        LOG_INFO("BoxSelectionHandler: canFitAsCurve (vertical) R² = %.3f", rSquared);
        return true;  // 垂直排列直接返回 true
    }

    // 如果 Y 方差太小（近似水平线）
    if (varY < 1e-6) {
        LOG_INFO("BoxSelectionHandler: canFitAsCurve (horizontal) - Y variance too small");
        return true;  // 水平排列直接返回 true
    }

    // 正常情况：使用线性回归计算 R²
    double numerator = 0, denominator = 0;
    for (const auto& p : positions) {
        numerator += (p.x() - meanX) * (p.y() - meanY);
        denominator += (p.x() - meanX) * (p.x() - meanX);
    }

    if (std::abs(denominator) < 1e-6) return false;
    double slope = numerator / denominator;
    double intercept = meanY - slope * meanX;

    double ssRes = 0, ssTot = 0;
    for (const auto& p : positions) {
        double yFit = slope * p.x() + intercept;
        ssRes += (p.y() - yFit) * (p.y() - yFit);
        ssTot += (p.y() - meanY) * (p.y() - meanY);
    }

    double rSquared = (ssTot > 1e-6) ? (1 - ssRes / ssTot) : 1.0;
    LOG_INFO("BoxSelectionHandler: canFitAsCurve R² = %.3f (threshold=0.80)", rSquared);

    return rSquared > 0.80;
}

void BoxSelectionHandler::refreshHighlights() {
    if (!mapManager_) return;

    std::vector<int> idsToHighlight = highlightedIds_;
    if (idsToHighlight.empty()) return;

    // 优化：直接用 MODIFY 更新位置，不删除重建（无延迟）
    visualization_msgs::MarkerArray markerArray;
    int markerId = 0;

    for (int stationId : idsToHighlight) {
        Station* station = mapManager_->getStation(stationId);
        if (!station) continue;

        visualization_msgs::Marker marker;
        marker.header.frame_id = "map";
        marker.header.stamp = ros::Time::now();
        marker.ns = "selection_highlight";
        marker.action = visualization_msgs::Marker::MODIFY;
        marker.id = markerId++;
        marker.type = visualization_msgs::Marker::SPHERE;
        marker.pose.position.x = station->pose.position.x;
        marker.pose.position.y = station->pose.position.y;
        marker.pose.position.z = 0.1;
        marker.pose.orientation.w = 1.0;
        marker.scale.x = 0.5;
        marker.scale.y = 0.5;
        marker.scale.z = 0.5;
        marker.color.r = 1.0;
        marker.color.g = 0.0;
        marker.color.b = 0.0;
        marker.color.a = 1.0;
        markerArray.markers.push_back(marker);
    }

    highlightPub_.publish(markerArray);
}

void BoxSelectionHandler::highlightStations(const std::vector<int>& stationIds) {
    if (!mapManager_) return;

    // 排序以便比较
    std::vector<int> sortedNewIds = stationIds;
    std::sort(sortedNewIds.begin(), sortedNewIds.end());

    // 如果新旧选择完全相同，不需要更新
    if (highlightedIds_ == sortedNewIds) {
        return;
    }

    // 关键：如果之前已经发布过高亮（hasPublishedHighlight_ 为 true），
    // 需要先发送 DELETEALL 清除旧的高亮，即使 highlightedIds_ 已被清空
    if (hasPublishedHighlight_) {
        visualization_msgs::MarkerArray deleteArray;
        visualization_msgs::Marker deleteAll;
        deleteAll.action = visualization_msgs::Marker::DELETEALL;
        deleteAll.ns = "selection_highlight";
        deleteArray.markers.push_back(deleteAll);
        highlightPub_.publish(deleteArray);
    }

    // 发送新的高亮点
    if (!sortedNewIds.empty()) {
        visualization_msgs::MarkerArray markerArray;
        int markerId = 0;

        for (int stationId : sortedNewIds) {
            Station* station = mapManager_->getStation(stationId);
            if (!station) continue;

            visualization_msgs::Marker marker;
            marker.header.frame_id = "map";
            marker.header.stamp = ros::Time::now();
            marker.ns = "selection_highlight";
            marker.action = visualization_msgs::Marker::ADD;
            marker.id = markerId++;
            marker.type = visualization_msgs::Marker::SPHERE;
            marker.pose.position.x = station->pose.position.x;
            marker.pose.position.y = station->pose.position.y;
            marker.pose.position.z = 0.1;
            marker.pose.orientation.w = 1.0;
            marker.scale.x = 0.5;
            marker.scale.y = 0.5;
            marker.scale.z = 0.5;
            marker.color.r = 1.0;
            marker.color.g = 0.0;
            marker.color.b = 0.0;
            marker.color.a = 1.0;
            markerArray.markers.push_back(marker);
        }

        highlightPub_.publish(markerArray);
        hasPublishedHighlight_ = true;
    } else {
        // 新选择为空，标记为未发布（但 DELETEALL 已经发送）
        hasPublishedHighlight_ = false;
    }

    highlightedIds_ = sortedNewIds;
}

void BoxSelectionHandler::clearHighlights() {
    if (!highlightedIds_.empty()) {
        visualization_msgs::MarkerArray markerArray;
        visualization_msgs::Marker deleteAll;
        deleteAll.action = visualization_msgs::Marker::DELETEALL;
        deleteAll.ns = "selection_highlight";
        markerArray.markers.push_back(deleteAll);
        highlightPub_.publish(markerArray);
        highlightedIds_.clear();
        hasPublishedHighlight_ = true;  // 保持为 true，RViz 中仍有 marker 待清除
    }
}

} // namespace forklift_nav

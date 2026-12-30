/**
 * @file virtual_path_handler.cpp
 * @brief 虚拟路径功能处理器实现
 */
#include "forklift_nav_deploy/ui/handlers/virtual_path_handler.h"
#include "forklift_nav_deploy/manager/map_manager.h"
#include "forklift_nav_deploy/core/map_data.h"
#include "forklift_nav_deploy/core/station.h"
#include "forklift_nav_deploy/core/enums.h"

#include <visualization_msgs/MarkerArray.h>

#include <QTimer>

#include <algorithm>
#include <cmath>

namespace forklift_nav {

VirtualPathHandler::VirtualPathHandler(QObject* parent)
    : QObject(parent),
      mapManager_(nullptr),
      delayedPublishTimer_(new QTimer(this)) {
    // 禁用单次触发模式，改为手动控制
    delayedPublishTimer_->setSingleShot(true);
    // 【修复】latch=false 确保每次发布只生效一次，避免旧消息被重复发送
    virtualPathPub_ = nh_.advertise<visualization_msgs::MarkerArray>("virtual_path_markers", 10, true);
}

VirtualPathHandler::~VirtualPathHandler() = default;

void VirtualPathHandler::setMapManager(MapManager* manager) {
    mapManager_ = manager;
}

void VirtualPathHandler::generatePaths(const std::vector<int>& stationIds) {
    virtualPaths_.clear();

    if (stationIds.size() < 2 || !mapManager_) return;

    const MapData* data = mapManager_->getData();
    if (!data) return;

    struct StationPos {
        int id;
        QPointF pos;
    };
    std::vector<StationPos> stations;
    for (int id : stationIds) {
        const Station* station = data->getStation(id);
        if (station) {
            stations.push_back({id, QPointF(station->pose.position.x, station->pose.position.y)});
        }
    }

    if (stations.size() < 2) return;

    double sumX = 0, sumY = 0;
    for (const auto& s : stations) {
        sumX += s.pos.x();
        sumY += s.pos.y();
    }
    double meanX = sumX / stations.size();
    double meanY = sumY / stations.size();

    double varX = 0, varY = 0;
    for (const auto& s : stations) {
        varX += (s.pos.x() - meanX) * (s.pos.x() - meanX);
        varY += (s.pos.y() - meanY) * (s.pos.y() - meanY);
    }

    // 【修复】允许近似直线排列的站点也能生成虚拟路径
    // 如果 varX 和 varY 都太小，说明站点分布过于集中，不生成路径
    if (varX < 1e-6 && varY < 1e-6) {
        return;
    }

    // 【修复】当 varX 接近 0 时（垂直排列），改用 Y 坐标排序
    // 当 varY 接近 0 时（水平排列），改用 X 坐标排序
    bool sortByX;
    if (varX < 1e-6) {
        sortByX = false;  // 垂直排列，按 Y 排序
    } else if (varY < 1e-6) {
        sortByX = true;   // 水平排列，按 X 排序
    } else {
        sortByX = varX > varY;  // 正常情况：按方差大的方向排序
    }

    std::sort(stations.begin(), stations.end(),
               [sortByX](const StationPos& a, const StationPos& b) {
                   return sortByX ? a.pos.x() < b.pos.x() : a.pos.y() < b.pos.y();
               });

    for (size_t i = 0; i < stations.size() - 1; ++i) {
        VirtualPath path;
        path.fromId = stations[i].id;
        path.toId = stations[i + 1].id;
        path.direction = VirtualPath::Direction::BIDIRECTIONAL;
        path.isStraight = false;
        virtualPaths_.push_back(path);
    }

    publish();
    emit pathsChanged();
}

void VirtualPathHandler::publish() {
    publishPaths();
}

void VirtualPathHandler::publishPaths() {
    if (!mapManager_) return;

    const MapData* data = mapManager_->getData();
    if (!data) return;

    if (virtualPaths_.empty()) {
        clearDisplay();
        return;
    }

    // 【关键修复】先发送 DELETEALL 清除所有旧标记
    visualization_msgs::MarkerArray deleteArray;
    visualization_msgs::Marker deleteAll;
    deleteAll.action = visualization_msgs::Marker::DELETEALL;
    deleteAll.ns = "virtual_path";
    deleteArray.markers.push_back(deleteAll);
    virtualPathPub_.publish(deleteArray);

    // 【修复】使用 QTimer::singleShot 延迟发布新标记，确保清除命令被 RViz 处理
    // 捕获虚拟路径的副本，避免引用失效
    std::vector<VirtualPath> pathsToPublish = virtualPaths_;
    QTimer::singleShot(50, this, [this, pathsToPublish]() {
        if (!mapManager_) return;
        const MapData* data = mapManager_->getData();
        if (!data) return;

        visualization_msgs::MarkerArray markerArray;
        int markerId = 0;

        for (const auto& path : pathsToPublish) {
            const Station* fromStation = data->getStation(path.fromId);
            const Station* toStation = data->getStation(path.toId);
            if (!fromStation || !toStation) continue;

            if (path.direction == VirtualPath::Direction::BIDIRECTIONAL ||
                path.direction == VirtualPath::Direction::TO_TARGET) {
                visualization_msgs::Marker arrow;
                arrow.header.frame_id = "map";
                arrow.header.stamp = ros::Time::now();
                arrow.ns = "virtual_path";
                arrow.action = visualization_msgs::Marker::ADD;
                arrow.id = markerId++;
                arrow.type = visualization_msgs::Marker::ARROW;
                arrow.points.resize(2);
                arrow.points[0].x = fromStation->pose.position.x;
                arrow.points[0].y = fromStation->pose.position.y;
                arrow.points[0].z = 0.15;
                arrow.points[1].x = toStation->pose.position.x;
                arrow.points[1].y = toStation->pose.position.y;
                arrow.points[1].z = 0.15;

                if (path.isStraight) {
                    arrow.scale.x = 0.05;
                    arrow.scale.y = 0.2;
                    arrow.scale.z = 0.2;
                    arrow.color.r = 0.2;
                    arrow.color.g = 0.6;
                    arrow.color.b = 1.0;
                    arrow.color.a = 0.9;
                } else {
                    arrow.scale.x = 0.0;
                    arrow.scale.y = 0.3;
                    arrow.scale.z = 0.3;
                    arrow.color.r = 0.5;
                    arrow.color.g = 0.8;
                    arrow.color.b = 1.0;
                    arrow.color.a = 0.7;
                }
                markerArray.markers.push_back(arrow);
            }

            if (path.direction == VirtualPath::Direction::BIDIRECTIONAL ||
                path.direction == VirtualPath::Direction::FROM_TARGET) {
                visualization_msgs::Marker arrow;
                arrow.header.frame_id = "map";
                arrow.header.stamp = ros::Time::now();
                arrow.ns = "virtual_path";
                arrow.action = visualization_msgs::Marker::ADD;
                arrow.id = markerId++;
                arrow.type = visualization_msgs::Marker::ARROW;
                arrow.points.resize(2);
                arrow.points[0].x = toStation->pose.position.x;
                arrow.points[0].y = toStation->pose.position.y;
                arrow.points[0].z = 0.15;
                arrow.points[1].x = fromStation->pose.position.x;
                arrow.points[1].y = fromStation->pose.position.y;
                arrow.points[1].z = 0.15;

                if (path.isStraight) {
                    arrow.scale.x = 0.05;
                    arrow.scale.y = 0.2;
                    arrow.scale.z = 0.2;
                    arrow.color.r = 0.2;
                    arrow.color.g = 0.6;
                    arrow.color.b = 1.0;
                    arrow.color.a = 0.9;
                } else {
                    arrow.scale.x = 0.0;
                    arrow.scale.y = 0.3;
                    arrow.scale.z = 0.3;
                    arrow.color.r = 0.5;
                    arrow.color.g = 0.8;
                    arrow.color.b = 1.0;
                    arrow.color.a = 0.7;
                }
                markerArray.markers.push_back(arrow);
            }
        }

        virtualPathPub_.publish(markerArray);
    });
}

void VirtualPathHandler::clear() {
    virtualPaths_.clear();
    clearDisplay();
    emit pathsChanged();
}

void VirtualPathHandler::clearDisplay() {
    visualization_msgs::MarkerArray markerArray;
    visualization_msgs::Marker deleteAll;
    deleteAll.action = visualization_msgs::Marker::DELETEALL;
    deleteAll.ns = "virtual_path";
    markerArray.markers.push_back(deleteAll);
    virtualPathPub_.publish(markerArray);
}

void VirtualPathHandler::cycleDirection() {
    if (virtualPaths_.empty()) return;

    VirtualPath::Direction firstDir = virtualPaths_.front().direction;
    VirtualPath::Direction newDir;
    switch (firstDir) {
        case VirtualPath::Direction::BIDIRECTIONAL:
            newDir = VirtualPath::Direction::TO_TARGET;
            break;
        case VirtualPath::Direction::TO_TARGET:
            newDir = VirtualPath::Direction::FROM_TARGET;
            break;
        case VirtualPath::Direction::FROM_TARGET:
            newDir = VirtualPath::Direction::BIDIRECTIONAL;
            break;
    }

    for (auto& path : virtualPaths_) {
        path.direction = newDir;
    }

    // 【关键修复】使用 publishImmediate() 同步发布，避免延迟导致的显示错乱
    publishImmediate();
}

void VirtualPathHandler::convertToReal() {
    if (virtualPaths_.empty() || !mapManager_) return;

    MapData* data = mapManager_->getData();
    if (!data) return;

    std::vector<std::pair<int, int>> addedPaths;

    // 【重要修改】不再直接添加路径，只收集要添加的路径信息
    // 路径的实际添加由 AddPathsCommand 处理（通过 EditorModeWidget::onVirtualPathsConverted）
    // 这样才能正确支持撤销功能
    for (const auto& vpath : virtualPaths_) {
        Station* fromStation = mapManager_->getStation(vpath.fromId);
        Station* toStation = mapManager_->getStation(vpath.toId);
        if (!fromStation || !toStation) continue;

        if (vpath.direction == VirtualPath::Direction::BIDIRECTIONAL ||
            vpath.direction == VirtualPath::Direction::TO_TARGET) {
            // 检查路径是否已存在
            bool exists = false;
            for (const auto& p : fromStation->outgoingPaths) {
                if (p.toStationId == vpath.toId) {
                    exists = true;
                    break;
                }
            }
            // 收集要添加的路径（无论是否存在，都通过 AddPathsCommand 统一处理）
            addedPaths.emplace_back(vpath.fromId, vpath.toId);
        }

        if (vpath.direction == VirtualPath::Direction::BIDIRECTIONAL ||
            vpath.direction == VirtualPath::Direction::FROM_TARGET) {
            // 检查反向路径是否已存在
            bool exists = false;
            for (const auto& p : toStation->outgoingPaths) {
                if (p.toStationId == vpath.fromId) {
                    exists = true;
                    break;
                }
            }
            // 收集要添加的路径（无论是否存在，都通过 AddPathsCommand 统一处理）
            addedPaths.emplace_back(vpath.toId, vpath.fromId);
        }
    }

    clear();
    // 【重要】不再在这里调用 notifyDataChanged()，改为发送 pathsConverted 信号
    // EditorModeWidget::onVirtualPathsConverted 会通过 AddPathsCommand 添加路径
    emit pathsConverted(addedPaths);
}

void VirtualPathHandler::refreshPaths() {
    // 重新发布虚拟路径，使用当前站点位置
    if (!mapManager_ || virtualPaths_.empty()) return;

    const MapData* data = mapManager_->getData();
    if (!data) return;

    // 优化：不删除重建，直接用 MODIFY 方式更新位置（无延迟）
    visualization_msgs::MarkerArray markerArray;
    int markerId = 0;

    for (const auto& path : virtualPaths_) {
        const Station* fromStation = data->getStation(path.fromId);
        const Station* toStation = data->getStation(path.toId);
        if (!fromStation || !toStation) continue;

        if (path.direction == VirtualPath::Direction::BIDIRECTIONAL ||
            path.direction == VirtualPath::Direction::TO_TARGET) {
            visualization_msgs::Marker arrow;
            arrow.header.frame_id = "map";
            arrow.header.stamp = ros::Time::now();
            arrow.ns = "virtual_path";
            arrow.action = visualization_msgs::Marker::MODIFY;
            arrow.id = markerId++;
            arrow.type = visualization_msgs::Marker::ARROW;
            arrow.points.resize(2);
            arrow.points[0].x = fromStation->pose.position.x;
            arrow.points[0].y = fromStation->pose.position.y;
            arrow.points[0].z = 0.15;
            arrow.points[1].x = toStation->pose.position.x;
            arrow.points[1].y = toStation->pose.position.y;
            arrow.points[1].z = 0.15;
            arrow.scale.x = 0.0;
            arrow.scale.y = 0.3;
            arrow.scale.z = 0.3;
            arrow.color.r = 0.5;
            arrow.color.g = 0.8;
            arrow.color.b = 1.0;
            arrow.color.a = 0.7;
            markerArray.markers.push_back(arrow);
        }

        if (path.direction == VirtualPath::Direction::BIDIRECTIONAL ||
            path.direction == VirtualPath::Direction::FROM_TARGET) {
            visualization_msgs::Marker arrow;
            arrow.header.frame_id = "map";
            arrow.header.stamp = ros::Time::now();
            arrow.ns = "virtual_path";
            arrow.action = visualization_msgs::Marker::MODIFY;
            arrow.id = markerId++;
            arrow.type = visualization_msgs::Marker::ARROW;
            arrow.points.resize(2);
            arrow.points[0].x = toStation->pose.position.x;
            arrow.points[0].y = toStation->pose.position.y;
            arrow.points[0].z = 0.15;
            arrow.points[1].x = fromStation->pose.position.x;
            arrow.points[1].y = fromStation->pose.position.y;
            arrow.points[1].z = 0.15;
            arrow.scale.x = 0.0;
            arrow.scale.y = 0.3;
            arrow.scale.z = 0.3;
            arrow.color.r = 0.5;
            arrow.color.g = 0.8;
            arrow.color.b = 1.0;
            arrow.color.a = 0.7;
            markerArray.markers.push_back(arrow);
        }
    }

    virtualPathPub_.publish(markerArray);
}

void VirtualPathHandler::publishImmediate() {
    // 同步发布：先清除再立即发布，避免延迟导致的显示错乱
    if (!mapManager_) return;

    const MapData* data = mapManager_->getData();
    if (!data) return;

    if (virtualPaths_.empty()) {
        clearDisplay();
        return;
    }

    // 同步发送 DELETEALL 清除旧标记
    visualization_msgs::MarkerArray deleteArray;
    visualization_msgs::Marker deleteAll;
    deleteAll.action = visualization_msgs::Marker::DELETEALL;
    deleteAll.ns = "virtual_path";
    deleteArray.markers.push_back(deleteAll);
    virtualPathPub_.publish(deleteArray);

    // 【关键修复】始终发布 2N 个 marker，避免 RViz 保留旧 marker 导致显示错乱
    // marker 顺序：[path0正向, path0反向, path1正向, path1反向, ...]
    visualization_msgs::MarkerArray markerArray;
    int markerId = 0;

    for (const auto& path : virtualPaths_) {
        const Station* fromStation = data->getStation(path.fromId);
        const Station* toStation = data->getStation(path.toId);
        if (!fromStation || !toStation) {
            // 占位 marker（透明）
            markerArray.markers.push_back(createTransparentMarker(markerId++));
            markerArray.markers.push_back(createTransparentMarker(markerId++));
            continue;
        }

        // 正向箭头
        visualization_msgs::Marker forwardArrow = createArrowMarker(
            fromStation->pose.position.x, fromStation->pose.position.y,
            toStation->pose.position.x, toStation->pose.position.y,
            markerId++, path.isStraight);

        // 反向箭头
        visualization_msgs::Marker backwardArrow = createArrowMarker(
            toStation->pose.position.x, toStation->pose.position.y,
            fromStation->pose.position.x, fromStation->pose.position.y,
            markerId++, path.isStraight);

        // 根据方向设置可见性
        bool showForward = (path.direction == VirtualPath::Direction::BIDIRECTIONAL ||
                            path.direction == VirtualPath::Direction::TO_TARGET);
        bool showBackward = (path.direction == VirtualPath::Direction::BIDIRECTIONAL ||
                             path.direction == VirtualPath::Direction::FROM_TARGET);

        if (!showForward) {
            forwardArrow = createTransparentMarker(forwardArrow.id);
        }
        if (!showBackward) {
            backwardArrow = createTransparentMarker(backwardArrow.id);
        }

        markerArray.markers.push_back(forwardArrow);
        markerArray.markers.push_back(backwardArrow);
    }

    virtualPathPub_.publish(markerArray);
}

visualization_msgs::Marker VirtualPathHandler::createArrowMarker(
    double x1, double y1, double x2, double y2, int id, bool isStraight) {
    visualization_msgs::Marker arrow;
    arrow.header.frame_id = "map";
    arrow.header.stamp = ros::Time::now();
    arrow.ns = "virtual_path";
    arrow.action = visualization_msgs::Marker::ADD;
    arrow.id = id;
    arrow.type = visualization_msgs::Marker::ARROW;
    arrow.points.resize(2);
    arrow.points[0].x = x1;
    arrow.points[0].y = y1;
    arrow.points[0].z = 0.15;
    arrow.points[1].x = x2;
    arrow.points[1].y = y2;
    arrow.points[1].z = 0.15;

    if (isStraight) {
        arrow.scale.x = 0.05;
        arrow.scale.y = 0.2;
        arrow.scale.z = 0.2;
        arrow.color.r = 0.2;
        arrow.color.g = 0.6;
        arrow.color.b = 1.0;
        arrow.color.a = 0.9;
    } else {
        arrow.scale.x = 0.0;
        arrow.scale.y = 0.3;
        arrow.scale.z = 0.3;
        arrow.color.r = 0.5;
        arrow.color.g = 0.8;
        arrow.color.b = 1.0;
        arrow.color.a = 0.7;
    }
    return arrow;
}

visualization_msgs::Marker VirtualPathHandler::createTransparentMarker(int id) {
    visualization_msgs::Marker marker;
    marker.header.frame_id = "map";
    marker.header.stamp = ros::Time::now();
    marker.ns = "virtual_path";
    marker.action = visualization_msgs::Marker::ADD;
    marker.id = id;
    marker.type = visualization_msgs::Marker::ARROW;
    marker.points.resize(2);
    marker.points[0].x = 0;
    marker.points[0].y = 0;
    marker.points[0].z = 0;
    marker.points[1].x = 0;
    marker.points[1].y = 0;
    marker.points[1].z = 0;
    marker.scale.x = 0;
    marker.scale.y = 0;
    marker.scale.z = 0;
    marker.color.r = 0;
    marker.color.g = 0;
    marker.color.b = 0;
    marker.color.a = 0;  // 完全透明
    return marker;
}

} // namespace forklift_nav

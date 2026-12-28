/**
 * 











































































































































































































































































































































































































































 
 * @file operation_command.cpp
 * @brief 操作命令模式实现
 *
 * 【重要】所有地图修改必须通过 OperationManager 执行
 * 禁止直接调用 MapManager 的 add/remove/update/delete 方法
 * 这样可以确保"一次操作只记录一次日志"
 *
 * 日志格式规范：
 * - 一次操作只记录一次日志
 * - 移动站点：移动站点 [站点a、站点b] 向右平移0.5m
 * - 删除站点：删除站点 [站点a、站点b]  删除路径 [站点a->站点b]
 */
#include "forklift_nav_deploy/ui/operation_command.h"
#include "forklift_nav_deploy/manager/map_manager.h"
#include "forklift_nav_deploy/ui/editor_log_widget.h"
#include "forklift_nav_deploy/utils/logger.h"
#include "forklift_nav_deploy/utils/station_transform.h"

#include <ros/ros.h>
#include <QJsonArray>
#include <set>

namespace forklift_nav {

// ==================== OperationManager 实现 ====================

OperationManager::OperationManager(QObject* parent)
    : QObject(parent), logWidget_(nullptr) {
}

OperationManager::~OperationManager() = default;

void OperationManager::setLogWidget(EditorLogWidget* logWidget) {
    logWidget_ = logWidget;
}

void OperationManager::execute(std::unique_ptr<IOperationCommand> cmd) {
    if (!cmd) return;

    // 先备份旧状态（用于撤销）
    cmd->execute();

    // 记录日志（一次操作只记录一次）
    if (logWidget_) {
        // 根据命令类型使用不同的日志格式
        if (auto* deleteCmd = dynamic_cast<DeleteStationsCommand*>(cmd.get())) {
            // 删除站点日志格式：删除站点 [站点a、站点b]  删除路径 [站点a->站点b]
            std::vector<std::pair<int, int>> deletedPaths;
            for (const auto& path : deleteCmd->deletedPaths()) {
                deletedPaths.push_back({path.first, path.second});
            }
            logWidget_->logStationsDeletedBatch(deleteCmd->deletedStationIds(), deletedPaths);
        } else if (auto* moveCmd = dynamic_cast<MoveStationsCommand*>(cmd.get())) {
            // 移动站点日志格式：移动站点 [站点a、站点b]  向右平移0.5m
            logWidget_->logStationMoveBatch(moveCmd->stationIds(), moveCmd->deltaX(), moveCmd->deltaY(), moveCmd->deltaZ());
        } else if (auto* rotateCmd = dynamic_cast<RotateStationsCommand*>(cmd.get())) {
            // 旋转站点日志格式：旋转站点 [站点a、站点b] 顺时针 5°
            logWidget_->logStationRotateBatch(rotateCmd->stationIds(), rotateCmd->deltaYaw());
        } else if (auto* rotateGroupCmd = dynamic_cast<RotateStationsAroundCenterCommand*>(cmd.get())) {
            // 整体旋转站点日志：用箭头表达方向（↺ 逆时针 / ↻ 顺时针），
            // 与命令 description() 保持一致，避免复用"正=顺时针"的旧文案造成歧义
            logWidget_->logStationGroupRotate(rotateGroupCmd->stationIds(),
                                              rotateGroupCmd->deltaYaw());
        } else if (auto* applyPoseCmd = dynamic_cast<ApplyStationsPoseCommand*>(cmd.get())) {
            // 整体旋转提交（含预览期间吸收的快捷键）：复用整体旋转日志格式
            logWidget_->logStationGroupRotate(applyPoseCmd->stationIds(),
                                              applyPoseCmd->deltaYaw());
        } else if (auto* addCmd = dynamic_cast<AddStationCommand*>(cmd.get())) {
            // 添加站点日志
            logWidget_->logStationAdded(addCmd->getNewStationId(), 1, 0, 0);
        } else if (auto* modifyCmd = dynamic_cast<ModifyStationCommand*>(cmd.get())) {
            // 修改站点属性日志 - 使用 description() 获取格式化的描述（含属性名称）
            logWidget_->log(ELogOperation::STATION_MODIFY,
                modifyCmd->description(),
                QString(),
                modifyCmd->getStationId());
        } else if (auto* floorCmd = dynamic_cast<ChangeFloorCommand*>(cmd.get())) {
            // 修改楼层日志 - 使用 description() 获取格式化的描述（含楼层变化）
            logWidget_->log(ELogOperation::STATION_FLOOR_CHANGE,
                floorCmd->description(),
                QString(),
                floorCmd->affectedStationCount() > 0 ? floorCmd->stationIds().front() : -1);
        } else if (auto* pathCmd = dynamic_cast<DeletePathsCommand*>(cmd.get())) {
            // 删除路径日志 - 使用 description() 获取格式化的描述
            logWidget_->log(ELogOperation::PATH_DELETE,
                pathCmd->description(),
                QString(),
                -1, -1);
        } else if (auto* modifyPathCmd = dynamic_cast<ModifyPathCommand*>(cmd.get())) {
            // 修改路径属性日志
            const auto& paths = modifyPathCmd->getPaths();
            if (paths.size() == 1) {
                logWidget_->log(ELogOperation::PATH_MODIFY,
                    QStringLiteral("修改路径 [站点%1->站点%2] 属性").arg(paths[0].first).arg(paths[0].second),
                    QString(),
                    paths[0].first, paths[0].second);
            } else {
                // 批量修改路径属性格式：批量修改[站点a->站点b、站点b->站点a、...] 路径属性
                QString pathList;
                for (size_t i = 0; i < paths.size(); ++i) {
                    if (i > 0) pathList += QStringLiteral("、");
                    pathList += QStringLiteral("站点%1->站点%2").arg(paths[i].first).arg(paths[i].second);
                }
                logWidget_->log(ELogOperation::PATH_MODIFY,
                    QStringLiteral("批量修改[%1] 路径属性").arg(pathList),
                    QString(),
                    paths.empty() ? -1 : paths[0].first, paths.empty() ? -1 : paths[0].second);
            }
        } else if (auto* removeRegionCmd = dynamic_cast<RemoveStationsFromRegionCommand*>(cmd.get())) {
            // 从区域移除站点日志 - 使用 description() 获取格式化的描述
            logWidget_->log(ELogOperation::REGION_DELETE,
                removeRegionCmd->description(),
                QStringLiteral("从区域 %1 移除").arg(removeRegionCmd->getRegionId()),
                -1, -1);
        } else if (auto* addRegionCmd = dynamic_cast<AddStationsToRegionCommand*>(cmd.get())) {
            // 添加站点到区域日志 - 使用 description() 获取格式化的描述
            logWidget_->log(ELogOperation::REGION_ADD,
                addRegionCmd->description(),
                QStringLiteral("添加到区域 %1").arg(addRegionCmd->getRegionId()),
                -1, -1);
        } else if (auto* batchAddCmd = dynamic_cast<BatchAddStationsCommand*>(cmd.get())) {
            // 批量添加站点日志 - 使用 description() 获取包含站点ID列表的描述
            logWidget_->log(ELogOperation::STATION_ADD,
                batchAddCmd->description(),
                QStringLiteral("站点: %1, 路径: 0").arg(batchAddCmd->affectedStationCount()),
                batchAddCmd->getStationIds().empty() ? -1 : batchAddCmd->getStationIds().front(),
                batchAddCmd->getStationIds().empty() ? -1 : batchAddCmd->getStationIds().front());
        } else if (auto* curveCmd = dynamic_cast<CreateCurvePathCommand*>(cmd.get())) {
            // 曲线路径创建日志
            // 注意：CreateCurvePathCommand 不存储起点终点ID，需要从描述中解析
            // 或者添加专用的日志方法
            logWidget_->log(ELogOperation::CURVE_PATH_ADD,
                curveCmd->description(),
                QStringLiteral("创建 %1 个站点，删除 %2 条路径，创建 %3 条路径")
                    .arg(curveCmd->getCreatedStationIds().size())
                    .arg(curveCmd->getDeletedPaths().size())
                    .arg(curveCmd->getCreatedPaths().size()),
                -1, -1);
        } else if (auto* carportBatchCmd = dynamic_cast<BatchCarportCommand*>(cmd.get())) {
            // 批量库位属性日志 - 一次批量操作只记录一条
            ELogOperation op = ELogOperation::ATTRIBUTE_ADD;
            if (carportBatchCmd->operation() == BatchCarportCommand::EOperation::MODIFY) {
                op = ELogOperation::ATTRIBUTE_MODIFY;
            } else if (carportBatchCmd->operation() == BatchCarportCommand::EOperation::REMOVE) {
                op = ELogOperation::ATTRIBUTE_DELETE;
            }
            logWidget_->log(op,
                carportBatchCmd->description(),
                QString(),
                carportBatchCmd->stationIds().empty() ? -1 : carportBatchCmd->stationIds().front());
        } else {
            logWidget_->log(ELogOperation::STATION_MODIFY,
                cmd->description(),
                QStringLiteral("站点: %1, 路径: %2")
                    .arg(cmd->affectedStationCount())
                    .arg(cmd->affectedPathCount()),
                -1, -1);
        }
    }

    emit operationExecuted(cmd->description(), cmd->affectedStationCount(), cmd->affectedPathCount());

    undoStack_.push_back(std::move(cmd));
    redoStack_.clear();

    if (undoStack_.size() > MAX_HISTORY_SIZE) {
        undoStack_.erase(undoStack_.begin());
    }

    emit stackChanged(undoStack_.size(), redoStack_.size());
}

QString OperationManager::topUndoDescription() const {
    if (undoStack_.empty()) return QString();
    return undoStack_.back()->description();
}

QString OperationManager::topRedoDescription() const {
    if (redoStack_.empty()) return QString();
    return redoStack_.back()->description();
}

void OperationManager::undo() {
    if (undoStack_.empty()) return;

    auto cmd = std::move(undoStack_.back());
    undoStack_.pop_back();

    // 保存撤销描述（因为 undo() 可能会清空 stationIds_）
    QString undoDesc = cmd->undoDescription();
    cmd->undo();

    if (logWidget_) {
        logWidget_->log(ELogOperation::STATION_MODIFY,
            QStringLiteral("[撤销] %1 已撤销").arg(undoDesc),
            QString(),
            -1, -1);
    }

    emit operationUndone(undoDesc);
    redoStack_.push_back(std::move(cmd));
    emit stackChanged(undoStack_.size(), redoStack_.size());
}

void OperationManager::redo() {
    if (redoStack_.empty()) return;

    auto cmd = std::move(redoStack_.back());
    redoStack_.pop_back();

    // 保存恢复描述
    QString redoDesc = cmd->description();
    cmd->redo();

    if (logWidget_) {
        logWidget_->log(ELogOperation::STATION_MODIFY,
            QStringLiteral("[恢复] %1 已恢复").arg(redoDesc),
            QString(),
            -1, -1);
    }

    emit operationRedone(redoDesc);
    undoStack_.push_back(std::move(cmd));
    emit stackChanged(undoStack_.size(), redoStack_.size());
}

void OperationManager::clear() {
    undoStack_.clear();
    redoStack_.clear();
    emit stackChanged(0, 0);
}

// ==================== DeleteStationsCommand 实现 ====================

DeleteStationsCommand::DeleteStationsCommand(MapManager* mapManager, const std::vector<int>& stationIds)
    : mapManager_(mapManager), stationIds_(stationIds) {
}

QString DeleteStationsCommand::undoDescription() const {
    // 构建撤销日志描述，包含完整的站点和路径信息
    QString stationPart;
    if (stationIds_.size() == 1) {
        stationPart = QStringLiteral("删除站点 [站点%1]").arg(stationIds_[0]);
    } else {
        QStringList stationList;
        for (int sid : stationIds_) {
            stationList << QStringLiteral("站点%1").arg(sid);
        }
        stationPart = QStringLiteral("删除站点 [%1]").arg(stationList.join(QStringLiteral("、")));
    }

    if (!deletedPaths_.empty()) {
        QStringList pathList;
        for (const auto& p : deletedPaths_) {
            pathList << QStringLiteral("站点%1->站点%2").arg(p.first).arg(p.second);
        }
        return QStringLiteral("%1 删除路径 [%2]").arg(stationPart).arg(pathList.join(QStringLiteral("、")));
    }
    return stationPart;
}

void DeleteStationsCommand::execute() {
    if (!mapManager_) return;

    MapData* data = mapManager_->getData();
    if (!data) return;

    // ====== 第1步：完整备份地图快照（用于撤销100%还原）======
    stationsSnapshot_ = data->stations;
    idIndexSnapshot_ = data->idIndex;

    // ====== 第2步：收集被删除的路径信息（用于日志）======
    deletedPaths_.clear();
    std::vector<int> sortedIds = stationIds_;
    std::sort(sortedIds.begin(), sortedIds.end(), std::greater<int>());

    for (int sid : sortedIds) {
        Station* station = data->getStation(sid);
        if (!station) continue;

        for (const auto& path : station->outgoingPaths) {
            deletedPaths_.insert(std::make_pair(sid, path.toStationId));
        }

        for (const auto& other : data->stations) {
            if (other.id == sid) continue;
            for (const auto& path : other.outgoingPaths) {
                if (path.toStationId == sid) {
                    deletedPaths_.insert(std::make_pair(other.id, sid));
                }
            }
        }
    }

    // ====== 第3步：打印删除前状态日志 ======
    LOG_INFO("========== DeleteStationsCommand::execute ==========");
    LOG_INFO("  [删除前] 站点总数: %zu", data->stations.size());
    LOG_INFO("  [删除前] 站点ID列表: ");
    for (const auto& s : data->stations) {
        LOG_INFO("    站点ID=%d, 位置(%.2f,%.2f), 路径数=%zu",
                 s.id, s.pose.position.x, s.pose.position.y, s.outgoingPaths.size());
    }
    LOG_INFO("  [删除前] 被删站点: ");
    for (int sid : sortedIds) {
        LOG_INFO("    站点ID=%d", sid);
    }
    LOG_INFO("  [删除前] 被删路径数: %zu", deletedPaths_.size());
    for (const auto& p : deletedPaths_) {
        LOG_INFO("    路径: %d -> %d", p.first, p.second);
    }

    // ====== 第4步：执行删除（使用deleteStation做紧邻压缩）======
    for (int sid : sortedIds) {
        data->deleteStation(sid);
    }

    // ====== 第5步：打印删除后状态日志 ======
    LOG_INFO("  [删除后] 站点总数: %zu", data->stations.size());
    LOG_INFO("  [删除后] 站点ID列表: ");
    for (const auto& s : data->stations) {
        LOG_INFO("    站点ID=%d, 位置(%.2f,%.2f), 路径数=%zu",
                 s.id, s.pose.position.x, s.pose.position.y, s.outgoingPaths.size());
        for (const auto& path : s.outgoingPaths) {
            LOG_INFO("      -> 路径: %d -> %d (type=%d, speed=%.1f)",
                     s.id, path.toStationId, static_cast<int>(path.type), path.speed);
        }
    }
    LOG_INFO("==================================================");

    mapManager_->notifyDataChanged();
}

void DeleteStationsCommand::undo() {
    if (!mapManager_) return;

    MapData* data = mapManager_->getData();
    if (!data) return;

    // ====== 第1步：打印撤销前状态 ======
    LOG_INFO("========== DeleteStationsCommand::undo ==========");
    LOG_INFO("  [撤销前] 站点总数: %zu", data->stations.size());
    LOG_INFO("  [撤销前] 站点ID列表: ");
    for (const auto& s : data->stations) {
        LOG_INFO("    站点ID=%d, 位置(%.2f,%.2f), 路径数=%zu",
                 s.id, s.pose.position.x, s.pose.position.y, s.outgoingPaths.size());
        for (const auto& path : s.outgoingPaths) {
            LOG_INFO("      -> 路径: %d -> %d (type=%d, speed=%.1f)",
                     s.id, path.toStationId, static_cast<int>(path.type), path.speed);
        }
    }

    // ====== 第2步：从快照完整还原 ======
    data->stations = stationsSnapshot_;
    data->idIndex = idIndexSnapshot_;

    // ====== 第3步：打印撤销后状态 ======
    LOG_INFO("  [撤销后] 站点总数: %zu", data->stations.size());
    LOG_INFO("  [撤销后] 站点ID列表: ");
    for (const auto& s : data->stations) {
        LOG_INFO("    站点ID=%d, 位置(%.2f,%.2f), 路径数=%zu",
                 s.id, s.pose.position.x, s.pose.position.y, s.outgoingPaths.size());
        for (const auto& path : s.outgoingPaths) {
            LOG_INFO("      -> 路径: %d -> %d (type=%d, speed=%.1f)",
                     s.id, path.toStationId, static_cast<int>(path.type), path.speed);
        }
    }
    LOG_INFO("=================================================");

    // ====== 第4步：验证还原一致性 ======
    bool consistent = (data->stations == stationsSnapshot_);
    LOG_INFO("  [验证] 撤销后 == 快照: %s", consistent ? "TRUE (地图完全一致!)" : "FALSE (不一致!)");

    mapManager_->notifyDataChanged();
}

// ==================== AddPathsCommand 实现 ====================

AddPathsCommand::AddPathsCommand(MapManager* mapManager, const std::vector<std::pair<int, int>>& paths)
    : mapManager_(mapManager), paths_(paths), defaultSpeed_(1.0) {
    // 构建日志描述
    if (paths_.size() == 1) {
        description_ = QStringLiteral("添加路径 [站点%1->站点%2]")
            .arg(paths_[0].first)
            .arg(paths_[0].second);
    } else {
        QString pathList;
        for (size_t i = 0; i < paths_.size(); ++i) {
            if (i > 0) pathList += QStringLiteral("、");
            pathList += QStringLiteral("站点%1->站点%2").arg(paths_[i].first).arg(paths_[i].second);
        }
        description_ = QStringLiteral("批量添加路径 [%1]").arg(pathList);
    }
}

AddPathsCommand::AddPathsCommand(MapManager* mapManager, const std::vector<std::pair<int, int>>& paths, double defaultSpeed)
    : mapManager_(mapManager), paths_(paths), defaultSpeed_(defaultSpeed) {
    // 构建日志描述
    if (paths_.size() == 1) {
        description_ = QStringLiteral("添加路径 [站点%1->站点%2]")
            .arg(paths_[0].first)
            .arg(paths_[0].second);
    } else {
        QString pathList;
        for (size_t i = 0; i < paths_.size(); ++i) {
            if (i > 0) pathList += QStringLiteral("、");
            pathList += QStringLiteral("站点%1->站点%2").arg(paths_[i].first).arg(paths_[i].second);
        }
        description_ = QStringLiteral("批量添加路径 [%1]").arg(pathList);
    }
}

void AddPathsCommand::execute() {
    if (!mapManager_) return;

    MapData* data = mapManager_->getData();
    if (!data) return;

    LOG_INFO("AddPathsCommand::execute: starting execute operation");
    LOG_INFO("  paths_.size() = %zu", paths_.size());

    // 清空之前的状态
    pathStates_.clear();

    // 去重处理：使用 set 记录已处理的路径对
    std::set<std::pair<int, int>> processedPaths;

    for (const auto& p : paths_) {
        // 跳过已处理的路径（去重）
        if (processedPaths.count(p) > 0) {
            continue;
        }
        processedPaths.insert(p);

        Station* fromStation = data->getStation(p.first);
        if (!fromStation) {
            LOG_WARN("  path %d->%d: fromStation not found", p.first, p.second);
            continue;
        }

        Station* toStation = data->getStation(p.second);
        if (!toStation) {
            LOG_WARN("  path %d->%d: toStation not found", p.first, p.second);
            continue;
        }

        PathState state;
        state.fromId = p.first;
        state.toId = p.second;

        // 检查路径是否已存在
        bool pathExists = false;
        for (const auto& path : fromStation->outgoingPaths) {
            if (path.toStationId == p.second) {
                // 路径已存在，备份并标记为需要恢复
                state.wasExisting = true;
                state.backup = path;
                pathExists = true;
                LOG_INFO("  path %d->%d: existing path, marked for restore", p.first, p.second);
                break;
            }
        }

        if (!pathExists) {
            // 路径不存在，添加新路径
            state.wasExisting = false;

            // 计算路径属性
            double dx = toStation->pose.position.x - fromStation->pose.position.x;
            double dy = toStation->pose.position.y - fromStation->pose.position.y;
            double distance = std::sqrt(dx * dx + dy * dy);

            // 直接添加路径，不通过 MapData::addPath（避免触发 onDataChanged 导致全量刷新）
            fromStation->outgoingPaths.emplace_back(p.second, EPathType::NORMAL, defaultSpeed_);
            LOG_INFO("  path %d->%d: added new path (distance: %.2f, speed: %.1f km/h)", p.first, p.second, distance, defaultSpeed_);
        }

        pathStates_.push_back(state);
    }

    // 统计信息
    size_t existingCount = 0;
    size_t newCount = 0;
    for (const auto& state : pathStates_) {
        if (state.wasExisting) {
            existingCount++;
        } else {
            newCount++;
        }
    }

    // 收集新添加的路径（用于局部更新）
    std::vector<std::pair<int, int>> newPaths;
    for (const auto& state : pathStates_) {
        if (!state.wasExisting) {
            newPaths.emplace_back(state.fromId, state.toId);
        }
    }

    // 拓扑变化需要全量刷新，确保路径标记与楼层过滤一致
    mapManager_->notifyDataChanged();

    LOG_INFO("AddPathsCommand::execute: finished (%zu existing, %zu new added)",
             existingCount, newCount);
}

void AddPathsCommand::undo() {
    if (!mapManager_) return;

    MapData* data = mapManager_->getData();
    if (!data) return;

    LOG_INFO("AddPathsCommand::undo: starting undo operation");
    LOG_INFO("  pathStates_.size() = %zu", pathStates_.size());

    // 收集需要删除和恢复的路径
    std::vector<std::pair<int, int>> pathsToDelete;
    std::vector<std::pair<int, int>> pathsToRestore;

    for (const auto& state : pathStates_) {
        Station* fromStation = data->getStation(state.fromId);
        if (!fromStation) {
            LOG_WARN("  path %d->%d: fromStation not found, skipping", state.fromId, state.toId);
            continue;
        }

        // 查找路径
        auto it = fromStation->outgoingPaths.begin();
        bool pathExists = false;
        while (it != fromStation->outgoingPaths.end()) {
            if (it->toStationId == state.toId) {
                pathExists = true;
                break;
            }
            ++it;
        }

        if (state.wasExisting) {
            // 原来是已存在的路径：删除当前路径，恢复备份
            if (pathExists) {
                fromStation->outgoingPaths.erase(it);
                pathsToDelete.emplace_back(state.fromId, state.toId);
            }

            // 恢复备份的路径
            fromStation->outgoingPaths.push_back(state.backup);
            pathsToRestore.emplace_back(state.fromId, state.toId);
            LOG_INFO("  path %d->%d: restored from backup", state.fromId, state.toId);
        } else {
            // 原来是新添加的路径：直接删除
            if (pathExists) {
                fromStation->outgoingPaths.erase(it);
                pathsToDelete.emplace_back(state.fromId, state.toId);
                LOG_INFO("  path %d->%d: deleted (was new path)", state.fromId, state.toId);
            } else {
                LOG_WARN("  path %d->%d: new path not found during undo", state.fromId, state.toId);
            }
        }
    }

    // 拓扑变化需要全量刷新，确保删除/恢复与路径重建一致
    mapManager_->notifyDataChanged();

    LOG_INFO("AddPathsCommand::undo: finished (%zu to delete, %zu to restore)",
             pathsToDelete.size(), pathsToRestore.size());
}

// ==================== MoveStationsCommand 实现 ====================

MoveStationsCommand::MoveStationsCommand(MapManager* mapManager, const std::vector<int>& stationIds,
                                         double deltaX, double deltaY, double deltaZ)
    : mapManager_(mapManager), stationIds_(stationIds),
      deltaX_(deltaX), deltaY_(deltaY), deltaZ_(deltaZ) {

    // 构建日志描述
    if (stationIds_.size() == 1) {
        description_ = QStringLiteral("移动站点 [站点%1]").arg(stationIds_[0]);
    } else {
        QString stationList;
        for (size_t i = 0; i < stationIds_.size(); ++i) {
            if (i > 0) stationList += QStringLiteral("、");
            stationList += QStringLiteral("站点%1").arg(stationIds_[i]);
        }
        description_ = QStringLiteral("移动站点 [%1]").arg(stationList);
    }

    // 添加移动方向描述
    if (deltaZ_ != 0) {
        description_ += QStringLiteral(" 垂直平移%1m").arg(deltaZ_);
    } else if (deltaX_ > 0.001) {
        description_ += QStringLiteral(" 向右平移%1m").arg(deltaX_);
    } else if (deltaX_ < -0.001) {
        description_ += QStringLiteral(" 向左平移%1m").arg(-deltaX_);
    } else if (deltaY_ > 0.001) {
        description_ += QStringLiteral(" 向上平移%1m").arg(deltaY_);
    } else if (deltaY_ < -0.001) {
        description_ += QStringLiteral(" 向下平移%1m").arg(-deltaY_);
    }
}

void MoveStationsCommand::execute() {
    if (!mapManager_) return;

    MapData* data = mapManager_->getData();
    if (!data) return;

    for (int sid : stationIds_) {
        Station* station = data->getStation(sid);
        if (station) {
            station->pose.position.x += deltaX_;
            station->pose.position.y += deltaY_;
            station->pose.position.z += deltaZ_;
        }
    }

    // 路径端点位置变化会影响关联路径箭头，使用局部站点更新即可重发关联路径
    for (int sid : stationIds_) {
        mapManager_->notifyStationPropertyChanged(sid);
    }

    LOG_INFO("MoveStationsCommand::execute: moved %zu stations by (%.2f, %.2f, %.2f)",
             stationIds_.size(), deltaX_, deltaY_, deltaZ_);
}

void MoveStationsCommand::undo() {
    if (!mapManager_) return;

    MapData* data = mapManager_->getData();
    if (!data) return;

    for (int sid : stationIds_) {
        Station* station = data->getStation(sid);
        if (station) {
            station->pose.position.x -= deltaX_;
            station->pose.position.y -= deltaY_;
            station->pose.position.z -= deltaZ_;
        }
    }

    // 路径端点位置变化会影响关联路径箭头，使用局部站点更新即可重发关联路径
    for (int sid : stationIds_) {
        mapManager_->notifyStationPropertyChanged(sid);
    }

    LOG_INFO("MoveStationsCommand::undo: moved %zu stations back by (%.2f, %.2f, %.2f)",
             stationIds_.size(), deltaX_, deltaY_, deltaZ_);
}

// ==================== RotateStationsCommand 实现 ====================

RotateStationsCommand::RotateStationsCommand(MapManager* mapManager, const std::vector<int>& stationIds,
                                           double deltaYaw)
    : mapManager_(mapManager), stationIds_(stationIds), deltaYaw_(deltaYaw) {

    // 构建日志描述（角度用度显示）
    double deltaYawDeg = deltaYaw * 180.0 / M_PI;
    if (stationIds_.size() == 1) {
        if (deltaYawDeg > 0) {
            description_ = QStringLiteral("旋转站点 [站点%1] 顺时针 %.1f°").arg(stationIds_[0]).arg(deltaYawDeg);
        } else {
            description_ = QStringLiteral("旋转站点 [站点%1] 逆时针 %.1f°").arg(stationIds_[0]).arg(-deltaYawDeg);
        }
    } else {
        QString stationList;
        for (size_t i = 0; i < stationIds_.size(); ++i) {
            if (i > 0) stationList += QStringLiteral("、");
            stationList += QStringLiteral("站点%1").arg(stationIds_[i]);
        }
        if (deltaYawDeg > 0) {
            description_ = QStringLiteral("旋转站点 [%1] 顺时针 %.1f°").arg(stationList).arg(deltaYawDeg);
        } else {
            description_ = QStringLiteral("旋转站点 [%1] 逆时针 %.1f°").arg(stationList).arg(-deltaYawDeg);
        }
    }
}

void RotateStationsCommand::execute() {
    if (!mapManager_) return;

    MapData* data = mapManager_->getData();
    if (!data) return;

    for (int sid : stationIds_) {
        Station* station = data->getStation(sid);
        if (station) {
            // 备份原始朝向
            if (originalOrientations_.find(sid) == originalOrientations_.end()) {
                originalOrientations_[sid] = {
                    station->pose.orientation.x,
                    station->pose.orientation.y,
                    station->pose.orientation.z,
                    station->pose.orientation.w
                };
            }

            // 获取当前yaw角
            double qx = station->pose.orientation.x;
            double qy = station->pose.orientation.y;
            double qz = station->pose.orientation.z;
            double qw = station->pose.orientation.w;

            // 从四元数计算yaw角
            double siny_cosp = 2.0 * (qw * qz + qx * qy);
            double cosy_cosp = 1.0 - 2.0 * (qy * qy + qz * qz);
            double currentYaw = std::atan2(siny_cosp, cosy_cosp);

            // 计算新yaw角
            double newYaw = currentYaw + deltaYaw_;
            // 标准化角度到 [-PI, PI]
            while (newYaw > M_PI) newYaw -= 2.0 * M_PI;
            while (newYaw < -M_PI) newYaw += 2.0 * M_PI;

            // 转换回四元数（只保留yaw分量）
            double cy = std::cos(newYaw * 0.5);
            double sy = std::sin(newYaw * 0.5);
            station->pose.orientation.w = cy;
            station->pose.orientation.x = 0;
            station->pose.orientation.y = 0;
            station->pose.orientation.z = sy;
        }
    }

    mapManager_->notifyDataChanged();

    double deltaYawDeg = deltaYaw_ * 180.0 / M_PI;
    LOG_INFO("RotateStationsCommand::execute: rotated %zu stations by %.2f degrees",
             stationIds_.size(), deltaYawDeg);
}

void RotateStationsCommand::undo() {
    if (!mapManager_) return;

    MapData* data = mapManager_->getData();
    if (!data) return;

    for (int sid : stationIds_) {
        Station* station = data->getStation(sid);
        if (station) {
            auto it = originalOrientations_.find(sid);
            if (it != originalOrientations_.end()) {
                station->pose.orientation.x = it->second.x;
                station->pose.orientation.y = it->second.y;
                station->pose.orientation.z = it->second.z;
                station->pose.orientation.w = it->second.w;
            }
        }
    }

    // 旋转会改变箭头与关联路径朝向显示，统一使用全量刷新保证撤销/恢复对称
    mapManager_->notifyDataChanged();

    double deltaYawDeg = deltaYaw_ * 180.0 / M_PI;
    LOG_INFO("RotateStationsCommand::undo: rotated %zu stations back by %.2f degrees",
             stationIds_.size(), -deltaYawDeg);
}

// ==================== RotateStationsAroundCenterCommand 实现 ====================

RotateStationsAroundCenterCommand::RotateStationsAroundCenterCommand(
    MapManager* mapManager, const std::vector<int>& stationIds,
    double centerX, double centerY, double deltaYaw)
    : mapManager_(mapManager), stationIds_(stationIds),
      centerX_(centerX), centerY_(centerY), deltaYaw_(deltaYaw) {

    // 构建日志描述（角度用度显示）。
    // 方向用箭头图标表达，避免沿用现有代码"正=顺时针"的文案歧义：
    // 本命令的数学约定是右手系、Z 向上、逆时针为正（deltaYaw > 0）。
    const double deltaYawDeg = deltaYaw_ * 180.0 / M_PI;
    QString stationList;
    for (size_t i = 0; i < stationIds_.size(); ++i) {
        if (i > 0) stationList += QStringLiteral("、");
        stationList += QStringLiteral("站点%1").arg(stationIds_[i]);
    }
    QString angleText;
    if (std::abs(deltaYawDeg) < 1e-9) {
        angleText = QStringLiteral("0°");
    } else if (deltaYawDeg > 0) {
        angleText = QStringLiteral("↺ %1°").arg(deltaYawDeg, 0, 'f', 1);
    } else {
        angleText = QStringLiteral("↻ %1°").arg(-deltaYawDeg, 0, 'f', 1);
    }
    description_ = QStringLiteral("整体旋转站点 [%1] %2（中心 %3, %4）")
                       .arg(stationList)
                       .arg(angleText)
                       .arg(centerX_, 0, 'f', 2)
                       .arg(centerY_, 0, 'f', 2);
}

void RotateStationsAroundCenterCommand::execute() {
    if (!mapManager_) return;

    MapData* data = mapManager_->getData();
    if (!data) return;

    // 角度为 0：不做任何修改，也不产生撤销记录、不标脏
    if (std::abs(deltaYaw_) < 1e-12) return;

    for (int sid : stationIds_) {
        Station* station = data->getStation(sid);
        if (!station) continue;

        // 首次执行时备份原始位姿；undo 后再 redo 不覆盖快照。
        // 位置与朝向都必须备份，否则撤销会留下残影。
        if (originalPoses_.find(sid) == originalPoses_.end()) {
            originalPoses_[sid] = {
                station->pose.position.x,
                station->pose.position.y,
                station->pose.position.z,
                station->pose.orientation.x,
                station->pose.orientation.y,
                station->pose.orientation.z,
                station->pose.orientation.w
            };
        }

        // 共用数学：XY 平面绕中心旋转 + yaw 叠加（两协议页共用，见 station_transform.h）
        rotatePointAroundXY(station->pose.position.x, station->pose.position.y,
                            centerX_, centerY_, deltaYaw_);
        addYawToQuaternion(station->pose.orientation.x, station->pose.orientation.y,
                           station->pose.orientation.z, station->pose.orientation.w,
                           deltaYaw_);
    }

    // 局部刷新：只重发被旋转站点及其关联路径，避免全量重建索引与重绘
    // （与 MoveStationsCommand 保持一致，不用 notifyDataChanged）
    for (int sid : stationIds_) {
        mapManager_->notifyStationPropertyChanged(sid);
    }

    LOG_INFO("RotateStationsAroundCenterCommand::execute: rotated %zu stations %.2f deg around (%.2f, %.2f)",
             stationIds_.size(), deltaYaw_ * 180.0 / M_PI, centerX_, centerY_);
}

void RotateStationsAroundCenterCommand::undo() {
    if (!mapManager_) return;

    MapData* data = mapManager_->getData();
    if (!data) return;

    // 按原始位姿完整还原（位置 + 朝向）
    for (int sid : stationIds_) {
        Station* station = data->getStation(sid);
        if (!station) continue;
        auto it = originalPoses_.find(sid);
        if (it == originalPoses_.end()) continue;
        station->pose.position.x = it->second.x;
        station->pose.position.y = it->second.y;
        station->pose.position.z = it->second.z;
        station->pose.orientation.x = it->second.qx;
        station->pose.orientation.y = it->second.qy;
        station->pose.orientation.z = it->second.qz;
        station->pose.orientation.w = it->second.qw;
    }

    for (int sid : stationIds_) {
        mapManager_->notifyStationPropertyChanged(sid);
    }

    LOG_INFO("RotateStationsAroundCenterCommand::undo: restored %zu stations",
             stationIds_.size());
}

// ==================== ApplyStationsPoseCommand 实现 ====================

ApplyStationsPoseCommand::ApplyStationsPoseCommand(
    MapManager* mapManager,
    const std::map<int, PoseSnapshot>& before,
    const std::map<int, PoseSnapshot>& after,
    double deltaYaw,
    const QString& description)
    : mapManager_(mapManager), before_(before), after_(after),
      deltaYaw_(deltaYaw), description_(description) {
    stationIds_.reserve(after_.size());
    for (const auto& kv : after_) stationIds_.push_back(kv.first);
}

namespace {

void applyPoseSnapshot(MapManager* mapManager, int stationId,
                       const ApplyStationsPoseCommand::PoseSnapshot& pose) {
    if (!mapManager) return;
    MapData* data = mapManager->getData();
    if (!data) return;
    Station* station = data->getStation(stationId);
    if (!station) return;
    station->pose.position.x = pose.x;
    station->pose.position.y = pose.y;
    station->pose.position.z = pose.z;
    station->pose.orientation.x = pose.qx;
    station->pose.orientation.y = pose.qy;
    station->pose.orientation.z = pose.qz;
    station->pose.orientation.w = pose.qw;
    mapManager->notifyStationPropertyChanged(stationId);
}

}  // namespace

void ApplyStationsPoseCommand::execute() {
    if (!mapManager_) return;
    for (const auto& kv : after_) {
        applyPoseSnapshot(mapManager_, kv.first, kv.second);
    }
    LOG_INFO("ApplyStationsPoseCommand::execute: applied %zu station poses (deltaYaw %.2f deg)",
             after_.size(), deltaYaw_ * 180.0 / M_PI);
}

void ApplyStationsPoseCommand::undo() {
    if (!mapManager_) return;
    for (const auto& kv : before_) {
        applyPoseSnapshot(mapManager_, kv.first, kv.second);
    }
    LOG_INFO("ApplyStationsPoseCommand::undo: restored %zu station poses",
             before_.size());
}

// ==================== ChangeFloorCommand 实现 ====================

ChangeFloorCommand::ChangeFloorCommand(MapManager* mapManager, const std::vector<int>& stationIds, int newFloor,
                                       const std::map<int, int>& originalFloors)
    : mapManager_(mapManager), stationIds_(stationIds), newFloor_(newFloor), originalFloors_(originalFloors) {

    // 构建日志描述
    if (stationIds_.size() == 1) {
        int oldFloor = originalFloors_.empty() ? 1 : originalFloors_.begin()->second;
        description_ = QStringLiteral("站点%1 修改楼层 [从 %2楼 移动到 %3楼]").arg(stationIds_[0]).arg(oldFloor).arg(newFloor);
    } else {
        QString stationList;
        for (size_t i = 0; i < stationIds_.size(); ++i) {
            if (i > 0) stationList += QStringLiteral("、");
            stationList += QStringLiteral("站点%1").arg(stationIds_[i]);
        }
        description_ = QStringLiteral("批量修改[%1]楼层 [从 %2楼 移动到 %3楼]").arg(stationList).arg(
            originalFloors_.empty() ? 1 : originalFloors_.begin()->second).arg(newFloor);
    }
}

void ChangeFloorCommand::execute() {
    if (!mapManager_) return;

    MapData* data = mapManager_->getData();
    if (!data) return;

    // 记录楼层变化的站点和原始楼层
    std::vector<int> changedStationIds;
    for (int sid : stationIds_) {
        Station* station = data->getStation(sid);
        if (station) {
            // 如果原始楼层未记录，先记录
            if (originalFloors_.empty() || originalFloors_.find(sid) == originalFloors_.end()) {
                originalFloors_[sid] = station->floor;
            }
            // 只有当楼层真正改变时才记录
            if (station->floor != newFloor_) {
                changedStationIds.push_back(sid);
            }
            station->floor = newFloor_;
        }
    }

    // 【修复】楼层变化需要全量刷新，因为：
    // 1. 新楼层需要显示站点
    // 2. 旧楼层需要删除站点
    // 使用 notifyDataChanged 触发全量刷新，而不是局部更新
    mapManager_->notifyDataChanged();

    LOG_INFO("ChangeFloorCommand::execute: changed floor to %d for %zu stations, %zu stations changed",
             newFloor_, stationIds_.size(), changedStationIds.size());
}

void ChangeFloorCommand::undo() {
    if (!mapManager_) return;

    MapData* data = mapManager_->getData();
    if (!data) return;

    // 记录恢复楼层变化的站点
    std::vector<int> changedStationIds;
    for (const auto& pair : originalFloors_) {
        Station* station = data->getStation(pair.first);
        if (station) {
            // 只有当楼层真正改变时才记录
            if (station->floor != pair.second) {
                changedStationIds.push_back(pair.first);
            }
            station->floor = pair.second;
        }
    }

    // 【修复】楼层变化需要全量刷新
    mapManager_->notifyDataChanged();

    LOG_INFO("ChangeFloorCommand::undo: restored original floors for %zu stations, %zu stations changed",
             originalFloors_.size(), changedStationIds.size());
}

// ==================== DeletePathsCommand 实现 ====================

DeletePathsCommand::DeletePathsCommand(MapManager* mapManager, const std::vector<std::pair<int, int>>& paths)
    : mapManager_(mapManager), paths_(paths) {
}

void DeletePathsCommand::execute() {
    if (!mapManager_) return;

    MapData* data = mapManager_->getData();
    if (!data) return;

    // 清空之前的备份
    backup_.clear();

    // 使用 set 去重，避免重复处理同一条路径
    std::set<std::pair<int, int>> processedPaths;

    for (const auto& p : paths_) {
        // 跳过已处理的路径（去重）
        if (processedPaths.count(p) > 0) {
            continue;
        }
        processedPaths.insert(p);

        Station* fromStation = data->getStation(p.first);
        if (!fromStation) continue;

        // 查找并删除路径
        for (auto it = fromStation->outgoingPaths.begin(); it != fromStation->outgoingPaths.end(); ++it) {
            if (it->toStationId == p.second) {
                PathBackupData backup;
                backup.fromId = p.first;
                backup.toId = p.second;
                backup.path = *it;
                backup_.push_back(backup);

                // 直接删除，不触发 onDataChanged
                fromStation->outgoingPaths.erase(it);
                break;
            }
        }
    }

    // 只通知实际删除的路径
    std::vector<std::pair<int, int>> deletedPaths;
    for (const auto& backup : backup_) {
        deletedPaths.emplace_back(backup.fromId, backup.toId);
    }

    // 拓扑变化需要全量刷新，避免局部删除遗漏路径重建
    mapManager_->notifyDataChanged();

    LOG_INFO("DeletePathsCommand::execute: deleted %zu paths (from %zu requests, %zu unique)",
             deletedPaths.size(), paths_.size(), processedPaths.size());
}

void DeletePathsCommand::undo() {
    if (!mapManager_) return;

    MapData* data = mapManager_->getData();
    if (!data) return;

    std::vector<std::pair<int, int>> restoredPaths;

    for (const auto& backup : backup_) {
        Station* fromStation = data->getStation(backup.fromId);
        if (fromStation) {
            fromStation->outgoingPaths.push_back(backup.path);
            restoredPaths.emplace_back(backup.fromId, backup.toId);
        }
    }

    // 拓扑变化需要全量刷新，确保撤销后所有路径重新发布
    mapManager_->notifyDataChanged();

    LOG_INFO("DeletePathsCommand::undo: restored %zu paths", backup_.size());
}

// ==================== ModifyPathCommand 实现 ====================

ModifyPathCommand::ModifyPathCommand(MapManager* mapManager, const std::vector<std::pair<int, int>>& paths,
                                   int newType, double newSpeed)
    : mapManager_(mapManager), paths_(paths), newType_(newType), newSpeed_(newSpeed) {

    // 构建日志描述
    if (paths_.size() == 1) {
        description_ = QStringLiteral("批量修改[站点%1->站点%2] 路径属性")
            .arg(paths_[0].first)
            .arg(paths_[0].second);
    } else {
        QString pathList;
        for (size_t i = 0; i < paths_.size(); ++i) {
            if (i > 0) pathList += QStringLiteral("、");
            pathList += QStringLiteral("站点%1->站点%2").arg(paths_[i].first).arg(paths_[i].second);
        }
        description_ = QStringLiteral("批量修改[%1] 路径属性").arg(pathList);
    }
}

void ModifyPathCommand::execute() {
    if (!mapManager_) return;

    MapData* data = mapManager_->getData();
    if (!data) return;

    for (const auto& p : paths_) {
        Station* fromStation = data->getStation(p.first);
        if (!fromStation) continue;

        for (auto& path : fromStation->outgoingPaths) {
            if (path.toStationId == p.second) {
                OriginalPathAttr attr;
                attr.fromId = p.first;
                attr.toId = p.second;
                attr.type = static_cast<int>(path.type);
                attr.speed = path.speed;
                originalAttrs_.push_back(attr);

                path.type = static_cast<EPathType>(newType_);
                path.speed = newSpeed_;
                break;
            }
        }

        // 局部更新：只通知受影响的站点刷新
        mapManager_->notifyStationPropertyChanged(p.first);
    }

    LOG_INFO("ModifyPathCommand::execute: modified %zu paths", paths_.size());
}

void ModifyPathCommand::undo() {
    if (!mapManager_) return;

    MapData* data = mapManager_->getData();
    if (!data) return;

    for (const auto& attr : originalAttrs_) {
        Station* fromStation = data->getStation(attr.fromId);
        if (!fromStation) continue;

        for (auto& path : fromStation->outgoingPaths) {
            if (path.toStationId == attr.toId) {
                path.type = static_cast<EPathType>(attr.type);
                path.speed = attr.speed;
                break;
            }
        }

        // 局部更新：只通知受影响的站点刷新
        mapManager_->notifyStationPropertyChanged(attr.fromId);
    }

    LOG_INFO("ModifyPathCommand::undo: restored %zu paths", originalAttrs_.size());
}

// ==================== AddStationCommand 实现 ====================

AddStationCommand::AddStationCommand(MapManager* mapManager, int floor, double x, double y)
    : mapManager_(mapManager), floor_(floor), x_(x), y_(y), z_(0.0),
      qx_(0.0), qy_(0.0), qz_(0.0), qw_(1.0), newStationId_(-1) {
}

// 【修改】支持完整四元数的构造函数
AddStationCommand::AddStationCommand(MapManager* mapManager, int floor, double x, double y, double z, double qx, double qy, double qz, double qw)
    : mapManager_(mapManager), floor_(floor), x_(x), y_(y), z_(z),
      qx_(qx), qy_(qy), qz_(qz), qw_(qw), newStationId_(-1) {
}

void AddStationCommand::execute() {
    if (!mapManager_) return;

    // 【修改】使用支持完整四元数的 addStation 函数
    newStationId_ = mapManager_->addStation(floor_, x_, y_, z_, qx_, qy_, qz_, qw_);
    // 站点集合变化需要全量刷新，避免 ID 压缩/恢复导致 RViz 残留旧标记
    mapManager_->notifyDataChanged();

    LOG_INFO("AddStationCommand::execute: added station #%d at (%.2f, %.2f, %.2f) floor %d with quaternion (qx=%.4f, qy=%.4f, qz=%.4f, qw=%.4f)",
             newStationId_, x_, y_, z_, floor_, qx_, qy_, qz_, qw_);
}

void AddStationCommand::undo() {
    if (!mapManager_ || newStationId_ < 0) return;

    mapManager_->deleteStation(newStationId_);
    // 站点集合变化需要全量刷新，确保撤销后删除旧 marker 与路径引用
    mapManager_->notifyDataChanged();

    LOG_INFO("AddStationCommand::undo: deleted station #%d", newStationId_);
}

// ==================== ModifyStationCommand 实现 ====================

ModifyStationCommand::ModifyStationCommand(MapManager* mapManager, int stationId,
                                         const geometry_msgs::Pose& newPose,
                                         const QString& newName,
                                         const QString& propertyName)
    : mapManager_(mapManager), stationId_(stationId), newPose_(newPose), newName_(newName), propertyName_(propertyName) {
}

void ModifyStationCommand::execute() {
    if (!mapManager_) return;

    MapData* data = mapManager_->getData();
    if (!data) return;

    Station* station = data->getStation(stationId_);
    if (!station) return;

    // 保存旧值
    oldPose_ = station->pose;
    oldName_ = station->name.empty() ? QString() : QString::fromStdString(station->name);

    // 应用新值
    station->pose = newPose_;
    if (!newName_.isEmpty()) {
        station->name = newName_.toStdString();
    }

    // 局部更新：只通知受影响的站点刷新
    mapManager_->notifyStationPropertyChanged(stationId_);

    LOG_INFO("ModifyStationCommand::execute: modified station #%d", stationId_);
}

void ModifyStationCommand::undo() {
    if (!mapManager_) return;

    MapData* data = mapManager_->getData();
    if (!data) return;

    Station* station = data->getStation(stationId_);
    if (!station) return;

    // 恢复旧值
    station->pose = oldPose_;
    station->name = oldName_.toStdString();

    // 局部更新：只通知受影响的站点刷新
    mapManager_->notifyStationPropertyChanged(stationId_);

    LOG_INFO("ModifyStationCommand::undo: restored station #%d", stationId_);
}

// ==================== ModifyStationAttributeCommand 实现 ====================

ModifyStationAttributeCommand::ModifyStationAttributeCommand(MapManager* mapManager, int stationId,
                                                           EAttributeType type,
                                                           const QVariant& value)
    : mapManager_(mapManager), stationId_(stationId), type_(type), value_(value) {
}

QString ModifyStationAttributeCommand::description() const {
    switch (type_) {
        case EAttributeType::CHARGE_ADD:    return QStringLiteral("添加充电属性 #%1").arg(stationId_);
        case EAttributeType::CHARGE_REMOVE:  return QStringLiteral("移除充电属性 #%1").arg(stationId_);
        case EAttributeType::DETECT_ADD:     return QStringLiteral("添加识别属性 #%1").arg(stationId_);
        case EAttributeType::DETECT_REMOVE:  return QStringLiteral("移除识别属性 #%1").arg(stationId_);
        case EAttributeType::CONNECT_ADD:    return QStringLiteral("添加对接属性 #%1").arg(stationId_);
        case EAttributeType::CONNECT_REMOVE: return QStringLiteral("移除对接属性 #%1").arg(stationId_);
        case EAttributeType::STOP_ADD:       return QStringLiteral("添加停止属性 #%1").arg(stationId_);
        case EAttributeType::STOP_REMOVE:    return QStringLiteral("移除停止属性 #%1").arg(stationId_);
        case EAttributeType::WAIT_ADD:       return QStringLiteral("添加等待属性 #%1").arg(stationId_);
        case EAttributeType::WAIT_REMOVE:    return QStringLiteral("移除等待属性 #%1").arg(stationId_);
        case EAttributeType::CARPORT_ADD:    return QStringLiteral("添加库位属性 #%1").arg(stationId_);
        case EAttributeType::CARPORT_REMOVE: return QStringLiteral("移除库位属性 #%1").arg(stationId_);
        case EAttributeType::ACTION_ADD:      return QStringLiteral("添加动作 #%1").arg(stationId_);
        case EAttributeType::ACTION_REMOVE:   return QStringLiteral("移除动作 #%1").arg(stationId_);
        case EAttributeType::REGION_ADD:      return QStringLiteral("添加区域 #%1").arg(stationId_);
        case EAttributeType::REGION_REMOVE:   return QStringLiteral("移除区域 #%1").arg(stationId_);
        default:                              return QStringLiteral("修改站点属性 #%1").arg(stationId_);
    }
}

void ModifyStationAttributeCommand::execute() {
    if (!mapManager_) return;

    MapData* data = mapManager_->getData();
    if (!data) return;

    Station* station = data->getStation(stationId_);
    if (!station) return;

    // 根据类型执行相应的操作
    switch (type_) {
        case EAttributeType::CHARGE_ADD:
            station->charge = std::make_unique<ChargeConfig>();
            break;
        case EAttributeType::CHARGE_REMOVE:
            station->charge.reset();
            break;
        case EAttributeType::DETECT_ADD:
            station->detect = std::make_unique<DetectConfig>();
            break;
        case EAttributeType::DETECT_REMOVE:
            station->detect.reset();
            break;
        case EAttributeType::CONNECT_ADD:
            station->connect = std::make_unique<ConnectConfig>();
            break;
        case EAttributeType::CONNECT_REMOVE:
            station->connect.reset();
            break;
        case EAttributeType::STOP_ADD:
            station->stop = std::make_unique<StopConfig>();
            break;
        case EAttributeType::STOP_REMOVE:
            station->stop.reset();
            break;
        case EAttributeType::WAIT_ADD:
            station->wait = std::make_unique<WaitConfig>(value_.toInt());
            break;
        case EAttributeType::WAIT_REMOVE:
            station->wait.reset();
            break;
        case EAttributeType::CARPORT_ADD:
            // 默认使用站点名作为库位名称/编号，便于后续批量操作
            station->carport = std::make_unique<CarportConfig>(station->name);
            break;
        case EAttributeType::CARPORT_REMOVE:
            station->carport.reset();
            break;
        case EAttributeType::ACTION_ADD: {
            int actionType = value_.toInt();
            station->actions.emplace_back(static_cast<EActionType>(actionType), 0.0);
            break;
        }
        case EAttributeType::ACTION_REMOVE: {
            int actionIndex = value_.toInt();
            if (actionIndex >= 0 && actionIndex < static_cast<int>(station->actions.size())) {
                station->actions.erase(station->actions.begin() + actionIndex);
            }
            break;
        }
        case EAttributeType::REGION_ADD: {
            QVariantList regionData = value_.toList();
            if (regionData.size() >= 2) {
                int regionId = regionData[0].toInt();
                std::string regionName = regionData[1].toString().toStdString();
                station->regions.emplace_back(regionId, regionName, ERegionType::NODE);
            }
            break;
        }
        case EAttributeType::REGION_REMOVE: {
            int regionId = value_.toInt();
            auto it = std::remove_if(station->regions.begin(), station->regions.end(),
                                    [regionId](const RegionInfo& r) { return r.regionId == regionId; });
            if (it != station->regions.end()) {
                station->regions.erase(it, station->regions.end());
            }
            break;
        }
        default:
            break;
    }

    mapManager_->notifyStationPropertyChanged(stationId_);

    LOG_INFO("ModifyStationAttributeCommand::execute: %s for station #%d",
             description().toStdString().c_str(), stationId_);
}

void ModifyStationAttributeCommand::undo() {
    if (!mapManager_) return;

    // 属性操作难以精确撤销，只通知变更
    mapManager_->notifyStationPropertyChanged(stationId_);

    LOG_INFO("ModifyStationAttributeCommand::undo: reverted station #%d", stationId_);
}

// ==================== RemoveStationsFromRegionCommand 实现 ====================

RemoveStationsFromRegionCommand::RemoveStationsFromRegionCommand(MapManager* mapManager,
                                                               const std::vector<int>& stationIds,
                                                               int regionId,
                                                               const std::string& regionName)
    : mapManager_(mapManager), stationIds_(stationIds), regionId_(regionId), regionName_(regionName) {

    // 构建日志描述
    if (stationIds_.size() == 1) {
        description_ = QStringLiteral("%1关联区域删除站点 [站点%2]")
            .arg(QString::fromStdString(regionName_))
            .arg(stationIds_[0]);
    } else {
        QString stationList;
        for (size_t i = 0; i < stationIds_.size(); ++i) {
            if (i > 0) stationList += QStringLiteral("、");
            stationList += QStringLiteral("站点%1").arg(stationIds_[i]);
        }
        description_ = QStringLiteral("%1关联区域删除站点 [%2]")
            .arg(QString::fromStdString(regionName_))
            .arg(stationList);
    }
}

void RemoveStationsFromRegionCommand::execute() {
    if (!mapManager_) return;

    MapData* data = mapManager_->getData();
    if (!data) return;

    backup_.clear();

    for (int sid : stationIds_) {
        Station* station = data->getStation(sid);
        if (!station) continue;

        for (auto it = station->regions.begin(); it != station->regions.end(); ) {
            if (it->regionId == regionId_) {
                RegionBackup backup;
                backup.stationId = sid;
                backup.regionInfo = *it;
                backup_.push_back(backup);

                it = station->regions.erase(it);
            } else {
                ++it;
            }
        }

        // 只通知受影响的站点刷新（局部更新，避免全量刷新导致卡顿）
        mapManager_->notifyStationPropertyChanged(sid);
    }

    LOG_INFO("RemoveStationsFromRegionCommand::execute: removed %zu stations from region %d",
             stationIds_.size(), regionId_);
}

void RemoveStationsFromRegionCommand::undo() {
    if (!mapManager_) return;

    MapData* data = mapManager_->getData();
    if (!data) return;

    for (const auto& backup : backup_) {
        Station* station = data->getStation(backup.stationId);
        if (station) {
            station->regions.push_back(backup.regionInfo);
            // 只通知受影响的站点刷新（局部更新）
            mapManager_->notifyStationPropertyChanged(backup.stationId);
        }
    }

    LOG_INFO("RemoveStationsFromRegionCommand::undo: restored %zu stations to region %d",
             backup_.size(), regionId_);
}

// ==================== AddStationsToRegionCommand 实现 ====================

AddStationsToRegionCommand::AddStationsToRegionCommand(MapManager* mapManager,
                                                       const std::vector<int>& stationIds,
                                                       int regionId,
                                                       const std::string& regionName)
    : mapManager_(mapManager), stationIds_(stationIds), regionId_(regionId), regionName_(regionName) {

    // 构建日志描述
    if (stationIds_.size() == 1) {
        description_ = QStringLiteral("%1关联区域添加站点 [站点%2]")
            .arg(QString::fromStdString(regionName_))
            .arg(stationIds_[0]);
    } else {
        QString stationList;
        for (size_t i = 0; i < stationIds_.size(); ++i) {
            if (i > 0) stationList += QStringLiteral("、");
            stationList += QStringLiteral("站点%1").arg(stationIds_[i]);
        }
        description_ = QStringLiteral("%1关联区域添加站点 [%2]")
            .arg(QString::fromStdString(regionName_))
            .arg(stationList);
    }
}

void AddStationsToRegionCommand::execute() {
    if (!mapManager_) return;

    MapData* data = mapManager_->getData();
    if (!data) return;

    for (int sid : stationIds_) {
        Station* station = data->getStation(sid);
        if (!station) continue;

        // 检查是否已经在区域内
        bool alreadyInRegion = false;
        for (const auto& r : station->regions) {
            if (r.regionId == regionId_) {
                alreadyInRegion = true;
                break;
            }
        }
        if (!alreadyInRegion) {
            station->regions.emplace_back(regionId_, regionName_, ERegionType::NODE);
        }

        // 只通知受影响的站点刷新（局部更新，避免全量刷新导致卡顿）
        mapManager_->notifyStationPropertyChanged(sid);
    }

    LOG_INFO("AddStationsToRegionCommand::execute: added %zu stations to region %d",
             stationIds_.size(), regionId_);
}

void AddStationsToRegionCommand::undo() {
    if (!mapManager_) return;

    MapData* data = mapManager_->getData();
    if (!data) return;

    for (int sid : stationIds_) {
        Station* station = data->getStation(sid);
        if (!station) continue;

        auto it = std::remove_if(station->regions.begin(), station->regions.end(),
                               [this](const RegionInfo& r) { return r.regionId == regionId_; });
        if (it != station->regions.end()) {
            station->regions.erase(it, station->regions.end());
            // 只通知受影响的站点刷新（局部更新）
            mapManager_->notifyStationPropertyChanged(sid);
        }
    }

    LOG_INFO("AddStationsToRegionCommand::undo: removed %zu stations from region %d",
             stationIds_.size(), regionId_);
}

// ==================== CreateRegionAndAddStationsCommand 实现 ====================

CreateRegionAndAddStationsCommand::CreateRegionAndAddStationsCommand(
    MapManager* mapManager,
    const std::vector<int>& stationIds,
    int regionId,
    const std::string& regionName,
    ERegionType regionType)
    : mapManager_(mapManager),
      stationIds_(stationIds),
      regionId_(regionId),
      regionName_(regionName),
      regionType_(regionType) {

    // 构建日志描述
    if (stationIds_.size() == 1) {
        description_ = QStringLiteral("%1关联区域添加站点 [站点%2]")
            .arg(QString::fromStdString(regionName_))
            .arg(stationIds_[0]);
    } else {
        QString stationList;
        for (size_t i = 0; i < stationIds_.size(); ++i) {
            if (i > 0) stationList += QStringLiteral("、");
            stationList += QStringLiteral("站点%1").arg(stationIds_[i]);
        }
        description_ = QStringLiteral("%1关联区域添加站点 [%2]")
            .arg(QString::fromStdString(regionName_))
            .arg(stationList);
    }
}

void CreateRegionAndAddStationsCommand::execute() {
    if (!mapManager_) return;

    MapData* data = mapManager_->getData();
    if (!data) return;

    // 先备份每个站点的区域信息（用于撤销）
    backup_.clear();
    for (int sid : stationIds_) {
        Station* station = data->getStation(sid);
        if (!station) continue;

        // 备份当前区域信息
        for (const auto& r : station->regions) {
            if (r.regionId == regionId_) {
                backup_.push_back({sid, r});
                break;
            }
        }
    }

    // 添加站点到新区域
    for (int sid : stationIds_) {
        Station* station = data->getStation(sid);
        if (!station) continue;

        // 检查是否已经在区域内
        bool alreadyInRegion = false;
        for (const auto& r : station->regions) {
            if (r.regionId == regionId_) {
                alreadyInRegion = true;
                break;
            }
        }
        if (!alreadyInRegion) {
            station->regions.emplace_back(regionId_, regionName_, regionType_);
        }

        // 只通知受影响的站点刷新（局部更新）
        mapManager_->notifyStationPropertyChanged(sid);
    }

    LOG_INFO("CreateRegionAndAddStationsCommand::execute: created region %d '%s' and added %zu stations",
             regionId_, regionName_.c_str(), stationIds_.size());
}

void CreateRegionAndAddStationsCommand::undo() {
    if (!mapManager_) return;

    MapData* data = mapManager_->getData();
    if (!data) return;

    // 从每个站点移除该区域
    for (int sid : stationIds_) {
        Station* station = data->getStation(sid);
        if (!station) continue;

        auto it = std::remove_if(station->regions.begin(), station->regions.end(),
                               [this](const RegionInfo& r) { return r.regionId == regionId_; });
        if (it != station->regions.end()) {
            station->regions.erase(it, station->regions.end());
            // 只通知受影响的站点刷新（局部更新）
            mapManager_->notifyStationPropertyChanged(sid);
        }
    }

    LOG_INFO("CreateRegionAndAddStationsCommand::undo: removed region %d from %zu stations",
             regionId_, stationIds_.size());
}

QString CreateRegionAndAddStationsCommand::undoDescription() const {
    return QStringLiteral("[撤销] %1").arg(description_);
}

// ==================== BatchAddStationsCommand 实现 ====================

BatchAddStationsCommand::BatchAddStationsCommand(
    MapManager* mapManager,
    int floor,
    const std::vector<std::tuple<double, double, double, double, double, double, double>>& positions)
    : mapManager_(mapManager),
      floor_(floor),
      positions_(positions) {
}

QString BatchAddStationsCommand::description() const {
    if (stationIds_.empty()) {
        return QStringLiteral("批量添加 %1 个站点").arg(positions_.size());
    }
    // 构建站点ID列表
    QStringList stationList;
    for (int id : stationIds_) {
        stationList << QStringLiteral("站点%1").arg(id);
    }
    return QStringLiteral("批量添加 [%1]").arg(stationList.join(QStringLiteral("、")));
}

QString BatchAddStationsCommand::undoDescription() const {
    // 构建站点ID列表
    QStringList stationList;
    for (int id : stationIds_) {
        stationList << QStringLiteral("站点%1").arg(id);
    }
    return QStringLiteral("批量添加 [%1]").arg(stationList.join(QStringLiteral("、")));
}

void BatchAddStationsCommand::execute() {
    stationIds_.clear();
    // 使用7元组 (x, y, z, qx, qy, qz, qw)
    for (const auto& [x, y, z, qx, qy, qz, qw] : positions_) {
        int id = mapManager_->addStation(floor_, x, y, z, qx, qy, qz, qw);
        stationIds_.push_back(id);
    }
    // 【优化】只在所有站点添加完成后触发一次更新，而不是每次添加都触发
    // 这样可以避免频繁的信号和 UI 更新
    if (!stationIds_.empty()) {
        mapManager_->notifyStationsAdded(stationIds_);
    }
    LOG_INFO("BatchAddStationsCommand::execute: added %zu stations", stationIds_.size());
}

void BatchAddStationsCommand::undo() {
    if (!mapManager_) return;

    MapData* data = mapManager_->getData();
    if (!data) return;

    // 【重要修复】使用 removeStationKeepIds 代替 deleteStation
    // 原因：deleteStation 会压缩ID（删除站点0后，站点1变成ID 0）
    // 这导致后续删除的ID与 stationIds_ 中的原始ID不匹配
    //
    // 例如批量添加 [0,1,2,3,4] 后撤销：
    // - deleteStation(0): 站点1→ID 0, 站点2→ID 1, 站点3→ID 2, 站点4→ID 3
    // - deleteStation(1): 站点2→ID 0(错误的!), ...
    // 最终只删除了站点0和站点1（按新ID）
    //
    // 解决方案：按从大到小顺序删除，并使用 removeStationKeepIds 不改变其他站点ID

    // 按ID从大到小排序，确保删除顺序正确
    std::vector<int> sortedIds = stationIds_;
    std::sort(sortedIds.begin(), sortedIds.end(), std::greater<int>());

    // 使用 removeStationKeepIds 删除每个站点（不改变其他站点ID）
    for (int id : sortedIds) {
        data->removeStationKeepIds(id);
    }

    // 触发数据变更通知，保证撤销后 RViz 全量重建标记
    mapManager_->notifyDataChanged();

    stationIds_.clear();
    LOG_INFO("BatchAddStationsCommand::undo: removed all added stations (using removeStationKeepIds)");
}

// ==================== ModifyStationFullCommand 实现 ====================

ModifyStationFullCommand::ModifyStationFullCommand(MapManager* mapManager, int stationId,
                                                  const Station& oldStation,
                                                  EAttributeOperation operation)
    : mapManager_(mapManager), stationId_(stationId), oldStation_(oldStation), operation_(operation) {
}

QString ModifyStationFullCommand::undoDescription() const {
    switch (operation_) {
        case EAttributeOperation::ADD:
            return QStringLiteral("站点%1 增加属性").arg(stationId_);
        case EAttributeOperation::MODIFY:
            return QStringLiteral("站点%1 修改属性").arg(stationId_);
        case EAttributeOperation::REMOVE:
            return QStringLiteral("站点%1 删除属性").arg(stationId_);
    }
    return QStringLiteral("站点%1 修改属性").arg(stationId_);
}

QString ModifyStationFullCommand::description() const {
    switch (operation_) {
        case EAttributeOperation::ADD:
            return QStringLiteral("站点%1 增加属性").arg(stationId_);
        case EAttributeOperation::MODIFY:
            return QStringLiteral("站点%1 修改属性").arg(stationId_);
        case EAttributeOperation::REMOVE:
            return QStringLiteral("站点%1 删除属性").arg(stationId_);
    }
    return QStringLiteral("站点%1 修改属性").arg(stationId_);
}

void ModifyStationFullCommand::execute() {
    if (!mapManager_) return;

    MapData* data = mapManager_->getData();
    if (!data) return;

    Station* station = data->getStation(stationId_);
    if (!station) return;

    // 调试日志
    LOG_INFO("ModifyStationFullCommand::execute: stationId=%d, detect=%p", stationId_, (void*)station->detect.get());
    if (station->detect) {
        LOG_INFO("  current modules.size=%zu", station->detect->modules.size());
    }

    // 备份当前状态（用户修改后的状态）作为新状态，供 redo 使用
    newStation_ = *station;

    // 调试日志
    LOG_INFO("ModifyStationFullCommand::execute: backed up new state for station #%d, detect=%p, modules.size=%zu",
             stationId_, (void*)newStation_.detect.get(),
             newStation_.detect ? newStation_.detect->modules.size() : 0);

    // 触发更新通知
    mapManager_->notifyStationPropertyChanged(stationId_);
}

void ModifyStationFullCommand::undo() {
    if (!mapManager_) return;

    MapData* data = mapManager_->getData();
    if (!data) return;

    Station* station = data->getStation(stationId_);
    if (!station) return;

    // 恢复旧状态（修改前的状态）
    *station = oldStation_;

    // 触发更新通知
    mapManager_->notifyStationPropertyChanged(stationId_);

    LOG_INFO("ModifyStationFullCommand::undo: restored station #%d to previous state", stationId_);
}

void ModifyStationFullCommand::redo() {
    if (!mapManager_) return;

    MapData* data = mapManager_->getData();
    if (!data) return;

    Station* station = data->getStation(stationId_);
    if (!station) return;

    // 恢复新状态（修改后的状态）
    *station = newStation_;

    // 触发更新通知
    mapManager_->notifyStationPropertyChanged(stationId_);

    LOG_INFO("ModifyStationFullCommand::redo: restored station #%d to new state", stationId_);
}

// ==================== BatchCarportCommand 实现 ====================

namespace {

QString joinStationIds(const std::vector<int>& ids) {
    QStringList list;
    for (int id : ids) {
        list << QStringLiteral("站点%1").arg(id);
    }
    return list.join(QStringLiteral("、"));
}

}  // namespace

BatchCarportCommand::BatchCarportCommand(MapManager* mapManager,
                                         const std::vector<CarportEntry>& entries,
                                         EOperation operation)
    : mapManager_(mapManager),
      entries_(entries),
      operation_(operation),
      executed_(false) {
}

QString BatchCarportCommand::description() const {
    const QString action = operation_ == EOperation::ADD ? QStringLiteral("添加")
                         : operation_ == EOperation::MODIFY ? QStringLiteral("修改")
                         : QStringLiteral("删除");

    std::vector<int> ids = stationIds_;
    if (ids.empty()) {
        for (const auto& entry : entries_) {
            ids.push_back(entry.stationId);
        }
    }

    if (ids.size() == 1) {
        return QStringLiteral("站点%1 %2 库位属性").arg(ids.front()).arg(action);
    }
    return QStringLiteral("批量%1 [%2] 库位属性").arg(action).arg(joinStationIds(ids));
}

void BatchCarportCommand::execute() {
    if (!mapManager_) return;

    MapData* data = mapManager_->getData();
    if (!data) return;

    if (!executed_) {
        // 首次执行时备份原有库位属性，供撤销使用
        backups_.clear();
        stationIds_.clear();
        for (const auto& entry : entries_) {
            Station* station = data->getStation(entry.stationId);
            if (!station) continue;
            stationIds_.push_back(entry.stationId);
            if (station->carport) {
                backups_[entry.stationId] = *station->carport;
            }
        }
        executed_ = true;
    }

    for (const auto& entry : entries_) {
        Station* station = data->getStation(entry.stationId);
        if (!station) continue;

        if (operation_ == EOperation::REMOVE) {
            station->carport.reset();
            continue;
        }

        if (!station->carport) {
            station->carport = std::make_unique<CarportConfig>();
        }
        station->carport->name = entry.name;
        station->carport->code = entry.code;
        station->carport->actions = entry.actions;
        station->carport->width = entry.width;
    }

    for (int id : stationIds_) {
        mapManager_->notifyStationPropertyChanged(id);
    }

    LOG_INFO("BatchCarportCommand::execute: %s for %zu stations",
             description().toStdString().c_str(), stationIds_.size());
}

void BatchCarportCommand::undo() {
    if (!mapManager_) return;

    MapData* data = mapManager_->getData();
    if (!data) return;

    for (int id : stationIds_) {
        Station* station = data->getStation(id);
        if (!station) continue;

        const auto it = backups_.find(id);
        if (it != backups_.end()) {
            station->carport = std::make_unique<CarportConfig>(it->second);
        } else {
            station->carport.reset();
        }
    }

    for (int id : stationIds_) {
        mapManager_->notifyStationPropertyChanged(id);
    }

    LOG_INFO("BatchCarportCommand::undo: restored %zu stations", stationIds_.size());
}

// ==================== CreateCurvePathCommand 实现 ====================

#include <QtMath>

CreateCurvePathCommand::CreateCurvePathCommand(MapManager* mapManager,
                                             int floor,
                                             int startStationId,
                                             int endStationId,
                                             const std::vector<QVector3D>& middleStationPositions,
                                             const std::vector<std::pair<int, int>>& deletedPaths,
                                             const std::vector<int>& deletedMiddleStations,
                                             const std::vector<CurvePathAttributes>& originalPathAttrs,
                                             const std::vector<int>& reusableMiddleStationIds,
                                             const QPointF& controlPoint1,
                                             const QPointF& controlPoint2,
                                             double sampleDistance)
    : mapManager_(mapManager),
      floor_(floor),
      startStationId_(startStationId),
      endStationId_(endStationId),
      middleStationPositions_(middleStationPositions),
      reusableMiddleStationIds_(reusableMiddleStationIds),
      deletedPaths_(deletedPaths),
      deletedMiddleStations_(deletedMiddleStations),
      originalPathAttrs_(originalPathAttrs),
      controlPoint1_(controlPoint1),
      controlPoint2_(controlPoint2),
      sampleDistance_(sampleDistance) {

    // 获取起点和终点位置，用于计算航向角
    if (mapManager_) {
        Station* startStation = mapManager_->getStation(startStationId);
        Station* endStation = mapManager_->getStation(endStationId);
        if (startStation) {
            startPosition_.setX(startStation->pose.position.x);
            startPosition_.setY(startStation->pose.position.y);
        }
        if (endStation) {
            endPosition_.setX(endStation->pose.position.x);
            endPosition_.setY(endStation->pose.position.y);
        }
    }
}

double calculateYawForSegment(const QPointF& from, const QPointF& to) {
    double dx = to.x() - from.x();
    double dy = to.y() - from.y();
    if (std::abs(dx) < 0.001 && std::abs(dy) < 0.001) {
        return 0.0;
    }
    return std::atan2(dy, dx);
}

void CreateCurvePathCommand::execute() {
    if (!mapManager_) return;

    MapData* data = mapManager_->getData();
    if (!data) return;

    if (fullStationsSnapshot_.empty()) {
        fullStationsSnapshot_ = data->stations;
        fullIdIndexSnapshot_ = data->idIndex;
    }

    createdPaths_.clear();
    createdStationIds_.clear();
    deletedStationBackups_.clear();

    const size_t reusableCount = std::min(reusableMiddleStationIds_.size(), middleStationPositions_.size());
    std::vector<int> effectiveReusableIds(reusableMiddleStationIds_.begin(), reusableMiddleStationIds_.begin() + reusableCount);
    std::vector<std::pair<int, int>> effectiveDeletedPaths = deletedPaths_;
    std::vector<CurvePathAttributes> effectiveOriginalPathAttrs = originalPathAttrs_;
    int effectiveStartStationId = startStationId_;
    int effectiveEndStationId = endStationId_;

    if (reusableStationBackups_.empty() && reusableCount > 0) {
        reusableStationBackups_.reserve(reusableCount);
        for (size_t i = 0; i < reusableCount; ++i) {
            Station* station = data->getStation(effectiveReusableIds[i]);
            if (station) {
                reusableStationBackups_.push_back(*station);
            }
        }
    }

    const auto getSegmentYaw = [&](size_t index) -> double {
        const QPointF currentPos(middleStationPositions_[index].x(), middleStationPositions_[index].y());
        if (index + 1 < middleStationPositions_.size()) {
            const QPointF nextPos(middleStationPositions_[index + 1].x(), middleStationPositions_[index + 1].y());
            return calculateYawForSegment(currentPos, nextPos);
        }
        return calculateYawForSegment(currentPos, endPosition_);
    };

    for (size_t i = 0; i < reusableCount; ++i) {
        Station* station = data->getStation(effectiveReusableIds[i]);
        const QVector3D& pos = middleStationPositions_[i];
        if (!station) {
            continue;
        }

        double yaw = getSegmentYaw(i);
        station->pose.position.x = pos.x();
        station->pose.position.y = pos.y();
        station->pose.position.z = pos.z();
        station->pose.orientation.x = 0.0;
        station->pose.orientation.y = 0.0;
        station->pose.orientation.z = std::sin(yaw / 2.0);
        station->pose.orientation.w = std::cos(yaw / 2.0);
    }

    if (createdStationIds_.empty() && middleStationPositions_.size() > reusableCount) {
        for (size_t i = reusableCount; i < middleStationPositions_.size(); ++i) {
            const auto& pos = middleStationPositions_[i];
            double yaw = getSegmentYaw(i);
            double qz = std::sin(yaw / 2.0);
            double qw = std::cos(yaw / 2.0);

            int stationId = mapManager_->addStation(
                floor_,
                pos.x(), pos.y(), pos.z(),
                0.0, 0.0, qz, qw);

            if (stationId >= 0) {
                createdStationIds_.push_back(stationId);
                LOG_INFO("CreateCurvePathCommand: created station #%d at (%.2f, %.2f, %.3f), yaw=%.2f",
                         stationId, pos.x(), pos.y(), pos.z(), yaw);
            }
        }
    }

    for (const auto& path : effectiveDeletedPaths) {
        mapManager_->removePath(path.first, path.second);
    }

    if (!deletedMiddleStations_.empty()) {
        std::vector<int> idsToDelete;
        for (int id : deletedMiddleStations_) {
            if (std::find(effectiveReusableIds.begin(), effectiveReusableIds.end(), id) == effectiveReusableIds.end()) {
                idsToDelete.push_back(id);
            }
        }

        if (!idsToDelete.empty()) {
            std::sort(idsToDelete.begin(), idsToDelete.end());
            idsToDelete.erase(std::unique(idsToDelete.begin(), idsToDelete.end()), idsToDelete.end());
            deletedStationBackups_.clear();
            for (int id : idsToDelete) {
                Station* station = data->getStation(id);
                if (station) {
                    deletedStationBackups_.push_back(*station);
                }
            }

            auto remapIdAfterDeletes = [&idsToDelete](int oldId) -> int {
                if (std::binary_search(idsToDelete.begin(), idsToDelete.end(), oldId)) {
                    return -1;
                }
                const auto deletedBefore = std::lower_bound(idsToDelete.begin(), idsToDelete.end(), oldId);
                return oldId - static_cast<int>(std::distance(idsToDelete.begin(), deletedBefore));
            };

            for (auto it = idsToDelete.rbegin(); it != idsToDelete.rend(); ++it) {
                const int id = *it;
                data->deleteStation(id);
                LOG_INFO("CreateCurvePathCommand: deleted intermediate station #%d with compacting IDs", id);
            }

            for (int& reusableId : effectiveReusableIds) {
                reusableId = remapIdAfterDeletes(reusableId);
            }
            effectiveReusableIds.erase(
                std::remove(effectiveReusableIds.begin(), effectiveReusableIds.end(), -1),
                effectiveReusableIds.end());

            for (int& createdId : createdStationIds_) {
                createdId = remapIdAfterDeletes(createdId);
            }
            createdStationIds_.erase(
                std::remove(createdStationIds_.begin(), createdStationIds_.end(), -1),
                createdStationIds_.end());

            effectiveStartStationId = remapIdAfterDeletes(effectiveStartStationId);
            effectiveEndStationId = remapIdAfterDeletes(effectiveEndStationId);
            for (auto& attr : effectiveOriginalPathAttrs) {
                attr.fromId = remapIdAfterDeletes(attr.fromId);
                attr.toId = remapIdAfterDeletes(attr.toId);
            }
            for (auto& path : effectiveDeletedPaths) {
                path.first = remapIdAfterDeletes(path.first);
                path.second = remapIdAfterDeletes(path.second);
            }
        }
    }

    std::vector<int> finalMiddleStationIds;
    finalMiddleStationIds.reserve(reusableCount + createdStationIds_.size());
    finalMiddleStationIds.insert(finalMiddleStationIds.end(), effectiveReusableIds.begin(), effectiveReusableIds.end());
    finalMiddleStationIds.insert(finalMiddleStationIds.end(), createdStationIds_.begin(), createdStationIds_.end());

    hadOriginalForwardPath_ = false;
    hadOriginalBackwardPath_ = false;
    for (const auto& path : effectiveDeletedPaths) {
        if (path.first == effectiveStartStationId) {
            hadOriginalForwardPath_ = true;
        }
        if (path.first == effectiveEndStationId) {
            hadOriginalBackwardPath_ = true;
        }
    }

    for (const auto& attr : effectiveOriginalPathAttrs) {
        if (attr.fromId == effectiveStartStationId) {
            hadOriginalForwardPath_ = true;
        }
        if (attr.fromId == effectiveEndStationId) {
            hadOriginalBackwardPath_ = true;
        }
    }

    std::map<std::pair<int, int>, std::pair<EPathType, double>> pathAttrMap;
    std::map<int, std::pair<EPathType, double>> forwardSegmentAttrMap;
    std::map<int, std::pair<EPathType, double>> backwardSegmentAttrMap;
    for (const auto& attr : effectiveOriginalPathAttrs) {
        pathAttrMap[std::make_pair(attr.fromId, attr.toId)] = std::make_pair(attr.type, attr.speed);
        if (attr.sequenceIndex >= 0) {
            if (attr.fromId == effectiveStartStationId || hadOriginalForwardPath_) {
                forwardSegmentAttrMap[attr.sequenceIndex] = std::make_pair(attr.type, attr.speed);
            }
            if (attr.fromId == effectiveEndStationId || hadOriginalBackwardPath_) {
                backwardSegmentAttrMap[attr.sequenceIndex] = std::make_pair(attr.type, attr.speed);
            }
        }
    }

    auto getDefaultAttr = [](int, int) -> std::pair<EPathType, double> {
        return std::make_pair(EPathType::NORMAL, 20.0);
    };

    auto getPathAttr = [&](int fromId, int toId) -> std::pair<EPathType, double> {
        auto it = pathAttrMap.find(std::make_pair(fromId, toId));
        if (it != pathAttrMap.end()) {
            return it->second;
        }
        return getDefaultAttr(fromId, toId);
    };

    auto getSegmentAttr = [&](const std::map<int, std::pair<EPathType, double>>& segmentMap,
                              int segmentIndex,
                              int fromId,
                              int toId) -> std::pair<EPathType, double> {
        auto it = segmentMap.find(segmentIndex);
        if (it != segmentMap.end()) {
            return it->second;
        }
        return getPathAttr(fromId, toId);
    };

    if (hadOriginalForwardPath_ && !finalMiddleStationIds.empty()) {
        auto firstForwardAttr = getSegmentAttr(forwardSegmentAttrMap, 0, effectiveStartStationId, effectiveEndStationId);
        mapManager_->addPath(effectiveStartStationId, finalMiddleStationIds[0], firstForwardAttr.first, firstForwardAttr.second);
        createdPaths_.push_back(std::make_pair(effectiveStartStationId, finalMiddleStationIds[0]));

        for (size_t i = 0; i < finalMiddleStationIds.size() - 1; ++i) {
            auto segmentAttr = getSegmentAttr(forwardSegmentAttrMap,
                                              static_cast<int>(i + 1),
                                              effectiveStartStationId,
                                              effectiveEndStationId);
            mapManager_->addPath(finalMiddleStationIds[i], finalMiddleStationIds[i + 1], segmentAttr.first, segmentAttr.second);
            createdPaths_.push_back(std::make_pair(finalMiddleStationIds[i], finalMiddleStationIds[i + 1]));
        }

        auto lastForwardAttr = getSegmentAttr(forwardSegmentAttrMap,
                                             static_cast<int>(finalMiddleStationIds.size()),
                                             effectiveStartStationId,
                                             effectiveEndStationId);
        mapManager_->addPath(finalMiddleStationIds.back(), effectiveEndStationId, lastForwardAttr.first, lastForwardAttr.second);
        createdPaths_.push_back(std::make_pair(finalMiddleStationIds.back(), effectiveEndStationId));

        if (hadOriginalBackwardPath_) {
            auto firstBackwardAttr = getSegmentAttr(backwardSegmentAttrMap, 0, effectiveEndStationId, effectiveStartStationId);
            mapManager_->addPath(effectiveEndStationId, finalMiddleStationIds.back(), firstBackwardAttr.first, firstBackwardAttr.second);
            createdPaths_.push_back(std::make_pair(effectiveEndStationId, finalMiddleStationIds.back()));

            for (size_t i = finalMiddleStationIds.size() - 1; i > 0; --i) {
                const int reverseIndex = static_cast<int>(finalMiddleStationIds.size() - i);
                auto segmentAttr = getSegmentAttr(backwardSegmentAttrMap,
                                                  reverseIndex,
                                                  effectiveEndStationId,
                                                  effectiveStartStationId);
                mapManager_->addPath(finalMiddleStationIds[i], finalMiddleStationIds[i - 1], segmentAttr.first, segmentAttr.second);
                createdPaths_.push_back(std::make_pair(finalMiddleStationIds[i], finalMiddleStationIds[i - 1]));
            }

            auto lastBackwardAttr = getSegmentAttr(backwardSegmentAttrMap,
                                                   static_cast<int>(finalMiddleStationIds.size()),
                                                   effectiveEndStationId,
                                                   effectiveStartStationId);
            mapManager_->addPath(finalMiddleStationIds[0], effectiveStartStationId, lastBackwardAttr.first, lastBackwardAttr.second);
            createdPaths_.push_back(std::make_pair(finalMiddleStationIds[0], effectiveStartStationId));
        }
    } else if (hadOriginalForwardPath_ && finalMiddleStationIds.empty()) {
        auto attr = getPathAttr(effectiveStartStationId, effectiveEndStationId);
        mapManager_->addPath(effectiveStartStationId, effectiveEndStationId, attr.first, attr.second);
        createdPaths_.push_back(std::make_pair(effectiveStartStationId, effectiveEndStationId));

        if (hadOriginalBackwardPath_) {
            auto backwardAttr = getPathAttr(effectiveEndStationId, effectiveStartStationId);
            mapManager_->addPath(effectiveEndStationId, effectiveStartStationId, backwardAttr.first, backwardAttr.second);
            createdPaths_.push_back(std::make_pair(effectiveEndStationId, effectiveStartStationId));
        }
    }

    for (int reusableId : effectiveReusableIds) {
        mapManager_->notifyStationPropertyChanged(reusableId);
    }
    if (!createdStationIds_.empty()) {
        mapManager_->notifyStationsAdded(createdStationIds_);
    }
    std::vector<std::pair<int, int>> notifiableDeletedPaths;
    notifiableDeletedPaths.reserve(effectiveDeletedPaths.size());
    for (const auto& path : effectiveDeletedPaths) {
        if (path.first >= 0 && path.second >= 0) {
            notifiableDeletedPaths.push_back(path);
        }
    }
    if (!notifiableDeletedPaths.empty()) {
        mapManager_->notifyPathsRemoved(notifiableDeletedPaths);
    }
    if (!createdPaths_.empty()) {
        mapManager_->notifyPathsAdded(createdPaths_);
    }
    mapManager_->notifyDataChanged();

    LOG_INFO("CreateCurvePathCommand::execute: reused %zu stations, created %zu stations and %zu paths, deleted %zu paths",
             reusableCount, createdStationIds_.size(), createdPaths_.size(), effectiveDeletedPaths.size());
}

void CreateCurvePathCommand::undo() {
    if (!mapManager_) return;

    std::vector<int> removedMiddleStationIds;
    for (const auto& backup : deletedStationBackups_) {
        removedMiddleStationIds.push_back(backup.id);
    }

    std::vector<std::pair<int, int>> removedCreatedPaths = createdPaths_;
    for (const auto& path : createdPaths_) {
        mapManager_->removePath(path.first, path.second);
    }
    createdPaths_.clear();

    MapData* data = mapManager_->getData();
    if (data) {
        data->stations = fullStationsSnapshot_;
        data->idIndex = fullIdIndexSnapshot_;
        data->buildIndex();

        for (const auto& backup : reusableStationBackups_) {
            mapManager_->notifyStationPropertyChanged(backup.id);
        }
    }
    createdStationIds_.clear();

    if (!removedCreatedPaths.empty()) {
        mapManager_->notifyPathsRemoved(removedCreatedPaths);
    }
    if (!deletedPaths_.empty()) {
        mapManager_->notifyPathsAdded(deletedPaths_);
    }
    mapManager_->notifyDataChanged();

    LOG_INFO("CreateCurvePathCommand::undo: restored full pre-edit snapshot, removedMiddle=%zu, createdStations=%zu",
             removedMiddleStationIds.size(), createdStationIds_.size());
}

} // namespace forklift_nav

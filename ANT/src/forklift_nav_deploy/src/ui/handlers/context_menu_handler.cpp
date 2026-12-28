/**
 * @file context_menu_handler.cpp
 * @brief 右键上下文菜单功能处理器实现
 */

#include "forklift_nav_deploy/ui/handlers/context_menu_handler.h"
#include "forklift_nav_deploy/manager/map_manager.h"
#include "forklift_nav_deploy/ui/dialogs/station_dialogs.h"
#include "forklift_nav_deploy/ui/handlers/box_selection_handler.h"
#include "forklift_nav_deploy/ui/handlers/virtual_path_handler.h"
#include "forklift_nav_deploy/ui/dialog_presenter.h"
#include "forklift_nav_deploy/utils/logger.h"
#include "forklift_nav_deploy/utils/path_utils.h"
#include <ros/ros.h>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QComboBox>
#include <QPushButton>
#include <QMessageBox>
#include <QTableWidget>
#include <QHeaderView>
#include <QFileDialog>
#include <QSettings>
#include <QDir>
#include <QGroupBox>

namespace forklift_nav {

const QString ContextMenuHandler::SETTINGS_FILE_NAME = QStringLiteral("virtual_path_settings.ini");

ContextMenuHandler::ContextMenuHandler(IContextMenuCallback* callback, QWidget* dialogParent,
                                       QObject* parent)
    : QObject(parent)
    , callback_(callback)
    , dialogParent_(dialogParent)
    , mapManager_(nullptr)
    , stationDialogs_(nullptr)
    , boxSelectionHandler_(nullptr)
    , virtualPathHandler_(nullptr)
    , currentStationId_(-1)
{
    // 加载保存的设置
    loadSettings();
}

ContextMenuHandler::~ContextMenuHandler() = default;

void ContextMenuHandler::loadSettings() {
    // 获取配置目录
    QString configDir;
    ros::NodeHandle nh("~");
    std::string rosConfigDir;
    if (!nh.getParam("map_dir", rosConfigDir)) {
        // 默认路径
        configDir = QDir::homePath() + QStringLiteral("/.forklift_nav");
    } else {
        configDir = expandHomePath(QString::fromStdString(rosConfigDir));
    }

    QDir dir(configDir);
    if (!dir.exists()) {
        dir.mkpath(configDir);
    }

    QString settingsPath = dir.filePath(SETTINGS_FILE_NAME);
    QSettings settings(settingsPath, QSettings::IniFormat);

    settings.beginGroup("VirtualPathSettings");
    settings_.defaultSpeed = settings.value("defaultSpeed", 1.8).toDouble();  // 默认 1.8 km/h
    settings_.defaultMoveStep = settings.value("defaultMoveStep", 0.02).toDouble();
    settings_.defaultRotateStep = settings.value("defaultRotateStep", 2.0).toDouble();
    settings.endGroup();

    LOG_INFO("ContextMenuHandler: Settings loaded - speed=%.2f, moveStep=%.3f, rotateStep=%.1f",
             settings_.defaultSpeed, settings_.defaultMoveStep, settings_.defaultRotateStep);
}

void ContextMenuHandler::saveSettings() const {
    // 获取配置目录
    QString configDir;
    ros::NodeHandle nh("~");
    std::string rosConfigDir;
    if (!nh.getParam("map_dir", rosConfigDir)) {
        configDir = QDir::homePath() + QStringLiteral("/.forklift_nav");
    } else {
        configDir = expandHomePath(QString::fromStdString(rosConfigDir));
    }

    QDir dir(configDir);
    if (!dir.exists()) {
        dir.mkpath(configDir);
    }

    QString settingsPath = dir.filePath(SETTINGS_FILE_NAME);
    QSettings settings(settingsPath, QSettings::IniFormat);

    settings.beginGroup("VirtualPathSettings");
    settings.setValue("defaultSpeed", settings_.defaultSpeed);
    settings.setValue("defaultMoveStep", settings_.defaultMoveStep);
    settings.setValue("defaultRotateStep", settings_.defaultRotateStep);
    settings.endGroup();

    LOG_INFO("ContextMenuHandler: Settings saved - speed=%.2f, moveStep=%.3f, rotateStep=%.1f",
             settings_.defaultSpeed, settings_.defaultMoveStep, settings_.defaultRotateStep);
}

void ContextMenuHandler::setSettings(const VirtualPathSettings& settings) {
    settings_ = settings;
    saveSettings();
    emit settingsChanged(settings_);
}

void ContextMenuHandler::setMapManager(MapManager* manager) {
    mapManager_ = manager;
}

void ContextMenuHandler::setStationDialogs(StationDialogs* dialogs) {
    stationDialogs_ = dialogs;
}

void ContextMenuHandler::setBoxSelectionHandler(BoxSelectionHandler* handler) {
    boxSelectionHandler_ = handler;
}

void ContextMenuHandler::setVirtualPathHandler(VirtualPathHandler* handler) {
    virtualPathHandler_ = handler;
}

void ContextMenuHandler::applyMenuStyle(QMenu* menu) {
    menu->setStyleSheet(QStringLiteral(
        "QMenu { background: #404040; color: white; border: 1px solid #666; }"
        "QMenu::item:selected { background: #505050; }"
        "QMenu::separator { background: #666; height: 1px; }"));
}

Station* ContextMenuHandler::getStationById(int stationId) const {
    if (!mapManager_) return nullptr;
    return mapManager_->getStation(stationId);
}

bool ContextMenuHandler::hasOutgoingPaths(int stationId) const {
    Station* station = getStationById(stationId);
    return station && !station->outgoingPaths.empty();
}

std::vector<RegionInfo> ContextMenuHandler::getAllRegions() const {
    std::vector<RegionInfo> allRegions;
    if (!mapManager_) return allRegions;

    const MapData* data = mapManager_->getData();
    if (!data) return allRegions;

    std::set<int> seenIds;
    for (const auto& station : data->stations) {
        for (const auto& region : station.regions) {
            if (seenIds.find(region.regionId) == seenIds.end()) {
                seenIds.insert(region.regionId);
                allRegions.push_back(region);
            }
        }
    }
    return allRegions;
}

std::vector<RegionInfo> ContextMenuHandler::getRegionsForStation(int stationId) const {
    Station* station = getStationById(stationId);
    if (!station) return std::vector<RegionInfo>();
    return station->regions;
}

bool ContextMenuHandler::isStationInRegion(int stationId, int regionId) const {
    Station* station = getStationById(stationId);
    if (!station) return false;
    for (const auto& region : station->regions) {
        if (region.regionId == regionId) return true;
    }
    return false;
}

void ContextMenuHandler::addStationToRegion(int stationId, int regionId, bool log) {
    Station* station = getStationById(stationId);
    if (!station) return;

    if (isStationInRegion(stationId, regionId)) return;

    std::string regionName = "Region" + std::to_string(regionId);
    std::vector<RegionInfo> allRegions = getAllRegions();
    for (const auto& r : allRegions) {
        if (r.regionId == regionId) {
            regionName = r.name;
            break;
        }
    }

    station->regions.emplace_back(regionId, regionName, ERegionType::NODE);
    mapManager_->notifyStationPropertyChanged(stationId);
    // 【重要】日志由 EditorModeWidget 通过回调统一记录，这里不记录
    // 格式：XXX关联区域添加站点 [站点67]
    if (log && callback_) {
        callback_->onContextMenuLogOperation(
            QStringLiteral("%1关联区域添加站点 [站点%2]").arg(QString::fromStdString(regionName)).arg(stationId),
            stationId, regionId);
    }
}

void ContextMenuHandler::removeStationFromRegion(int stationId, int regionId, bool log) {
    Station* station = getStationById(stationId);
    if (!station) return;

    auto it = std::remove_if(station->regions.begin(), station->regions.end(),
                             [regionId](const RegionInfo& r) { return r.regionId == regionId; });

    if (it != station->regions.end()) {
        std::string regionName = it->name;
        station->regions.erase(it, station->regions.end());
        mapManager_->notifyStationPropertyChanged(stationId);
        // 【重要】日志由 EditorModeWidget 通过回调统一记录，这里不记录
        // 格式：XXX关联区域删除站点 [站点67]
        if (log && callback_) {
            callback_->onContextMenuLogOperation(
                QStringLiteral("%1关联区域删除站点 [站点%2]").arg(QString::fromStdString(regionName)).arg(stationId),
                stationId, regionId);
        }
    }
}

void ContextMenuHandler::deleteSingleStation(int stationId) {
    // 通过回调让 EditorModeWidget 处理删除（支持撤销和统一日志）
    // 单站点删除也通过批量操作机制，避免路径删除产生多余日志
    if (callback_) {
        callback_->onContextMenuDeleteStations({stationId});
    }
}

void ContextMenuHandler::deleteSelectedStations(const std::vector<int>& stationIds) {
    // 调用回调让 EditorModeWidget 处理删除（支持撤销和统一日志）
    if (callback_) {
        callback_->onContextMenuStationsDeleted(stationIds);
    }
}

// ==================== 单点右键菜单 ====================

void ContextMenuHandler::showSingleStationMenu(int stationId, const QPoint& globalPos) {
    LOG_INFO("ContextMenuHandler::showSingleStationMenu stationId=%d", stationId);
    currentStationId_ = stationId;
    Station* station = getStationById(stationId);
    if (!station) return;

    QMenu menu;
    applyMenuStyle(&menu);

    // 1. 删除子菜单
    QMenu* deleteMenu = menu.addMenu(QStringLiteral("删除"));
    deleteMenu->setStyleSheet(menu.styleSheet());
    createDeleteSubmenu(deleteMenu, station, stationId);

    menu.addSeparator();

    // 2. 修改子菜单
    QMenu* modifyMenu = menu.addMenu(QStringLiteral("修改"));
    modifyMenu->setStyleSheet(menu.styleSheet());
    createModifySubmenu(modifyMenu, station, stationId);

    menu.addSeparator();

    // 3. 属性操作子菜单
    QMenu* attrMenu = menu.addMenu(QStringLiteral("属性操作"));
    createAttributeSubmenu(attrMenu, station, stationId);

    menu.addSeparator();

    // 4. 关联区域子菜单
    QMenu* regionMenu = menu.addMenu(QStringLiteral("关联区域"));
    createRegionSubmenu(regionMenu, station, stationId);

    menu.exec(globalPos);
}

void ContextMenuHandler::createDeleteSubmenu(QMenu* parentMenu, Station* station, int stationId) {
    // 删除站点及路径
    QAction* deleteStationAction = parentMenu->addAction(QStringLiteral("删除站点及路径"));
    deleteStationAction->setProperty("danger", true);
    connect(deleteStationAction, &QAction::triggered, this, [this, stationId]() {
        deleteSingleStation(stationId);
        if (boxSelectionHandler_) boxSelectionHandler_->clearSelection();
        if (virtualPathHandler_) virtualPathHandler_->clear();
    });

    // 删除全部路径（出站+入站）
    std::vector<std::pair<int, int>> allPathsToDelete;
    // 收集出站路径
    for (const auto& path : station->outgoingPaths) {
        allPathsToDelete.push_back({stationId, path.toStationId});
    }
    // 收集入站路径
    for (const auto& other : mapManager_->getData()->stations) {
        if (other.id == stationId) continue;
        for (const auto& path : other.outgoingPaths) {
            if (path.toStationId == stationId) {
                allPathsToDelete.push_back({other.id, stationId});
            }
        }
    }
    if (!allPathsToDelete.empty()) {
        QAction* deleteAllPathsAction = parentMenu->addAction(
            QStringLiteral("删除全部路径（共 %1 条）").arg(allPathsToDelete.size()));
        deleteAllPathsAction->setProperty("danger", true);
        connect(deleteAllPathsAction, &QAction::triggered, this, [this, allPathsToDelete]() {
            if (callback_) {
                callback_->onContextMenuDeletePaths(allPathsToDelete);
            }
        });
    } else {
        parentMenu->addAction(QStringLiteral("(无关联路径)"))->setEnabled(false);
    }

    parentMenu->addSeparator();

    // 删除出站路径
    if (!station->outgoingPaths.empty()) {
        QMenu* outgoingMenu = parentMenu->addMenu(QStringLiteral("删除出站路径（到其他站点）"));
        outgoingMenu->setStyleSheet(parentMenu->styleSheet());
        for (const auto& path : station->outgoingPaths) {
            Station* toStation = getStationById(path.toStationId);
            QString targetName = toStation ? QStringLiteral("站点 %1").arg(path.toStationId)
                                          : QStringLiteral("未知站点(%1)").arg(path.toStationId);
            QString pathDesc = QStringLiteral("→ %1 (%2)").arg(targetName)
                .arg(QString::fromStdString(EnumHelper::pathTypeToString(path.type)));
            QAction* pathAction = outgoingMenu->addAction(pathDesc);
            connect(pathAction, &QAction::triggered, this, [this, stationId, toId = path.toStationId, targetName]() {
                // 通过回调使用批量操作机制，确保只记录一条日志
                if (callback_) {
                    callback_->onContextMenuDeletePaths({{stationId, toId}});
                }
            });
        }
    } else {
        parentMenu->addAction(QStringLiteral("(无出站路径)"))->setEnabled(false);
    }

    // 删除入站路径
    std::vector<std::pair<int, OutgoingPath>> incomingPaths;
    for (const auto& other : mapManager_->getData()->stations) {
        if (other.id == stationId) continue;
        for (const auto& path : other.outgoingPaths) {
            if (path.toStationId == stationId) {
                incomingPaths.push_back(std::make_pair(other.id, path));
            }
        }
    }

    if (!incomingPaths.empty()) {
        QMenu* incomingMenu = parentMenu->addMenu(QStringLiteral("删除入站路径（从其他站点来）"));
        incomingMenu->setStyleSheet(parentMenu->styleSheet());
        for (const auto& item : incomingPaths) {
            int fromId = item.first;
            const OutgoingPath& path = item.second;
            QString fromName = QStringLiteral("站点 %1").arg(fromId);
            QString pathDesc = QStringLiteral("%1 → %2 (%3)").arg(fromName).arg(stationId)
                .arg(QString::fromStdString(EnumHelper::pathTypeToString(path.type)));
            QAction* pathAction = incomingMenu->addAction(pathDesc);
            connect(pathAction, &QAction::triggered, this, [this, fromId, toId = stationId, fromName]() {
                // 通过回调使用批量操作机制，确保只记录一条日志
                if (callback_) {
                    callback_->onContextMenuDeletePaths({{fromId, toId}});
                }
            });
        }
    } else {
        parentMenu->addAction(QStringLiteral("(无入站路径)"))->setEnabled(false);
    }
}

void ContextMenuHandler::createModifySubmenu(QMenu* parentMenu, Station* station, int stationId) {
    // 修改位姿
    QAction* poseAction = parentMenu->addAction(QStringLiteral("修改位姿..."));
    connect(poseAction, &QAction::triggered, this, [this, stationId]() {
        if (callback_) callback_->onContextMenuShowPoseEditDialog(stationId);
    });

    // 修改楼层
    QAction* floorAction = parentMenu->addAction(QStringLiteral("修改楼层..."));
    connect(floorAction, &QAction::triggered, this, [this, stationId]() {
        if (callback_) callback_->onContextMenuShowFloorEditDialog(stationId);
    });

    // 修改路径
    std::vector<std::pair<int, int>> allPaths;
    // 出站路径
    for (const auto& path : station->outgoingPaths) {
        allPaths.push_back(std::make_pair(stationId, path.toStationId));
    }
    // 入站路径
    for (const auto& other : mapManager_->getData()->stations) {
        if (other.id == stationId) continue;
        for (const auto& path : other.outgoingPaths) {
            if (path.toStationId == stationId) {
                allPaths.push_back(std::make_pair(other.id, stationId));
            }
        }
    }

    if (!allPaths.empty()) {
        QAction* pathAction = parentMenu->addAction(QStringLiteral("修改路径..."));
        connect(pathAction, &QAction::triggered, this, [this, allPaths]() {
            if (callback_) callback_->onContextMenuShowSelectivePathTypeDialog(allPaths);
        });
    } else {
        parentMenu->addAction(QStringLiteral("(无路径)"))->setEnabled(false);
    }
}

void ContextMenuHandler::createAttributeSubmenu(QMenu* parentMenu, Station* station, int stationId) {
    bool hasAnyAttr = station->charge || station->detect || station->connect ||
                      station->stop || station->wait || station->carport;

    if (hasAnyAttr) {
        // 删除属性子菜单
        QMenu* removeAttrMenu = parentMenu->addMenu(QStringLiteral("删除属性"));
        removeAttrMenu->setStyleSheet(parentMenu->styleSheet());
        removeAttributeOptions(removeAttrMenu, station, stationId);

        // 修改属性子菜单
        QMenu* modifyAttrMenu = parentMenu->addMenu(QStringLiteral("修改属性"));
        modifyAttrMenu->setStyleSheet(parentMenu->styleSheet());
        modifyAttributeOptions(modifyAttrMenu, station, stationId);
    }

    // 添加属性子菜单
    QMenu* addAttrMenu = parentMenu->addMenu(QStringLiteral("添加属性"));
    addAttrMenu->setStyleSheet(parentMenu->styleSheet());
    addAttributeOptions(addAttrMenu, station, stationId);
}

void ContextMenuHandler::addAttributeOptions(QMenu* parentMenu, Station* station, int stationId) {
    if (!station->charge) {
        QAction* action = parentMenu->addAction(QStringLiteral("充电点..."));
        connect(action, &QAction::triggered, this, [this, stationId]() {
            if (callback_) callback_->onContextMenuShowChargeConfigDialog(stationId);
        });
    }
    if (!station->detect) {
        QAction* action = parentMenu->addAction(QStringLiteral("识别点..."));
        connect(action, &QAction::triggered, this, [this, stationId]() {
            if (callback_) callback_->onContextMenuShowDetectConfigDialog(stationId);
        });
    }
    if (!station->connect) {
        QAction* action = parentMenu->addAction(QStringLiteral("对接点..."));
        connect(action, &QAction::triggered, this, [this, stationId]() {
            if (callback_) callback_->onContextMenuShowConnectConfigDialog(stationId);
        });
    }
    if (!station->stop) {
        QAction* action = parentMenu->addAction(QStringLiteral("停止点..."));
        connect(action, &QAction::triggered, this, [this, stationId]() {
            if (callback_) callback_->onContextMenuShowStopConfigDialog(stationId);
        });
    }
    if (!station->wait) {
        QAction* action = parentMenu->addAction(QStringLiteral("等待点..."));
        connect(action, &QAction::triggered, this, [this, stationId]() {
            if (callback_) callback_->onContextMenuShowWaitConfigDialog(stationId);
        });
    }
    if (!station->carport) {
        QAction* action = parentMenu->addAction(QStringLiteral("库位点..."));
        connect(action, &QAction::triggered, this, [this, stationId]() {
            if (callback_) callback_->onContextMenuShowCarportConfigDialog(stationId);
        });
    }
}

void ContextMenuHandler::removeAttributeOptions(QMenu* parentMenu, Station* station, int stationId) {
    if (station->charge) {
        QAction* action = parentMenu->addAction(QStringLiteral("充电点"));
        connect(action, &QAction::triggered, this, [this, stationId]() {
            if (stationDialogs_) stationDialogs_->removeChargeAttribute(stationId);
            if (callback_) callback_->onContextMenuDataChanged();
        });
    }
    if (station->detect) {
        QAction* action = parentMenu->addAction(QStringLiteral("识别点"));
        connect(action, &QAction::triggered, this, [this, stationId]() {
            if (stationDialogs_) stationDialogs_->removeDetectAttribute(stationId);
            if (callback_) callback_->onContextMenuDataChanged();
        });
    }
    if (station->connect) {
        QAction* action = parentMenu->addAction(QStringLiteral("对接点"));
        connect(action, &QAction::triggered, this, [this, stationId]() {
            if (stationDialogs_) stationDialogs_->removeConnectAttribute(stationId);
            if (callback_) callback_->onContextMenuDataChanged();
        });
    }
    if (station->stop) {
        QAction* action = parentMenu->addAction(QStringLiteral("停止点"));
        connect(action, &QAction::triggered, this, [this, stationId]() {
            if (stationDialogs_) stationDialogs_->removeStopAttribute(stationId);
            if (callback_) callback_->onContextMenuDataChanged();
        });
    }
    if (station->wait) {
        QAction* action = parentMenu->addAction(QStringLiteral("等待点"));
        connect(action, &QAction::triggered, this, [this, stationId]() {
            if (stationDialogs_) stationDialogs_->removeWaitAttribute(stationId);
            if (callback_) callback_->onContextMenuDataChanged();
        });
    }
    if (station->carport) {
        QAction* action = parentMenu->addAction(QStringLiteral("库位点"));
        connect(action, &QAction::triggered, this, [this, stationId]() {
            if (stationDialogs_) stationDialogs_->removeCarportAttribute(stationId);
            if (callback_) callback_->onContextMenuDataChanged();
        });
    }
}

void ContextMenuHandler::modifyAttributeOptions(QMenu* parentMenu, Station* station, int stationId) {
    if (station->charge) {
        QAction* action = parentMenu->addAction(QStringLiteral("充电点..."));
        connect(action, &QAction::triggered, this, [this, stationId]() {
            if (callback_) callback_->onContextMenuShowChargeConfigDialog(stationId);
        });
    }
    if (station->detect) {
        QAction* action = parentMenu->addAction(QStringLiteral("识别点..."));
        connect(action, &QAction::triggered, this, [this, stationId]() {
            if (callback_) callback_->onContextMenuShowDetectConfigDialog(stationId);
        });
    }
    if (station->connect) {
        QAction* action = parentMenu->addAction(QStringLiteral("对接点..."));
        connect(action, &QAction::triggered, this, [this, stationId]() {
            if (callback_) callback_->onContextMenuShowConnectConfigDialog(stationId);
        });
    }
    if (station->stop) {
        QAction* action = parentMenu->addAction(QStringLiteral("停止点..."));
        connect(action, &QAction::triggered, this, [this, stationId]() {
            if (callback_) callback_->onContextMenuShowStopConfigDialog(stationId);
        });
    }
    if (station->wait) {
        QAction* action = parentMenu->addAction(QStringLiteral("等待点..."));
        connect(action, &QAction::triggered, this, [this, stationId]() {
            if (callback_) callback_->onContextMenuShowWaitConfigDialog(stationId);
        });
    }
    if (station->carport) {
        QAction* action = parentMenu->addAction(QStringLiteral("库位点..."));
        connect(action, &QAction::triggered, this, [this, stationId]() {
            if (callback_) callback_->onContextMenuShowCarportConfigDialog(stationId);
        });
    }
}

void ContextMenuHandler::createRegionSubmenu(QMenu* parentMenu, Station* station, int stationId) {
    // 已关联的区域 - 删除子菜单
    std::vector<RegionInfo> currentRegions = getRegionsForStation(stationId);
    if (!currentRegions.empty()) {
        QMenu* removeRegionMenu = parentMenu->addMenu(QStringLiteral("从区域移除"));
        removeRegionMenu->setStyleSheet(parentMenu->styleSheet());
        removeFromRegionOptions(removeRegionMenu, station, stationId);
        parentMenu->addSeparator();
    }

    QMenu* removeEntireRegionMenu = parentMenu->addMenu(QStringLiteral("移除整个区域"));
    removeEntireRegionMenu->setStyleSheet(parentMenu->styleSheet());
    removeEntireRegionOptions(removeEntireRegionMenu);

    // 添加到已有区域
    QMenu* addToRegionMenu = parentMenu->addMenu(QStringLiteral("添加到区域"));
    addToRegionMenu->setStyleSheet(parentMenu->styleSheet());
    addToRegionOptions(addToRegionMenu, station, stationId);

    // 新建关联区域
    QAction* newRegionAction = parentMenu->addAction(QStringLiteral("新建关联区域并添加..."));
    connect(newRegionAction, &QAction::triggered, this, [this, stationId]() {
        if (callback_) callback_->onContextMenuShowNewRegionAndAddDialog(stationId);
    });
}

void ContextMenuHandler::removeEntireRegionOptions(QMenu* parentMenu) {
    for (const auto& region : getAllRegions()) {
        QAction* action = parentMenu->addAction(
            QStringLiteral("%1 (ID:%2)")
                .arg(QString::fromStdString(region.name)).arg(region.regionId));
        action->setProperty("danger", true);
        connect(action, &QAction::triggered, this,
                [this, regionId = region.regionId, regionName = region.name]() {
                    if (!mapManager_ || !callback_) return;
                    std::vector<int> stationIds;
                    for (const Station* station : mapManager_->getData()->getStationsByRegion(regionId)) {
                        stationIds.push_back(station->id);
                    }
                    if (!stationIds.empty()) {
                        callback_->onContextMenuRemoveStationsFromRegion(stationIds, regionId, regionName);
                    }
                });
    }
    if (parentMenu->actions().isEmpty()) {
        parentMenu->addAction(QStringLiteral("(无可移除区域)"))->setEnabled(false);
    }
}

void ContextMenuHandler::addToRegionOptions(QMenu* parentMenu, Station* station, int stationId) {
    std::vector<RegionInfo> allRegions = getAllRegions();

    for (const auto& region : allRegions) {
        if (isStationInRegion(stationId, region.regionId)) continue;

        QString regionLabel = QStringLiteral("%1 (ID:%2)")
            .arg(QString::fromStdString(region.name)).arg(region.regionId);

        QAction* addAction = parentMenu->addAction(regionLabel);
        connect(addAction, &QAction::triggered, this, [this, stationId, regionId = region.regionId, regionName = region.name]() {
            // 【修复】通过回调使用 OperationManager 执行批量添加（支持撤销和日志）
            if (callback_) {
                callback_->onContextMenuAddStationsToRegion({stationId}, regionId, regionName);
            }
        });

        // 查看区域内站点
        QMenu* previewMenu = parentMenu->addMenu(
            QStringLiteral("  └ 查看 %1 内站点").arg(regionLabel));
        previewMenu->setStyleSheet(parentMenu->styleSheet());

        auto stationList = mapManager_->getData()->getStationsByRegion(region.regionId);
        if (stationList.empty()) {
            previewMenu->addAction(QStringLiteral("(无)"))->setEnabled(false);
        } else {
            std::sort(stationList.begin(), stationList.end(),
                      [](const Station* a, const Station* b) { return a->id < b->id; });
            for (const auto* s : stationList) {
                previewMenu->addAction(QStringLiteral("站点 %1").arg(s->id))->setEnabled(false);
            }
        }
    }

    if (parentMenu->actions().isEmpty()) {
        parentMenu->addAction(QStringLiteral("(无)"))->setEnabled(false);
    }
}

void ContextMenuHandler::removeFromRegionOptions(QMenu* parentMenu, Station* station, int stationId) {
    std::vector<RegionInfo> currentRegions = getRegionsForStation(stationId);

    for (const auto& region : currentRegions) {
        QString regionLabel = QStringLiteral("%1 (ID:%2)")
            .arg(QString::fromStdString(region.name)).arg(region.regionId);

        QAction* removeAction = parentMenu->addAction(regionLabel);
        connect(removeAction, &QAction::triggered, this, [this, stationId, regionId = region.regionId, regionName = region.name]() {
            // 【修复】通过回调使用 OperationManager 执行批量移除（支持撤销和日志）
            if (callback_) {
                callback_->onContextMenuRemoveStationsFromRegion({stationId}, regionId, regionName);
            }
        });

        // 查看区域内站点
        QMenu* previewMenu = parentMenu->addMenu(
            QStringLiteral("  └ 查看 %1 内站点").arg(regionLabel));
        previewMenu->setStyleSheet(parentMenu->styleSheet());

        auto stationList = mapManager_->getData()->getStationsByRegion(region.regionId);
        if (stationList.empty()) {
            previewMenu->addAction(QStringLiteral("(无)"))->setEnabled(false);
        } else {
            std::sort(stationList.begin(), stationList.end(),
                      [](const Station* a, const Station* b) { return a->id < b->id; });
            for (const auto* s : stationList) {
                previewMenu->addAction(QStringLiteral("站点 %1").arg(s->id))->setEnabled(false);
            }
        }
    }
}

// ==================== 多点右键菜单 ====================

void ContextMenuHandler::showMultiStationMenu(const std::vector<int>& stationIds, const QPoint& globalPos) {
    LOG_INFO("ContextMenuHandler::showMultiStationMenu %zu stations", stationIds.size());
    currentMultiStationIds_ = stationIds;

    // 预先计算选中站点之间的路径
    std::vector<std::pair<int, int>> pathsBetweenSelected;
    std::set<std::pair<int, int>> pathSet;

    for (int fromId : stationIds) {
        Station* fromStation = getStationById(fromId);
        if (!fromStation) continue;
        for (const auto& path : fromStation->outgoingPaths) {
            int toId = path.toStationId;
            if (std::find(stationIds.begin(), stationIds.end(), toId) != stationIds.end()) {
                std::pair<int, int> p = std::make_pair(fromId, toId);
                if (pathSet.find(p) == pathSet.end()) {
                    pathSet.insert(p);
                    pathsBetweenSelected.push_back(p);
                }
            }
        }
    }

    QMenu menu;
    applyMenuStyle(&menu);

    // 1. 删除子菜单
    QMenu* deleteMenu = menu.addMenu(QStringLiteral("删除"));
    deleteMenu->setStyleSheet(menu.styleSheet());
    createMultiDeleteSubmenu(deleteMenu, stationIds);

    menu.addSeparator();

    // 2. 修改子菜单
    QMenu* modifyMenu = menu.addMenu(QStringLiteral("修改"));
    modifyMenu->setStyleSheet(menu.styleSheet());
    createMultiModifySubmenu(modifyMenu, stationIds, pathsBetweenSelected);

    std::vector<int> curveEditSequence;
    if (stationIds.size() > 2 && canStationsBeOrderedAsPath(stationIds)) {
        curveEditSequence = buildOrderedPathSequence(stationIds);
    }

    // 2.5 二次编辑曲线路径
    if (curveEditSequence.size() >= 2) {
        menu.addSeparator();
        QAction* reeditCurveAction = menu.addAction(QStringLiteral("二次编辑曲线路径"));
        connect(reeditCurveAction, &QAction::triggered, this, [this, curveEditSequence]() {
            if (callback_) {
                callback_->onContextMenuReeditCurvePath(curveEditSequence);
            }
        });
    }

    // 3. 转为真实路径
    if (virtualPathHandler_ && virtualPathHandler_->hasPaths()) {
        menu.addSeparator();
        QAction* convertAction = menu.addAction(QStringLiteral("转为真实路径"));
        connect(convertAction, &QAction::triggered, this, [this]() {
            if (virtualPathHandler_) virtualPathHandler_->convertToReal();
        });
    }

    menu.addSeparator();

    // 4. 关联区域子菜单
    QMenu* regionMenu = menu.addMenu(QStringLiteral("关联区域"));
    createMultiRegionSubmenu(regionMenu, stationIds);

    menu.addSeparator();

    // 5. 属性操作子菜单（当前仅提供库位属性，界面复用单点库位配置对话框）
    QMenu* attrMenu = menu.addMenu(QStringLiteral("属性操作"));
    attrMenu->setStyleSheet(menu.styleSheet());
    createMultiAttributeSubmenu(attrMenu, stationIds);

    menu.addSeparator();

    // 6. 设置子菜单
    QMenu* settingsMenu = menu.addMenu(QStringLiteral("设置"));
    settingsMenu->setStyleSheet(menu.styleSheet());
    createMultiSettingsSubmenu(settingsMenu);

    menu.exec(globalPos);
}

void ContextMenuHandler::createMultiDeleteSubmenu(QMenu* parentMenu, const std::vector<int>& stationIds) {
    // 删除选中站点及路径
    QAction* deleteStationAction = parentMenu->addAction(QStringLiteral("删除选中站点及路径"));
    deleteStationAction->setProperty("danger", true);
    connect(deleteStationAction, &QAction::triggered, this, [this, stationIds]() {
        deleteSelectedStations(stationIds);
        if (boxSelectionHandler_) boxSelectionHandler_->clearSelection();
    });

    parentMenu->addSeparator();

    // 选择性删除某些站点
    QAction* selectiveStationAction = parentMenu->addAction(QStringLiteral("选择性删除某些站点..."));
    connect(selectiveStationAction, &QAction::triggered, this, [this, stationIds]() {
        if (callback_) callback_->onContextMenuShowSelectiveStationDeleteDialog(stationIds);
        if (boxSelectionHandler_) boxSelectionHandler_->clearSelection();
    });

    parentMenu->addSeparator();

    // 计算站点间路径
    std::vector<std::pair<int, int>> pathsBetween;
    std::set<std::pair<int, int>> pathSet;
    for (int fromId : stationIds) {
        Station* fromStation = getStationById(fromId);
        if (!fromStation) continue;
        for (const auto& path : fromStation->outgoingPaths) {
            int toId = path.toStationId;
            if (std::find(stationIds.begin(), stationIds.end(), toId) != stationIds.end()) {
                std::pair<int, int> p = std::make_pair(fromId, toId);
                if (pathSet.find(p) == pathSet.end()) {
                    pathSet.insert(p);
                    pathsBetween.push_back(p);
                }
            }
        }
    }

    if (!pathsBetween.empty()) {
        // 删除选中站点间的路径（批量删除，通过 OperationManager 记录一条日志）
        QAction* deleteBetweenAction = parentMenu->addAction(QStringLiteral("删除选中站点间的路径"));
        connect(deleteBetweenAction, &QAction::triggered, this, [this, pathsBetween]() {
            // 通过回调使用 OperationManager 执行删除（自动记录一条日志）
            // 【重要】一次操作只记录一次日志
            if (callback_) {
                callback_->onContextMenuDeletePaths(pathsBetween);
            }
            if (boxSelectionHandler_) boxSelectionHandler_->clearSelection();
        });

        parentMenu->addSeparator();

        // 选择性删除某些路径
        QAction* selectivePathAction = parentMenu->addAction(QStringLiteral("选择性删除某些路径..."));
        connect(selectivePathAction, &QAction::triggered, this, [this, pathsBetween]() {
            if (callback_) callback_->onContextMenuShowSelectivePathDeleteDialog(pathsBetween);
            if (boxSelectionHandler_) boxSelectionHandler_->clearSelection();
        });
    } else {
        parentMenu->addAction(QStringLiteral("(选中站点间无路径)"))->setEnabled(false);
    }
}

void ContextMenuHandler::createMultiModifySubmenu(QMenu* parentMenu, const std::vector<int>& stationIds,
                                                  const std::vector<std::pair<int, int>>& pathsBetweenSelected) {
    // 修改路线
    if (!pathsBetweenSelected.empty()) {
        QAction* pathAction = parentMenu->addAction(QStringLiteral("修改路线..."));
        connect(pathAction, &QAction::triggered, this, [this, pathsBetweenSelected]() {
            if (callback_) callback_->onContextMenuShowSelectivePathTypeDialog(pathsBetweenSelected);
        });
    }

    // 修改楼层
    QAction* floorAction = parentMenu->addAction(QStringLiteral("修改楼层..."));
    connect(floorAction, &QAction::triggered, this, [this, stationIds]() {
        if (callback_) callback_->onContextMenuShowMultiFloorEditDialog(stationIds);
    });
}

bool ContextMenuHandler::canStationsBeOrderedAsPath(const std::vector<int>& stationIds) const {
    return buildOrderedPathSequence(stationIds).size() == stationIds.size();
}

std::vector<int> ContextMenuHandler::buildOrderedPathSequence(const std::vector<int>& stationIds) const {
    std::vector<int> ordered;
    if (!mapManager_ || stationIds.size() < 2) {
        return ordered;
    }

    std::set<int> selectedSet(stationIds.begin(), stationIds.end());
    std::map<int, std::vector<int>> adjacency;
    std::map<int, int> indegree;

    for (int id : stationIds) {
        indegree[id] = 0;
        adjacency[id] = {};
    }

    for (int fromId : stationIds) {
        Station* fromStation = getStationById(fromId);
        if (!fromStation) {
            continue;
        }

        for (const auto& path : fromStation->outgoingPaths) {
            if (selectedSet.count(path.toStationId) == 0) {
                continue;
            }
            adjacency[fromId].push_back(path.toStationId);
            indegree[path.toStationId]++;
        }
    }

    int startId = -1;
    for (const auto& entry : indegree) {
        if (entry.second == 0) {
            if (startId != -1) {
                return {};
            }
            startId = entry.first;
        }
    }

    if (startId == -1) {
        return {};
    }

    std::set<int> visited;
    int current = startId;
    while (selectedSet.count(current) && !visited.count(current)) {
        ordered.push_back(current);
        visited.insert(current);

        int nextId = -1;
        for (int candidate : adjacency[current]) {
            if (!visited.count(candidate)) {
                if (nextId != -1) {
                    return {};
                }
                nextId = candidate;
            }
        }

        if (nextId == -1) {
            break;
        }
        current = nextId;
    }

    if (ordered.size() != stationIds.size()) {
        return {};
    }

    return ordered;
}

void ContextMenuHandler::createMultiRegionSubmenu(QMenu* parentMenu, const std::vector<int>& stationIds) {
    // 从区域移除
    QMenu* removeRegionMenu = parentMenu->addMenu(QStringLiteral("从区域移除"));
    removeRegionMenu->setStyleSheet(parentMenu->styleSheet());
    removeMultiFromRegionOptions(removeRegionMenu, stationIds);

    QMenu* removeEntireRegionMenu = parentMenu->addMenu(QStringLiteral("移除整个区域"));
    removeEntireRegionMenu->setStyleSheet(parentMenu->styleSheet());
    removeEntireRegionOptions(removeEntireRegionMenu);

    parentMenu->addSeparator();

    // 添加到已有区域
    QMenu* addToRegionMenu = parentMenu->addMenu(QStringLiteral("添加到区域"));
    addToRegionMenu->setStyleSheet(parentMenu->styleSheet());
    addMultiToRegionOptions(addToRegionMenu, stationIds);

    // 新建关联区域
    QAction* newRegionAction = parentMenu->addAction(QStringLiteral("新建关联区域并集体添加..."));
    connect(newRegionAction, &QAction::triggered, this, [this, stationIds]() {
        if (callback_) callback_->onContextMenuShowMultiNewRegionAndAddDialog(stationIds);
    });
}

void ContextMenuHandler::addMultiToRegionOptions(QMenu* parentMenu, const std::vector<int>& stationIds) {
    std::vector<RegionInfo> allRegions = getAllRegions();

    for (const auto& region : allRegions) {
        bool allInRegion = true;
        for (int stationId : stationIds) {
            if (!isStationInRegion(stationId, region.regionId)) {
                allInRegion = false;
                break;
            }
        }
        if (allInRegion) continue;

        QString regionLabel = QStringLiteral("%1 (ID:%2)")
            .arg(QString::fromStdString(region.name)).arg(region.regionId);

        QAction* addAction = parentMenu->addAction(regionLabel);
        connect(addAction, &QAction::triggered, this, [this, stationIds, regionId = region.regionId, regionName = region.name]() {
            // 通过回调使用 OperationManager 执行批量添加（支持撤销）
            if (callback_) {
                callback_->onContextMenuAddStationsToRegion(stationIds, regionId, regionName);
            }
        });

        // 查看区域内站点
        QMenu* previewMenu = parentMenu->addMenu(
            QStringLiteral("  └ 查看 %1 内站点").arg(regionLabel));
        previewMenu->setStyleSheet(parentMenu->styleSheet());

        auto stationList = mapManager_->getData()->getStationsByRegion(region.regionId);
        if (stationList.empty()) {
            previewMenu->addAction(QStringLiteral("(无)"))->setEnabled(false);
        } else {
            std::sort(stationList.begin(), stationList.end(),
                      [](const Station* a, const Station* b) { return a->id < b->id; });
            for (const auto* s : stationList) {
                previewMenu->addAction(QStringLiteral("站点 %1").arg(s->id))->setEnabled(false);
            }
        }
    }

    if (parentMenu->actions().isEmpty()) {
        parentMenu->addAction(QStringLiteral("(无)"))->setEnabled(false);
    }
}

void ContextMenuHandler::removeMultiFromRegionOptions(QMenu* parentMenu, const std::vector<int>& stationIds) {
    std::vector<RegionInfo> allRegions = getAllRegions();
    std::set<int> affectedRegions;

    for (int stationId : stationIds) {
        auto regions = getRegionsForStation(stationId);
        for (const auto& region : regions) {
            affectedRegions.insert(region.regionId);
        }
    }

    if (affectedRegions.empty()) {
        parentMenu->addAction(QStringLiteral("(无)"))->setEnabled(false);
        return;
    }

    for (int regionId : affectedRegions) {
        RegionInfo regionInfo;
        for (const auto& r : allRegions) {
            if (r.regionId == regionId) {
                regionInfo = r;
                break;
            }
        }

        QString regionLabel = QStringLiteral("%1 (ID:%2)")
            .arg(QString::fromStdString(regionInfo.name)).arg(regionInfo.regionId);

        QAction* removeAction = parentMenu->addAction(regionLabel);
        connect(removeAction, &QAction::triggered, this, [this, stationIds, regionId, regionInfo]() {
            // 通过回调使用 OperationManager 执行批量移除（支持撤销）
            if (callback_) {
                callback_->onContextMenuRemoveStationsFromRegion(stationIds, regionId, regionInfo.name);
            }
        });

        // 查看区域内站点
        QMenu* previewMenu = parentMenu->addMenu(
            QStringLiteral("  └ 查看 %1 内站点").arg(regionLabel));
        previewMenu->setStyleSheet(parentMenu->styleSheet());

        auto stationList = mapManager_->getData()->getStationsByRegion(regionId);
        if (stationList.empty()) {
            previewMenu->addAction(QStringLiteral("(无)"))->setEnabled(false);
        } else {
            std::sort(stationList.begin(), stationList.end(),
                      [](const Station* a, const Station* b) { return a->id < b->id; });
            for (const auto* s : stationList) {
                previewMenu->addAction(QStringLiteral("站点 %1").arg(s->id))->setEnabled(false);
            }
        }
    }
}

// ==================== 多选属性操作菜单 ====================

void ContextMenuHandler::createMultiAttributeSubmenu(QMenu* parentMenu, const std::vector<int>& stationIds) {
    bool anyCarport = false;
    for (int stationId : stationIds) {
        Station* station = getStationById(stationId);
        if (station && station->carport) {
            anyCarport = true;
            break;
        }
    }

    if (anyCarport) {
        QMenu* removeAttrMenu = parentMenu->addMenu(QStringLiteral("删除属性"));
        removeAttrMenu->setStyleSheet(parentMenu->styleSheet());
        QAction* removeCarportAction = removeAttrMenu->addAction(QStringLiteral("库位点"));
        connect(removeCarportAction, &QAction::triggered, this, [this, stationIds]() {
            if (callback_) callback_->onContextMenuRemoveMultiCarportAttribute(stationIds);
        });

        QMenu* modifyAttrMenu = parentMenu->addMenu(QStringLiteral("修改属性"));
        modifyAttrMenu->setStyleSheet(parentMenu->styleSheet());
        QAction* modifyCarportAction = modifyAttrMenu->addAction(QStringLiteral("库位点..."));
        connect(modifyCarportAction, &QAction::triggered, this, [this, stationIds]() {
            if (callback_) callback_->onContextMenuShowMultiCarportConfigDialog(stationIds, true);
        });
    }

    QMenu* addAttrMenu = parentMenu->addMenu(QStringLiteral("添加属性"));
    addAttrMenu->setStyleSheet(parentMenu->styleSheet());
    QAction* addCarportAction = addAttrMenu->addAction(QStringLiteral("库位点..."));
    connect(addCarportAction, &QAction::triggered, this, [this, stationIds]() {
        if (callback_) callback_->onContextMenuShowMultiCarportConfigDialog(stationIds, false);
    });
}

// ==================== 设置菜单 ====================

void ContextMenuHandler::createMultiSettingsSubmenu(QMenu* parentMenu) {
    // 快速设置项 - 默认路径速度（单位: km/h）
    QMenu* speedMenu = parentMenu->addMenu(QStringLiteral("默认路径速度"));
    speedMenu->setStyleSheet(parentMenu->styleSheet());

    // 速度选项（存储 km/h，与 initpaths.txt 一致）
    QList<QPair<QString, double>> speedOptions = {
        {QStringLiteral("慢速 (1.0 km/h)"), 1.0},
        {QStringLiteral("中速 (1.8 km/h)"), 1.8},
        {QStringLiteral("快速 (3.6 km/h)"), 3.6},
        {QStringLiteral("高速 (7.2 km/h)"), 7.2}
    };

    for (const auto& option : speedOptions) {
        QAction* speedAction = speedMenu->addAction(option.first);
        if (qAbs(settings_.defaultSpeed - option.second) < 0.01) {
            speedAction->setCheckable(true);
            speedAction->setChecked(true);
            speedAction->setEnabled(false);
        }
        connect(speedAction, &QAction::triggered, this, [this, option]() {
            settings_.defaultSpeed = option.second;
            saveSettings();
            emit settingsChanged(settings_);
            LOG_INFO("ContextMenuHandler: Default speed set to %.2f km/h", option.second);
        });
    }

    // 快速设置项 - 默认移动距离
    QMenu* moveStepMenu = parentMenu->addMenu(QStringLiteral("默认移动距离"));
    moveStepMenu->setStyleSheet(parentMenu->styleSheet());

    QList<QPair<QString, double>> moveOptions = {
        {QStringLiteral("精细 (0.01 m)"), 0.01},
        {QStringLiteral("小 (0.02 m)"), 0.02},
        {QStringLiteral("中 (0.05 m)"), 0.05},
        {QStringLiteral("大 (0.10 m)"), 0.10}
    };

    for (const auto& option : moveOptions) {
        QAction* moveAction = moveStepMenu->addAction(option.first);
        if (qAbs(settings_.defaultMoveStep - option.second) < 0.001) {
            moveAction->setCheckable(true);
            moveAction->setChecked(true);
            moveAction->setEnabled(false);
        }
        connect(moveAction, &QAction::triggered, this, [this, option]() {
            settings_.defaultMoveStep = option.second;
            saveSettings();
            emit settingsChanged(settings_);
            LOG_INFO("ContextMenuHandler: Default move step set to %.3f m", option.second);
        });
    }

    // 快速设置项 - 默认旋转角度
    QMenu* rotateStepMenu = parentMenu->addMenu(QStringLiteral("默认旋转角度"));
    rotateStepMenu->setStyleSheet(parentMenu->styleSheet());

    QList<QPair<QString, double>> rotateOptions = {
        {QStringLiteral("微调 (1°)"), 1.0},
        {QStringLiteral("小 (2°)"), 2.0},
        {QStringLiteral("中 (5°)"), 5.0},
        {QStringLiteral("大 (10°)"), 10.0}
    };

    for (const auto& option : rotateOptions) {
        QAction* rotateAction = rotateStepMenu->addAction(option.first);
        if (qAbs(settings_.defaultRotateStep - option.second) < 0.1) {
            rotateAction->setCheckable(true);
            rotateAction->setChecked(true);
            rotateAction->setEnabled(false);
        }
        connect(rotateAction, &QAction::triggered, this, [this, option]() {
            settings_.defaultRotateStep = option.second;
            saveSettings();
            emit settingsChanged(settings_);
            LOG_INFO("ContextMenuHandler: Default rotate step set to %.1f degrees", option.second);
        });
    }

    parentMenu->addSeparator();

    // 自定义设置
    QAction* customSettingsAction = parentMenu->addAction(QStringLiteral("自定义设置..."));
    connect(customSettingsAction, &QAction::triggered, this, &ContextMenuHandler::showSettingsDialog);
}

void ContextMenuHandler::showSettingsDialog() {
    QDialog dialog(dialogParent_);
    dialog.setWindowTitle(QStringLiteral("默认设置"));
    dialog.setMinimumWidth(400);
    dialog.setStyleSheet(QStringLiteral(
        "QDialog { background: #303030; }"
        "QLabel { color: #e0e0e0; font-size: 13px; }"
        "QLineEdit, QSpinBox, QDoubleSpinBox { color: white; background: #383838; "
        "border: 1px solid #555; border-radius: 3px; padding: 5px; font-size: 13px; }"
        "QPushButton { background: #505050; color: white; border: none; border-radius: 4px; "
        "padding: 8px 20px; font-size: 13px; min-width: 80px; }"
        "QPushButton:hover { background: #606060; }"
        "QPushButton:pressed { background: #404040; }"
    ));

    QVBoxLayout* mainLayout = new QVBoxLayout(&dialog);

    // 路径速度设置（单位: km/h）
    QGroupBox* speedGroup = new QGroupBox(QStringLiteral("默认路径速度"));
    speedGroup->setStyleSheet(QStringLiteral(
        "QGroupBox { color: #e0e0e0; font-size: 14px; font-weight: bold; border: 1px solid #555; "
        "border-radius: 5px; margin-top: 10px; padding-top: 10px; }"
        "QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 5px; }"
    ));
    QHBoxLayout* speedLayout = new QHBoxLayout(speedGroup);
    QLabel* speedLabel = new QLabel(QStringLiteral("速度 (km/h):"));
    QDoubleSpinBox* speedSpin = new QDoubleSpinBox();
    speedSpin->setRange(0.5, 7.2);  // km/h
    speedSpin->setSingleStep(0.1);   // 0.1 km/h 步长
    speedSpin->setDecimals(1);      // 1位小数
    speedSpin->setValue(settings_.defaultSpeed);  // 直接使用 km/h
    speedLayout->addWidget(speedLabel);
    speedLayout->addWidget(speedSpin);
    speedLayout->addStretch();
    mainLayout->addWidget(speedGroup);

    // 移动距离设置
    QGroupBox* moveGroup = new QGroupBox(QStringLiteral("默认移动距离"));
    moveGroup->setStyleSheet(QStringLiteral(
        "QGroupBox { color: #e0e0e0; font-size: 14px; font-weight: bold; border: 1px solid #555; "
        "border-radius: 5px; margin-top: 10px; padding-top: 10px; }"
        "QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 5px; }"
    ));
    QHBoxLayout* moveLayout = new QHBoxLayout(moveGroup);
    QLabel* moveLabel = new QLabel(QStringLiteral("移动距离 (m):"));
    QDoubleSpinBox* moveSpin = new QDoubleSpinBox();
    moveSpin->setRange(0.001, 1.0);
    moveSpin->setSingleStep(0.01);
    moveSpin->setDecimals(3);
    moveSpin->setValue(settings_.defaultMoveStep);
    moveLayout->addWidget(moveLabel);
    moveLayout->addWidget(moveSpin);
    moveLayout->addStretch();
    mainLayout->addWidget(moveGroup);

    // 旋转角度设置
    QGroupBox* rotateGroup = new QGroupBox(QStringLiteral("默认旋转角度"));
    rotateGroup->setStyleSheet(QStringLiteral(
        "QGroupBox { color: #e0e0e0; font-size: 14px; font-weight: bold; border: 1px solid #555; "
        "border-radius: 5px; margin-top: 10px; padding-top: 10px; }"
        "QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 5px; }"
    ));
    QHBoxLayout* rotateLayout = new QHBoxLayout(rotateGroup);
    QLabel* rotateLabel = new QLabel(QStringLiteral("旋转角度 (°):"));
    QDoubleSpinBox* rotateSpin = new QDoubleSpinBox();
    rotateSpin->setRange(0.5, 45.0);
    rotateSpin->setSingleStep(0.5);
    rotateSpin->setDecimals(1);
    rotateSpin->setValue(settings_.defaultRotateStep);
    rotateLayout->addWidget(rotateLabel);
    rotateLayout->addWidget(rotateSpin);
    rotateLayout->addStretch();
    mainLayout->addWidget(rotateGroup);

    // 当前设置显示
    QLabel* currentSettingsLabel = new QLabel();
    currentSettingsLabel->setStyleSheet(QStringLiteral("color: #888; font-size: 12px;"));
    currentSettingsLabel->setText(QStringLiteral(
        "<b>当前设置:</b> 速度 %.1f km/h | 移动 %.3f m | 旋转 %.1f °"
    ).arg(settings_.defaultSpeed).arg(settings_.defaultMoveStep).arg(settings_.defaultRotateStep));
    mainLayout->addWidget(currentSettingsLabel);

    // 按钮
    mainLayout->addStretch();
    QHBoxLayout* btnLayout = new QHBoxLayout();
    btnLayout->addStretch();

    QPushButton* resetBtn = new QPushButton(QStringLiteral("重置默认"));
    connect(resetBtn, &QPushButton::clicked, [&]() {
        speedSpin->setValue(2.0);
        moveSpin->setValue(0.02);
        rotateSpin->setValue(2.0);
    });

    QPushButton* cancelBtn = new QPushButton(QStringLiteral("取消"));
    connect(cancelBtn, &QPushButton::clicked, &dialog, &QDialog::reject);

    QPushButton* okBtn = new QPushButton(QStringLiteral("确定"));
    connect(okBtn, &QPushButton::clicked, [&]() {
        VirtualPathSettings newSettings;
        newSettings.defaultSpeed = speedSpin->value();  // 直接使用 km/h
        newSettings.defaultMoveStep = moveSpin->value();
        newSettings.defaultRotateStep = rotateSpin->value();
        applySettings(newSettings);
        dialog.accept();
    });

    btnLayout->addWidget(resetBtn);
    btnLayout->addWidget(cancelBtn);
    btnLayout->addWidget(okBtn);
    mainLayout->addLayout(btnLayout);

    DialogPresenter::exec(&dialog, dialogParent_);
}

void ContextMenuHandler::applySettings(const VirtualPathSettings& newSettings) {
    settings_ = newSettings;
    saveSettings();
    emit settingsChanged(settings_);
    LOG_INFO("ContextMenuHandler: Settings applied - speed=%.2f, moveStep=%.3f, rotateStep=%.1f",
             settings_.defaultSpeed, settings_.defaultMoveStep, settings_.defaultRotateStep);
}

} // namespace forklift_nav

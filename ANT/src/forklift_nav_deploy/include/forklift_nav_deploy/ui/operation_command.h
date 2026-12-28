/**
 * @file operation_command.h
 * @brief 操作命令模式
 *
 * 实现操作命令模式，用于：
 * 1. 确保"一次操作只记录一次日志"
 * 2. 支持撤销/恢复功能
 *
 * 设计原则：
 * - 每个用户操作（一次按键/一次控件触发）封装为一个命令
 * - 命令执行时自动记录一条日志
 * - 命令支持撤销，恢复到操作前的状态
 *
 * 【重要】所有地图修改必须通过 OperationManager 执行
 * 禁止直接调用 MapManager 的 add/remove/update/delete 方法
 */
#ifndef OPERATION_COMMAND_H
#define OPERATION_COMMAND_H

#include <QObject>
#include <QString>
#include <QVariant>
#include <QVector>
#include <QPointF>
#include <QVector3D>
#include <memory>
#include <vector>
#include <set>
#include <map>
#include <unordered_map>

#include <geometry_msgs/Pose.h>

#include "forklift_nav_deploy/core/nested_models.h"
#include "forklift_nav_deploy/core/enums.h"
#include "forklift_nav_deploy/core/station.h"

namespace forklift_nav {

// Forward declaration
class MapManager;
class EditorLogWidget;

/**
 * @brief 路径备份数据结构
 */
struct PathBackupData {
    int fromId;
    int toId;
    OutgoingPath path;
};

/**
 * @brief 单条路径状态跟踪结构
 */
struct PathState {
    int fromId;
    int toId;
    bool wasExisting;      // true: 执行前已存在，需要恢复; false: 新添加，需要删除
    OutgoingPath backup;   // 已存在路径的备份数据
};

/**
 * @brief 操作命令基类
 */
class IOperationCommand {
public:
    virtual ~IOperationCommand() = default;

    virtual void execute() = 0;
    virtual void undo() = 0;
    virtual void redo() { execute(); }
    virtual QString description() const = 0;
    virtual QString undoDescription() const { return description(); }
    virtual int affectedStationCount() const = 0;
    virtual int affectedPathCount() const = 0;
};

/**
 * @brief 操作管理器
 */
class OperationManager : public QObject {
    Q_OBJECT

public:
    explicit OperationManager(QObject* parent = nullptr);
    ~OperationManager() override;

    void setLogWidget(EditorLogWidget* logWidget);
    void execute(std::unique_ptr<IOperationCommand> cmd);
    void undo();
    void redo();
    bool canUndo() const { return !undoStack_.empty(); }
    bool canRedo() const { return !redoStack_.empty(); }
    void clear();
    size_t undoStackSize() const { return undoStack_.size(); }
    size_t redoStackSize() const { return redoStack_.size(); }
    QString topUndoDescription() const;
    QString topRedoDescription() const;

signals:
    void operationExecuted(const QString& description, int stationCount, int pathCount);
    void operationUndone(const QString& description);
    void operationRedone(const QString& description);
    void stackChanged(int undoSize, int redoSize);

private:
    EditorLogWidget* logWidget_;
    std::vector<std::unique_ptr<IOperationCommand>> undoStack_;
    std::vector<std::unique_ptr<IOperationCommand>> redoStack_;
    static const int MAX_HISTORY_SIZE = 100;
};

// ==================== 新增命令类 ====================

/**
 * @brief 添加站点命令
 */
class AddStationCommand : public IOperationCommand {
public:
    AddStationCommand(MapManager* mapManager, int floor, double x, double y);
    // 【修改】支持完整四元数的构造函数
    AddStationCommand(MapManager* mapManager, int floor, double x, double y, double z, double qx, double qy, double qz, double qw);

    void execute() override;
    void undo() override;

    QString description() const override {
        return QStringLiteral("添加站点 #%1").arg(newStationId_);
    }

    int affectedStationCount() const override { return 1; }
    int affectedPathCount() const override { return 0; }

    int getNewStationId() const { return newStationId_; }

private:
    MapManager* mapManager_;
    int floor_;
    double x_, y_, z_;
    double qx_, qy_, qz_, qw_;  // 【新增】四元数
    int newStationId_;
};

/**
 * @brief 批量添加路径命令
 */
class AddPathsCommand : public IOperationCommand {
public:
    AddPathsCommand(MapManager* mapManager, const std::vector<std::pair<int, int>>& paths);
    AddPathsCommand(MapManager* mapManager, const std::vector<std::pair<int, int>>& paths, double defaultSpeed);

    void execute() override;
    void undo() override;

    QString description() const override { return description_; }

    int affectedStationCount() const override { return 0; }
    int affectedPathCount() const override { return paths_.size(); }

    const std::vector<std::pair<int, int>>& getPaths() const { return paths_; }

private:
    MapManager* mapManager_;
    std::vector<std::pair<int, int>> paths_;
    std::vector<PathState> pathStates_;  // 使用新的状态跟踪结构
    QString description_;
    double defaultSpeed_;
};

/**
 * @brief 修改站点命令（位姿、名称等）
 */
class ModifyStationCommand : public IOperationCommand {
public:
    ModifyStationCommand(MapManager* mapManager, int stationId,
                        const geometry_msgs::Pose& newPose,
                        const QString& newName = QString(),
                        const QString& propertyName = QString());

    void execute() override;
    void undo() override;

    QString description() const override {
        if (propertyName_.isEmpty()) {
            return QStringLiteral("修改站点 #%1").arg(stationId_);
        }
        return QStringLiteral("站点%1 修改属性 %2").arg(stationId_).arg(propertyName_);
    }

    int affectedStationCount() const override { return 1; }
    int affectedPathCount() const override { return 0; }

    int getStationId() const { return stationId_; }

private:
    MapManager* mapManager_;
    int stationId_;
    geometry_msgs::Pose newPose_;
    QString newName_;
    QString propertyName_;
    geometry_msgs::Pose oldPose_;
    QString oldName_;
};

/**
 * @brief 修改站点属性命令（charge、detect、connect、stop、wait、carport等）
 */
class ModifyStationAttributeCommand : public IOperationCommand {
public:
    enum class EAttributeType {
        CHARGE_ADD, CHARGE_REMOVE,
        DETECT_ADD, DETECT_REMOVE,
        CONNECT_ADD, CONNECT_REMOVE,
        STOP_ADD, STOP_REMOVE,
        WAIT_ADD, WAIT_REMOVE,
        CARPORT_ADD, CARPORT_REMOVE,
        ACTION_ADD, ACTION_REMOVE,
        REGION_ADD, REGION_REMOVE
    };

    ModifyStationAttributeCommand(MapManager* mapManager, int stationId,
                                  EAttributeType type,
                                  const QVariant& value = QVariant());

    void execute() override;
    void undo() override;

    QString description() const override;
    int affectedStationCount() const override { return 1; }
    int affectedPathCount() const override { return 0; }

private:
    MapManager* mapManager_;
    int stationId_;
    EAttributeType type_;
    QVariant value_;
    QVariant oldValue_;  // 用于撤销
};

/**
 * @brief 批量删除站点命令
 */
class DeleteStationsCommand : public IOperationCommand {
public:
    DeleteStationsCommand(MapManager* mapManager, const std::vector<int>& stationIds);

    void execute() override;
    void undo() override;

    QString description() const override {
        if (stationIds_.size() == 1) {
            return QStringLiteral("删除站点 #%1").arg(stationIds_[0]);
        }
        return QStringLiteral("批量删除 %1 个站点").arg(stationIds_.size());
    }

    QString undoDescription() const override;

    int affectedStationCount() const override { return stationIds_.size(); }
    int affectedPathCount() const override { return deletedPaths_.size(); }

    const std::vector<int>& deletedStationIds() const { return stationIds_; }
    const std::set<std::pair<int, int>>& deletedPaths() const { return deletedPaths_; }

private:
    MapManager* mapManager_;
    std::vector<int> stationIds_;
    std::set<std::pair<int, int>> deletedPaths_;

    // 完整地图快照：用于撤销时100%还原地图状态
    std::vector<Station> stationsSnapshot_;
    std::unordered_map<int, size_t> idIndexSnapshot_;
};

/**
 * @brief 批量移动站点命令
 */
class MoveStationsCommand : public IOperationCommand {
public:
    MoveStationsCommand(MapManager* mapManager, const std::vector<int>& stationIds,
                       double deltaX, double deltaY, double deltaZ = 0);

    void execute() override;
    void undo() override;

    QString description() const override { return description_; }

    int affectedStationCount() const override { return stationIds_.size(); }
    int affectedPathCount() const override { return 0; }

    const std::vector<int>& stationIds() const { return stationIds_; }
    double deltaX() const { return deltaX_; }
    double deltaY() const { return deltaY_; }
    double deltaZ() const { return deltaZ_; }

private:
    MapManager* mapManager_;
    std::vector<int> stationIds_;
    double deltaX_, deltaY_, deltaZ_;
    QString description_;

    struct OriginalPose {
        double x, y, z;
    };
    std::map<int, OriginalPose> originalPoses_;
};

/**
 * @brief 批量旋转站点命令
 *
 * 用于撤销/恢复的批量旋转站点命令。
 * 支持旋转多个站点的朝向（偏航角），并记录原始朝向用于撤销。
 */
class RotateStationsCommand : public IOperationCommand {
public:
    RotateStationsCommand(MapManager* mapManager, const std::vector<int>& stationIds,
                         double deltaYaw);

    void execute() override;
    void undo() override;

    QString description() const override { return description_; }

    int affectedStationCount() const override { return stationIds_.size(); }
    int affectedPathCount() const override { return 0; }

    const std::vector<int>& stationIds() const { return stationIds_; }
    double deltaYaw() const { return deltaYaw_; }

private:
    MapManager* mapManager_;
    std::vector<int> stationIds_;
    double deltaYaw_;
    QString description_;

    struct OriginalOrientation {
        double x, y, z, w;
    };
    std::map<int, OriginalOrientation> originalOrientations_;
};

/**
 * @brief 绕组中心整体旋转站点命令（框选整体旋转）
 *
 * 与 RotateStationsCommand 的区别：
 * - RotateStationsCommand：只改朝向，绕【每个站点自身原点】旋转（原地转头）；
 * - 本命令：位置 + 朝向都改，绕【整组共用的中心点】旋转（整体布局一起转）。
 *
 * 旋转约定：右手坐标系、Z 轴向上、逆时针为正（deltaYaw > 0 为逆时针），
 * 与 RotateStationsCommand / Key_A(负角) / Key_D(正角) 的数学方向保持一致。
 *
 * 撤销要点：必须同时备份 position 与 orientation。
 * RotateStationsCommand 只备份朝向、MoveStationsCommand 只备份位置，二者都不够，
 * 照抄任意一个都会导致 Ctrl+Z 留下位置或朝向残影。
 */
class RotateStationsAroundCenterCommand : public IOperationCommand {
public:
    /**
     * @param mapManager 地图管理器
     * @param stationIds 待旋转的站点 ID 列表（框选结果）
     * @param centerX    旋转中心 X（选区包围盒中心）
     * @param centerY    旋转中心 Y
     * @param deltaYaw   旋转角度（弧度），正值为逆时针
     */
    RotateStationsAroundCenterCommand(MapManager* mapManager, const std::vector<int>& stationIds,
                                      double centerX, double centerY, double deltaYaw);

    void execute() override;
    void undo() override;

    QString description() const override { return description_; }

    int affectedStationCount() const override { return stationIds_.size(); }
    int affectedPathCount() const override { return 0; }

    const std::vector<int>& stationIds() const { return stationIds_; }
    double deltaYaw() const { return deltaYaw_; }

private:
    MapManager* mapManager_;
    std::vector<int> stationIds_;
    double centerX_;
    double centerY_;
    double deltaYaw_;
    QString description_;

    // 原始位姿：位置与朝向都必须备份，否则撤销不完整
    struct OriginalPose {
        double x, y, z;
        double qx, qy, qz, qw;
    };
    std::map<int, OriginalPose> originalPoses_;
};

/**
 * @brief 批量设置站点位姿命令（整体旋转提交 + 预览期间吸收的快捷键）
 *
 * 整体旋转预览期间，用户可能在预览里叠加了移动/单点旋转/升降等快捷键操作，
 * 最终位姿无法再用"绕组中心旋转一个角度"描述，因此提交时用「前后位姿快照」原子落盘：
 * execute 写入 after（幂等），undo 写回 before。位置与朝向同时备份，撤销完整。
 *
 * @note 相对 RotateStationsAroundCenterCommand 更通用：不假设变换是纯旋转。
 */
class ApplyStationsPoseCommand : public IOperationCommand {
public:
    struct PoseSnapshot {
        double x, y, z;
        double qx, qy, qz, qw;

        bool operator==(const PoseSnapshot& other) const {
            return x == other.x && y == other.y && z == other.z &&
                   qx == other.qx && qy == other.qy &&
                   qz == other.qz && qw == other.qw;
        }
        bool operator!=(const PoseSnapshot& other) const { return !(*this == other); }
    };

    /**
     * @param mapManager  地图管理器
     * @param before      提交前位姿快照（用于 undo）
     * @param after       提交后位姿快照（用于 execute/redo）
     * @param deltaYaw    整体旋转累计角度（弧度），仅用于日志方向与幅度
     * @param description 命令描述
     */
    ApplyStationsPoseCommand(MapManager* mapManager,
                             const std::map<int, PoseSnapshot>& before,
                             const std::map<int, PoseSnapshot>& after,
                             double deltaYaw,
                             const QString& description);

    void execute() override;
    void undo() override;

    QString description() const override { return description_; }

    int affectedStationCount() const override { return static_cast<int>(after_.size()); }
    int affectedPathCount() const override { return 0; }

    const std::vector<int>& stationIds() const { return stationIds_; }
    double deltaYaw() const { return deltaYaw_; }

private:
    MapManager* mapManager_;
    std::vector<int> stationIds_;
    std::map<int, PoseSnapshot> before_;
    std::map<int, PoseSnapshot> after_;
    double deltaYaw_;
    QString description_;
};

/**
 * @brief 批量修改楼层命令
 */
class ChangeFloorCommand : public IOperationCommand {
public:
    ChangeFloorCommand(MapManager* mapManager, const std::vector<int>& stationIds, int newFloor,
                      const std::map<int, int>& originalFloors = {});

    void execute() override;
    void undo() override;

    QString description() const override {
        return description_;
    }

    int affectedStationCount() const override { return stationIds_.size(); }
    int affectedPathCount() const override { return 0; }

    const std::vector<int>& stationIds() const { return stationIds_; }

private:
    MapManager* mapManager_;
    std::vector<int> stationIds_;
    int newFloor_;
    std::map<int, int> originalFloors_;
    QString description_;
};

/**
 * @brief 批量删除路径命令
 */
class DeletePathsCommand : public IOperationCommand {
public:
    DeletePathsCommand(MapManager* mapManager, const std::vector<std::pair<int, int>>& paths);

    void execute() override;
    void undo() override;

    QString description() const override {
        if (paths_.empty()) {
            return QStringLiteral("删除路径");
        }
        if (paths_.size() == 1) {
            return QStringLiteral("删除路径 [站点%1->站点%2]")
                .arg(paths_[0].first)
                .arg(paths_[0].second);
        }
        // 批量删除：列出所有路径
        QStringList pathList;
        for (const auto& p : paths_) {
            pathList << QStringLiteral("站点%1->站点%2").arg(p.first).arg(p.second);
        }
        return QStringLiteral("删除路径 [%1]").arg(pathList.join(QStringLiteral("、")));
    }

    int affectedStationCount() const override { return 0; }
    int affectedPathCount() const override { return paths_.size(); }

    const std::vector<std::pair<int, int>>& getPaths() const { return paths_; }

private:
    MapManager* mapManager_;
    std::vector<std::pair<int, int>> paths_;
    std::vector<PathBackupData> backup_;
};

/**
 * @brief 修改路径属性命令
 */
class ModifyPathCommand : public IOperationCommand {
public:
    ModifyPathCommand(MapManager* mapManager, const std::vector<std::pair<int, int>>& paths,
                     int newType, double newSpeed);

    void execute() override;
    void undo() override;

    QString description() const override { return description_; }

    int affectedStationCount() const override { return 0; }
    int affectedPathCount() const override { return paths_.size(); }

    const std::vector<std::pair<int, int>>& getPaths() const { return paths_; }

private:
    MapManager* mapManager_;
    std::vector<std::pair<int, int>> paths_;
    int newType_;
    double newSpeed_;
    QString description_;

    struct OriginalPathAttr {
        int fromId;
        int toId;
        int type;
        double speed;
    };
    std::vector<OriginalPathAttr> originalAttrs_;
};

/**
 * @brief 从区域批量移除站点命令
 */
class RemoveStationsFromRegionCommand : public IOperationCommand {
public:
    RemoveStationsFromRegionCommand(MapManager* mapManager,
                                   const std::vector<int>& stationIds,
                                   int regionId,
                                   const std::string& regionName);

    void execute() override;
    void undo() override;

    QString description() const override { return description_; }

    int affectedStationCount() const override { return stationIds_.size(); }
    int affectedPathCount() const override { return 0; }

    int getRegionId() const { return regionId_; }

private:
    MapManager* mapManager_;
    std::vector<int> stationIds_;
    int regionId_;
    std::string regionName_;
    QString description_;

    struct RegionBackup {
        int stationId;
        RegionInfo regionInfo;
    };
    std::vector<RegionBackup> backup_;
};

/**
 * @brief 批量添加站点到区域命令
 */
class AddStationsToRegionCommand : public IOperationCommand {
public:
    AddStationsToRegionCommand(MapManager* mapManager,
                              const std::vector<int>& stationIds,
                              int regionId,
                              const std::string& regionName);

    void execute() override;
    void undo() override;

    QString description() const override { return description_; }

    int affectedStationCount() const override { return stationIds_.size(); }
    int affectedPathCount() const override { return 0; }

    int getRegionId() const { return regionId_; }

private:
    MapManager* mapManager_;
    std::vector<int> stationIds_;
    int regionId_;
    std::string regionName_;
    QString description_;

    struct RegionBackup {
        int stationId;
        RegionInfo regionInfo;
    };
    std::vector<RegionBackup> backup_;
};

/**
 * @brief 创建新区域并添加站点命令
 *
 * 用于撤销/恢复的创建区域并添加站点命令。
 * 支持创建新区域、将多个站点添加到该区域，以及撤销（移除区域关联）。
 */
class CreateRegionAndAddStationsCommand : public IOperationCommand {
public:
    CreateRegionAndAddStationsCommand(MapManager* mapManager,
                                      const std::vector<int>& stationIds,
                                      int regionId,
                                      const std::string& regionName,
                                      ERegionType regionType);

    void execute() override;
    void undo() override;

    QString description() const override { return description_; }
    QString undoDescription() const override;

    int affectedStationCount() const override { return stationIds_.size(); }
    int affectedPathCount() const override { return 0; }

    int getRegionId() const { return regionId_; }
    const std::string& getRegionName() const { return regionName_; }

private:
    MapManager* mapManager_;
    std::vector<int> stationIds_;
    int regionId_;
    std::string regionName_;
    ERegionType regionType_;
    QString description_;

    struct RegionBackup {
        int stationId;
        RegionInfo regionInfo;
    };
    std::vector<RegionBackup> backup_;
};

/**
 * @brief 批量添加站点命令
 *
 * 用于撤销/恢复的批量添加站点命令。
 * 支持按指定方向和间距批量添加多个站点。
 */
class BatchAddStationsCommand : public IOperationCommand {
public:
    BatchAddStationsCommand(MapManager* mapManager,
                            int floor,
                            const std::vector<std::tuple<double, double, double, double, double, double, double>>& positions);

    void execute() override;
    void undo() override;

    QString description() const override;
    QString undoDescription() const override;

    int affectedStationCount() const override { return stationIds_.size(); }
    int affectedPathCount() const override { return 0; }

    const std::vector<int>& getStationIds() const { return stationIds_; }

private:
    MapManager* mapManager_;
    int floor_;
    std::vector<std::tuple<double, double, double, double, double, double, double>> positions_;  // (x, y, z, qx, qy, qz, qw)
    std::vector<int> stationIds_;
};

/**
 * @brief 完整站点属性修改命令
 *
 * 用于修改站点任意属性（charge、detect、connect、stop、wait、carport等），
 * 支持完整的撤销/恢复功能。
 */
class ModifyStationFullCommand : public IOperationCommand {
public:
    enum class EAttributeOperation {
        ADD,      // 新增属性
        MODIFY,   // 修改属性
        REMOVE    // 删除属性
    };

    ModifyStationFullCommand(MapManager* mapManager, int stationId,
                           const Station& oldStation,
                           EAttributeOperation operation);

    void execute() override;
    void undo() override;
    void redo() override;

    QString description() const override;
    QString undoDescription() const override;

    int affectedStationCount() const override { return 1; }
    int affectedPathCount() const override { return 0; }

private:
    MapManager* mapManager_;
    int stationId_;
    Station oldStation_;
    Station newStation_;
    EAttributeOperation operation_;
};

/**
 * @brief 批量库位属性数据
 *
 * 每个条目对应一个站点，name/code 由对话框按站点计算后填入。
 */
struct CarportEntry {
    int stationId;
    std::string name;
    std::string code;
    std::vector<ActionItem> actions;
    double width;

    CarportEntry() : stationId(-1), width(0.0) {}
};

/**
 * @brief 批量库位属性命令
 *
 * 支持一次性添加/修改/删除多个站点的库位属性：
 * - 首次执行时备份各站点原有 carport（含“原本没有”的状态）
 * - 撤销时按备份恢复，重做时直接写回新配置
 * - 只触发一次日志、一次撤销即可回滚整批
 */
class BatchCarportCommand : public IOperationCommand {
public:
    enum class EOperation {
        ADD,      // 添加（覆盖已有）
        MODIFY,   // 修改
        REMOVE    // 删除
    };

    BatchCarportCommand(MapManager* mapManager,
                        const std::vector<CarportEntry>& entries,
                        EOperation operation);

    void execute() override;
    void undo() override;

    QString description() const override;
    QString undoDescription() const override { return description(); }

    int affectedStationCount() const override { return static_cast<int>(entries_.size()); }
    int affectedPathCount() const override { return 0; }

    EOperation operation() const { return operation_; }
    const std::vector<int>& stationIds() const { return stationIds_; }

private:
    MapManager* mapManager_;
    std::vector<CarportEntry> entries_;
    EOperation operation_;
    bool executed_;
    std::vector<int> stationIds_;
    std::map<int, CarportConfig> backups_;   // 撤销用的原有库位属性
};

/**
 * @brief 曲线路径属性结构
 *
 * 用于存储原有路径的属性（类型、速度），在创建曲线路径时继承这些属性。
 */
struct CurvePathAttributes {
    int fromId;        // 起点站点ID
    int toId;          // 目标站点ID
    EPathType type;   // 路线类型
    double speed;      // 限速 (km/h)
    int sequenceIndex; // 原路径在链路中的顺序，用于曲线重建时逐段继承属性

    CurvePathAttributes()
        : fromId(-1), toId(-1), type(EPathType::NORMAL), speed(20.0), sequenceIndex(-1) {}
    CurvePathAttributes(int from, int to, EPathType t, double spd, int seq = -1)
        : fromId(from), toId(to), type(t), speed(spd), sequenceIndex(seq) {}
};

/**
 * @brief 创建曲线路径命令
 *
 * 用于撤销/恢复的创建曲线路径命令。
 * 支持：
 * - 创建多个中间站点
 * - 删除原有路径
 * - 删除中间站点（用于多选优化：保留起点终点，删除中间点）
 * - 创建新路径连接站点（继承原有路径的属性）
 * - 完整的撤销（删除新站点和新路径，恢复原有路径和中间站点）和恢复功能
 */
class CreateCurvePathCommand : public IOperationCommand {
public:
    /**
     * @brief 构造函数
     * @param mapManager 地图管理器
     * @param floor 楼层
     * @param startStationId 起点站点ID
     * @param endStationId 终点站点ID
     * @param middleStationPositions 中间站点的位置列表 (x, y, z)
     * @param deletedPaths 被删除的原有路径列表
     * @param deletedMiddleStations 需要删除的中间站点ID列表（多选优化用）
     * @param originalPathAttrs 原有路径的属性列表（继承给新路径）
     */
    CreateCurvePathCommand(MapManager* mapManager,
                          int floor,
                          int startStationId,
                          int endStationId,
                          const std::vector<QVector3D>& middleStationPositions,
                          const std::vector<std::pair<int, int>>& deletedPaths,
                          const std::vector<int>& deletedMiddleStations,
                          const std::vector<CurvePathAttributes>& originalPathAttrs,
                          const std::vector<int>& reusableMiddleStationIds = {},
                          const QPointF& controlPoint1 = QPointF(),
                          const QPointF& controlPoint2 = QPointF(),
                          double sampleDistance = 0.1);

    void execute() override;
    void undo() override;

    QString description() const override {
        int totalChanges = static_cast<int>(createdStationIds_.size() + deletedMiddleStations_.size());
        if (totalChanges == 0) {
            return QStringLiteral("创建曲线路径 [站点%1→站点%2]")
                .arg(startStationId_)
                .arg(endStationId_);
        }
        return QStringLiteral("创建曲线路径 [站点%1→站点%2] 变更%3个站点")
            .arg(startStationId_)
            .arg(endStationId_)
            .arg(totalChanges);
    }

    QString undoDescription() const override {
        return QStringLiteral("撤销创建曲线路径 [站点%1→站点%2]")
            .arg(startStationId_)
            .arg(endStationId_);
    }

    int affectedStationCount() const override { return createdStationIds_.size() + deletedMiddleStations_.size(); }
    int affectedPathCount() const override { return deletedPaths_.size() + createdPaths_.size(); }

    const std::vector<int>& getCreatedStationIds() const { return createdStationIds_; }
    const std::vector<int>& getDeletedMiddleStations() const { return deletedMiddleStations_; }
    const std::vector<std::pair<int, int>>& getDeletedPaths() const { return deletedPaths_; }
    const std::vector<std::pair<int, int>>& getCreatedPaths() const { return createdPaths_; }

private:
    MapManager* mapManager_;
    int floor_;
    int startStationId_;
    int endStationId_;
    std::vector<QVector3D> middleStationPositions_;  // 中间站点位置 (x, y, z)
    std::vector<int> reusableMiddleStationIds_;  // 可复用的原中间站点ID（按路径顺序）
    std::vector<int> createdStationIds_;  // 创建的中间站点ID
    std::vector<int> deletedMiddleStations_;  // 删除的中间站点ID（用于undo时恢复)
    std::vector<std::pair<int, int>> deletedPaths_;  // 被删除的原有路径
    std::vector<std::pair<int, int>> createdPaths_;  // 创建的新路径
    std::vector<CurvePathAttributes> originalPathAttrs_;  // 原有路径属性（用于继承/恢复）
    std::vector<Station> reusableStationBackups_;  // 复用站点修改前备份
    std::vector<Station> deletedStationBackups_;  // 压缩删除的站点备份（用于undo）
    std::vector<Station> fullStationsSnapshot_;  // 执行前完整地图快照（用于精确撤销）
    std::unordered_map<int, size_t> fullIdIndexSnapshot_;  // 执行前索引快照
    bool hadOriginalForwardPath_ = false;  // 执行前是否存在 start->end 原路径
    bool hadOriginalBackwardPath_ = false;  // 执行前是否存在 end->start 原路径

    // 用于计算航向角的辅助数据
    QPointF startPosition_;
    QPointF endPosition_;
    QPointF controlPoint1_;
    QPointF controlPoint2_;
    double sampleDistance_;
};

} // namespace forklift_nav

#endif // OPERATION_COMMAND_H

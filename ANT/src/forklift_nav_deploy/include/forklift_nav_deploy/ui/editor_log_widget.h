/**
 * @file editor_log_widget.h
 * @brief 编辑器日志记录控件
 *
 * 提供地图编辑模式下的操作日志记录功能：
 * - 记录所有对 stations 的操作（添加、删除、修改、移动等）
 * - 可折叠/展开、可清空的日志面板
 * - 默认作为画布浮层（楼层和视角选择器下方），也可由嵌入页接管后
 *   放入自己的布局（部署工具页放在右侧「属性」页底部）
 *
 * 【重要】日志格式规范：
 * - 一次操作只记录一次日志（一次按键、一次控件触发等）
 * - 移动站点：移动站点 [站点a、站点b] 向左/右/上/下平移Xm
 * - 删除站点：删除站点 [站点a、站点b] 删除路径 [站点a->站点b]
 * - 关联区域：创建AAA关联区域并添加站点 [站点a、站点b]
 * - 属性修改：站点a 增加/删除/修改 库位属性
 */
#ifndef EDITOR_LOG_WIDGET_H
#define EDITOR_LOG_WIDGET_H

#include <QObject>
#include <QWidget>
#include <QFrame>
#include <QPushButton>
#include <QLabel>
#include <QTextEdit>
#include <QScrollBar>
#include <QDateTime>
#include <QMutex>
#include <vector>
#include <set>

namespace forklift_nav {

/**
 * @brief 移动方向枚举
 */
enum class EMoveDirection {
    LEFT,       // X轴负向（左）
    RIGHT,      // X轴正向（右）
    UP,         // Y轴正向（上）
    DOWN,       // Y轴负向（下）
    FORWARD,    // 沿yaw正方向
    BACKWARD,   // 沿yaw负方向
    LEFT_YAW,   // 沿yaw左侧（yaw - 90度）
    RIGHT_YAW,  // 沿yaw右侧（yaw + 90度）
    Z_UP,       // Z轴抬升
    Z_DOWN      // Z轴下降
};

/**
 * @brief 日志操作类型枚举
 */
enum class ELogOperation {
    STATION_ADD,          // 添加站点
    STATION_DELETE,       // 删除站点
    STATION_MOVE,         // 移动站点
    STATION_MODIFY,       // 修改站点属性
    STATION_FLOOR_CHANGE, // 修改站点楼层
    STATION_POSE_CHANGE,  // 修改站点位姿
    PATH_ADD,             // 添加路径
    PATH_DELETE,          // 删除路径
    PATH_MODIFY,          // 修改路径属性
    REGION_ADD,           // 添加区域
    REGION_DELETE,        // 删除区域
    REGION_LINK,          // 关联区域
    REGION_CREATE_ADD,    // 创建关联区域并添加站点
    ACTION_ADD,           // 添加动作
    ACTION_DELETE,        // 删除动作
    CARPORT_SET,          // 设置库位
    CARPORT_REMOVE,       // 移除库位
    CHARGE_SET,          // 设置充电点
    CHARGE_REMOVE,       // 移除充电点
    MAP_SAVE,            // 保存地图
    MAP_LOAD,            // 加载地图
    ATTRIBUTE_ADD,       // 添加属性
    ATTRIBUTE_DELETE,    // 删除属性
    ATTRIBUTE_MODIFY,   // 修改属性
    CURVE_PATH_ADD,     // 创建曲线路径
    OTHER                // 其他操作
};

/**
 * @brief 单条日志条目结构
 */
struct LogEntry {
    QDateTime timestamp;      // 时间戳
    ELogOperation operation;  // 操作类型
    QString description;      // 描述
    QString details;          // 详细信息
    int stationId;           // 相关站点ID（-1表示无）
    int floor;               // 相关楼层（-1表示无）

    LogEntry() : stationId(-1), floor(-1) {}
};

/**
 * @brief 站点操作日志信息结构
 *
 * 用于统一记录站点操作的详细信息。
 * 支持多种操作类型的统一格式化输出。
 */
struct StationOperationLogInfo {
    std::vector<int> stationIds;                    // 受影响的站点ID列表
    std::vector<std::pair<int, int>> deletedPaths; // 被删除的路径列表
    EMoveDirection direction;                       // 移动方向（仅移动操作）
    double delta;                                   // 移动距离或旋转角度
    bool isRotation;                               // 是否为旋转操作
    int regionId;                                  // 区域ID（区域操作）
    QString regionName;                             // 区域名称
    QString attributeName;                          // 属性名称（充电、库位等）
    ELogOperation operation;                        // 操作类型

    StationOperationLogInfo() : direction(EMoveDirection::LEFT), delta(0.0),
        isRotation(false), regionId(-1), operation(ELogOperation::OTHER) {}
};

/**
 * @brief 编辑器日志记录控件
 *
 * 独立的日志记录模块，封装以下功能：
 * - 记录所有地图编辑操作日志
 * - 可折叠/展开的日志面板
 * - 日志显示和管理
 * - 与 MapManager 信号连接以自动记录操作
 */
class EditorLogWidget : public QWidget {
    Q_OBJECT

public:
    /**
     * @brief 日志显示模式
     */
    enum DisplayMode {
        EXPANDED,    // 展开模式
        COLLAPSED    // 折叠模式
    };

    explicit EditorLogWidget(QWidget* parent = nullptr);
    ~EditorLogWidget() override;

    /**
     * @brief 记录一条日志
     * @param operation 操作类型
     * @param description 简要描述
     * @param details 详细信息
     * @param stationId 相关站点ID
     * @param floor 相关楼层
     */
    void log(ELogOperation operation,
             const QString& description,
             const QString& details = QString(),
             int stationId = -1,
             int floor = -1);

    /**
     * @brief 记录站点移动操作（符合用户格式）
     * @param stationIds 移动的站点ID列表
     * @param direction 移动方向
     * @param delta 移动距离或旋转角度
     * @param isRotation 是否为旋转操作
     *
     * 格式示例：
     * 移动站点 [站点a、站点b、站点c]  向右平移0.5m
     * 移动站点 [站点a]  旋转15度
     */
    void logStationMove(const std::vector<int>& stationIds, EMoveDirection direction,
                       double delta, bool isRotation = false);

    /**
     * @brief 记录批量移动站点操作（符合用户格式）
     * @param stationIds 移动的站点ID列表
     * @param deltaX X轴偏移量
     * @param deltaY Y轴偏移量
     * @param deltaZ Z轴偏移量
     *
     * 格式示例：
     * 移动站点 [站点a、站点b]  向右平移0.5m，向上平移0.3m，z轴抬升0.1m
     */
    void logStationMoveBatch(const std::vector<int>& stationIds,
                            double deltaX, double deltaY, double deltaZ = 0);

    /**
     * @brief 记录批量旋转站点操作（符合用户格式）
     * @param stationIds 旋转的站点ID列表
     * @param deltaYaw 旋转角度（弧度），正值为顺时针，负值为逆时针
     *
     * 格式示例：
     * 旋转站点 [站点a、站点b]  顺时针 5°
     * 旋转站点 [站点a]  逆时针 10°
     */
    void logStationRotateBatch(const std::vector<int>& stationIds, double deltaYaw);

    /**
     * @brief 记录框选整体旋转操作（位置 + 朝向绕中心旋转）
     * @param stationIds 旋转的站点ID列表
     * @param deltaYaw   旋转角度（弧度），正值为逆时针
     *
     * 方向用箭头表达（↺ 逆时针 / ↻ 顺时针），与命令 description() 一致，
     * 避免沿用"正=顺时针"的旧文案造成方向歧义。
     * 格式示例：
     * 整体旋转站点 [站点a、站点b]  ↺ 30.0°
     */
    void logStationGroupRotate(const std::vector<int>& stationIds, double deltaYaw);

    /**
     * @brief 记录删除站点操作（符合用户格式）
     * @param stationIds 删除的站点ID列表
     * @param deletedPaths 被删除的相关路径列表
     *
     * 格式示例：
     * 删除站点 [站点a、站点b、站点c]  删除路径 [站点a->站点b]
     */
    void logStationsDeletedBatch(const std::vector<int>& stationIds,
                                  const std::vector<std::pair<int, int>>& deletedPaths);

    /**
     * @brief 记录关联区域添加站点操作（符合用户格式）
     * @param regionName 区域名称
     * @param stationIds 添加到的站点ID列表
     *
     * 格式示例：
     * AAA关联区域添加站点 [站点a、站点b]
     */
    void logRegionAddStations(const QString& regionName, const std::vector<int>& stationIds);

    /**
     * @brief 记录关联区域删除站点操作（符合用户格式）
     * @param regionName 区域名称
     * @param stationIds 从区域删除的站点ID列表
     *
     * 格式示例：
     * AAA关联区域删除站点 [站点a、站点b]
     */
    void logRegionRemoveStations(const QString& regionName, const std::vector<int>& stationIds);

    /**
     * @brief 记录创建关联区域并添加站点操作（符合用户格式）
     * @param regionName 新建的区域名称
     * @param stationIds 添加到的站点ID列表
     *
     * 格式示例：
     * 创建AAA关联区域并添加站点 [站点a、站点b]
     */
    void logRegionCreateAndAddStations(const QString& regionName, const std::vector<int>& stationIds);

    /**
     * @brief 记录站点属性修改操作（符合用户格式）
     * @param stationId 站点ID
     * @param operation 操作类型（增加/删除/修改）
     * @param attributeName 属性名称（库位、充电等）
     * @param details 具体属性信息
     *
     * 格式示例：
     * 站点a 增加 库位属性  库位ID:xxx, 通道宽度:1.5m
     */
    void logStationAttributeChange(int stationId, ELogOperation operation,
                                   const QString& attributeName, const QString& details = QString());

    /**
     * @brief 批量记录站点属性修改操作（符合用户格式）
     * @param stationIds 站点ID列表
     * @param operation 操作类型
     * @param attributeName 属性名称
     *
     * 格式示例：
     * 批量站点 [站点a、站点b] 增加 库位属性
     */
    void logStationAttributeChangeBatch(const std::vector<int>& stationIds,
                                        ELogOperation operation,
                                        const QString& attributeName);

    /**
     * @brief 记录站点添加操作
     */
    void logStationAdded(int stationId, int floor, double x, double y);

    /**
     * @brief 记录站点删除操作
     */
    void logStationDeleted(int stationId);

    /**
     * @brief 批量记录站点删除操作（一次触发记录多条）
     * @param stationIds 要删除的站点ID列表
     */
    void logStationsDeleted(const std::vector<int>& stationIds);

    /**
     * @brief 批量记录站点删除操作（包含相关路径数量）
     * @param stationIds 要删除的站点ID列表
     * @param relatedPathCount 相关路径数量（将在详细信息中显示）
     */
    void logStationsDeleted(const std::vector<int>& stationIds, int relatedPathCount);

    /**
     * @brief 记录站点移动操作
     */
    void logStationMoved(int stationId, double oldX, double oldY, double newX, double newY);

    /**
     * @brief 记录站点属性修改
     */
    void logStationPropertyChanged(int stationId, const QString& propertyName);

    /**
     * @brief 记录站点修改（通用，用于位姿等修改）
     */
    void logStationModified(int stationId);

    /**
     * @brief 记录站点楼层修改
     */
    void logStationFloorChanged(int stationId, int oldFloor, int newFloor);

    /**
     * @brief 记录路径添加操作
     */
    void logPathAdded(int fromId, int toId);

    /**
     * @brief 记录路径删除操作
     */
    void logPathDeleted(int fromId, int toId);

    /**
     * @brief 记录路径属性修改
     */
    void logPathModified(int fromId, int toId, const QString& propertyName);

    /**
     * @brief 记录区域操作
     */
    void logRegionOperation(ELogOperation op, int stationId, int regionId);

    /**
     * @brief 记录动作操作
     */
    void logActionOperation(ELogOperation op, int stationId, const QString& actionType);

    /**
     * @brief 记录地图保存
     */
    void logMapSaved(const QString& path);

    /**
     * @brief 记录地图加载
     */
    void logMapLoaded(const QString& mapName, int stationCount, int pathCount);

    /**
     * @brief 记录曲线路径创建操作
     * @param startStationId 起点站点ID
     * @param endStationId 终点站点ID
     * @param createdStationIds 创建的中间站点ID列表
     * @param deletedPathCount 被删除的原有路径数量
     * @param createdPathCount 创建的新路径数量
     */
    void logCurvePathCreated(int startStationId, int endStationId,
                            const std::vector<int>& createdStationIds,
                            int deletedPathCount, int createdPathCount);

    /**
     * @brief 清空日志
     */
    void clearLog();

    /**
     * @brief 获取日志条数
     */
    int getLogCount() const { return entries_.size(); }

    /**
     * @brief 获取当前保留的全部日志条目副本（不受搜索/类型筛选影响；供日志导出）。
     */
    QVector<LogEntry> logEntries() const;

    /**
     * @brief 把当前保留的全部操作日志格式化为纯文本（不受搜索/类型筛选影响）。
     *
     * 每条形如 `[2026-12-18 09:18:06] [添加站点] 描述`；有详情时另起缩进行。
     */
    QString exportText() const;

    /**
     * @brief 设置显示模式
     */
    void setDisplayMode(DisplayMode mode);

    /**
     * @brief 获取当前显示模式
     */
    DisplayMode getDisplayMode() const { return displayMode_; }

    /**
     * @brief 切换浅色/深色主题。
     *
     * 独立工具的画布浮层默认深色；ant_ui 把日志放进 Ant 风格的浅色窗口时
     * 切到浅色，日志正文与控件样式一并更新，不改变日志条目本身。
     */
    void setLightTheme(bool light);
    bool lightTheme() const { return lightTheme_; }

    /** @brief 显示/隐藏自带的标题栏（外层窗口已有标题时可隐藏）。 */
    void setHeaderVisible(bool visible);

    /** @brief 关键字过滤：匹配操作类型、描述与详情（大小写不敏感）。 */
    void setFilterText(const QString& text);
    /** @brief 操作类型过滤；-1 = 全部。 */
    void setOperationFilter(int operation);
    /** @brief 是否跟随最新日志自动滚动到底部（默认 true）。 */
    void setAutoScroll(bool enabled);
    /** @brief 当前过滤后可见的日志条数。 */
    int visibleLogCount() const { return visibleLogCount_; }
    /** @brief 操作类型中文名（过滤下拉框与日志徽标共用）。 */
    static QString operationName(ELogOperation operation);

    /**
     * @brief 获取日志面板控件
     */
    QFrame* logPanel() const { return logPanel_; }

    /**
     * @brief 获取折叠按钮
     */
    QPushButton* toggleBtn() const { return toggleBtn_; }

    /**
     * @brief 获取「清空」按钮
     */
    QPushButton* clearButton() const { return clearBtn_; }

    /**
     * @brief 获取日志正文控件（嵌入页可设置焦点策略/尺寸策略）
     */
    QTextEdit* logView() const { return logTextEdit_; }

signals:
    void logAdded(const LogEntry& entry);
    void logCleared();
    void displayModeChanged(DisplayMode mode);
    void collapseStateChanged(bool collapsed);

private:
    void createControls();
    void applyPanelStyle();
    void updateLogDisplay();
    bool entryMatchesFilter(const LogEntry& entry) const;
    QString formatTimestamp(const QDateTime& dt) const;
    QString operationToColor(ELogOperation op) const;

    // 辅助方法：格式化站点ID列表
    QString formatStationIdList(const std::vector<int>& stationIds, int maxDisplay = 5) const;

    // 辅助方法：格式化路径列表
    QString formatPathList(const std::vector<std::pair<int, int>>& paths, int maxDisplay = 5) const;

    // 辅助方法：将移动方向转换为描述文本
    QString moveDirectionToString(EMoveDirection direction, double delta, bool isRotation) const;

    DisplayMode displayMode_;
    QFrame* logPanel_;
    QFrame* headerFrame_;
    QPushButton* toggleBtn_;
    QLabel* titleLabel_;
    QLabel* countLabel_;
    QPushButton* clearBtn_;
    QTextEdit* logTextEdit_;

    mutable QMutex mutex_;
    QVector<LogEntry> entries_;
    static const int MAX_LOG_ENTRIES = 500;

    bool lightTheme_ = false;
    bool autoScroll_ = true;
    QString filterText_;
    int operationFilter_ = -1;
    int visibleLogCount_ = 0;
};

} // namespace forklift_nav

#endif // EDITOR_LOG_WIDGET_H

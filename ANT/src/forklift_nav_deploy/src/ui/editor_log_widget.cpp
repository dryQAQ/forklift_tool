/**
 * @file editor_log_widget.cpp
 * @brief 编辑器日志记录控件实现
 *
 * 【重要】日志格式规范：
 * - 一次操作只记录一次日志
 * - 移动站点：移动站点 [站点a、站点b] 向左/右/上/下平移Xm
 * - 删除站点：删除站点 [站点a、站点b]  删除路径 [站点a->站点b]
 * - 关联区域：创建AAA关联区域并添加站点 [站点a、站点b]
 * - 属性修改：站点a 增加/删除/修改 库位属性
 */
#include "forklift_nav_deploy/ui/editor_log_widget.h"
#include "forklift_nav_deploy/utils/logger.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QScrollBar>
#include <QSizePolicy>
#include <QTextDocument>
#include <QDebug>

namespace forklift_nav {

namespace {

QString panelStyle(bool light) {
    if (light) {
        // ant_ui 的浅色弹窗：白底卡片 + 浅描边，正文跟随应用字体（不写死等宽字体，
        // 「设置 → 主题 → 界面字体」仍可统一调整日志字号）。
        return QStringLiteral(
            "QFrame#logPanel {"
            "    background: #ffffff;"
            "    border: 1px solid #e3e8ee;"
            "    border-radius: 10px;"
            "}"
            "QFrame#headerFrame {"
            "    background: transparent;"
            "}"
            "QPushButton#toggleBtn {"
            "    background: transparent;"
            "    border: none;"
            "    color: #526274;"
            "    font-size: 14px;"
            "    padding: 2px 6px;"
            "}"
            "QPushButton#toggleBtn:hover {"
            "    color: #1688f5;"
            "}"
            "QPushButton#clearLogBtn {"
            "    background: transparent;"
            "    border: 1px solid #c9d3de;"
            "    border-radius: 4px;"
            "    color: #526274;"
            "    font-size: 11px;"
            "    padding: 1px 6px;"
            "}"
            "QPushButton#clearLogBtn:hover {"
            "    background: #eef4fb;"
            "    color: #27384a;"
            "}"
            "QLabel#titleLabel {"
            "    color: #27384a;"
            "    font-size: 13px;"
            "    font-weight: 600;"
            "}"
            "QLabel#countLabel {"
            "    color: #7a8795;"
            "    font-size: 11px;"
            "}"
            "QTextEdit#logTextEdit {"
            "    background: transparent;"
            "    color: #35475a;"
            "    border: none;"
            "    padding: 6px;"
            "    selection-background-color: #cfe6ff;"
            "    selection-color: #27384a;"
            "}"
        );
    }
    return QStringLiteral(
        "QFrame#logPanel {"
        "    background: rgba(40, 40, 40, 0.95);"
        "    border: 1px solid #555;"
        "    border-radius: 6px;"
        "}"
        "QFrame#headerFrame {"
        "    background: transparent;"
        "}"
        "QPushButton#toggleBtn {"
        "    background: transparent;"
        "    border: none;"
        "    color: #e0e0e0;"
        "    font-size: 16px;"
        "    padding: 2px 6px;"
        "}"
        "QPushButton#toggleBtn:hover {"
        "    color: #ffcc00;"
        "}"
        "QPushButton#clearLogBtn {"
        "    background: transparent;"
        "    border: 1px solid #555555;"
        "    border-radius: 3px;"
        "    color: #c8c8c8;"
        "    font-size: 11px;"
        "    padding: 1px 6px;"
        "}"
        "QPushButton#clearLogBtn:hover {"
        "    background: #3a3a3a;"
        "    color: #ffffff;"
        "}"
        "QLabel#titleLabel {"
        "    color: #e0e0e0;"
        "    font-size: 13px;"
        "    font-weight: bold;"
        "}"
        "QLabel#countLabel {"
        "    color: #888;"
        "    font-size: 11px;"
        "}"
        "QTextEdit#logTextEdit {"
        "    background: #2a2a2a;"
        "    color: #d0d0d0;"
        "    border: none;"
        "    font-family: 'Consolas', 'Monaco', monospace;"
        "    font-size: 11px;"
        "    padding: 6px;"
        "}"
    );
}

} // namespace

EditorLogWidget::EditorLogWidget(QWidget* parent)
    : QWidget(parent),
      displayMode_(DisplayMode::EXPANDED),
      logPanel_(nullptr),
      headerFrame_(nullptr),
      toggleBtn_(nullptr),
      titleLabel_(nullptr),
      countLabel_(nullptr),
      clearBtn_(nullptr),
      logTextEdit_(nullptr) {
    applyPanelStyle();
    createControls();
}

EditorLogWidget::~EditorLogWidget() = default;

void EditorLogWidget::createControls() {
    QVBoxLayout* mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(4);

    // 日志面板容器
    logPanel_ = new QFrame(this);
    logPanel_->setObjectName("logPanel");
    QVBoxLayout* panelLayout = new QVBoxLayout(logPanel_);
    panelLayout->setContentsMargins(8, 6, 8, 8);
    panelLayout->setSpacing(4);

    // 标题栏
    headerFrame_ = new QFrame(logPanel_);
    headerFrame_->setObjectName("headerFrame");
    QHBoxLayout* headerLayout = new QHBoxLayout(headerFrame_);
    headerLayout->setContentsMargins(0, 0, 0, 0);
    headerLayout->setSpacing(8);

    // 折叠按钮
    toggleBtn_ = new QPushButton(headerFrame_);
    toggleBtn_->setObjectName("toggleBtn");
    toggleBtn_->setFixedSize(24, 24);
    toggleBtn_->setText(QStringLiteral("▼"));
    connect(toggleBtn_, &QPushButton::clicked, this, [this]() {
        if (displayMode_ == DisplayMode::EXPANDED) {
            setDisplayMode(DisplayMode::COLLAPSED);
        } else {
            setDisplayMode(DisplayMode::EXPANDED);
        }
    });

    // 标题
    titleLabel_ = new QLabel(headerFrame_);
    titleLabel_->setObjectName("titleLabel");
    titleLabel_->setText(QStringLiteral("操作日志"));

    // 日志计数
    countLabel_ = new QLabel(headerFrame_);
    countLabel_->setObjectName("countLabel");
    countLabel_->setText(QStringLiteral("0 条"));

    // 清空：只清日志视图，不影响地图文档/撤销栈。
    clearBtn_ = new QPushButton(QStringLiteral("清空"), headerFrame_);
    clearBtn_->setObjectName("clearLogBtn");
    clearBtn_->setCursor(Qt::PointingHandCursor);
    clearBtn_->setFocusPolicy(Qt::NoFocus);
    clearBtn_->setFixedHeight(22);
    connect(clearBtn_, &QPushButton::clicked, this, &EditorLogWidget::clearLog);

    headerLayout->addWidget(toggleBtn_);
    headerLayout->addWidget(titleLabel_);
    headerLayout->addStretch();
    headerLayout->addWidget(countLabel_);
    headerLayout->addWidget(clearBtn_);

    panelLayout->addWidget(headerFrame_);

    // 日志文本显示区：高度由宿主决定（独立工具仍由浮层限高），
    // 嵌入属性页时由页面设置最大高度，折叠时隐藏。
    logTextEdit_ = new QTextEdit(logPanel_);
    logTextEdit_->setObjectName("logTextEdit");
    logTextEdit_->setReadOnly(true);
    logTextEdit_->setMinimumHeight(96);
    logTextEdit_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    logTextEdit_->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);

    panelLayout->addWidget(logTextEdit_);

    mainLayout->addWidget(logPanel_);

    setDisplayMode(DisplayMode::EXPANDED);
}

void EditorLogWidget::setDisplayMode(DisplayMode mode) {
    if (displayMode_ == mode) return;  // 避免重复切换

    displayMode_ = mode;

    if (mode == DisplayMode::COLLAPSED) {
        toggleBtn_->setText(QStringLiteral("▶"));
        logTextEdit_->hide();
    } else {
        toggleBtn_->setText(QStringLiteral("▼"));
        logTextEdit_->show();
    }
    // 嵌入属性页时由父布局决定高度：折叠/展开后必须让父布局重新取 sizeHint。
    updateGeometry();

    emit displayModeChanged(mode);
    emit collapseStateChanged(mode == DisplayMode::COLLAPSED);
}

void EditorLogWidget::applyPanelStyle() {
    setStyleSheet(panelStyle(lightTheme_));
}

void EditorLogWidget::setLightTheme(bool light) {
    if (lightTheme_ == light) {
        return;
    }
    lightTheme_ = light;
    applyPanelStyle();
    updateLogDisplay();
}

void EditorLogWidget::setHeaderVisible(bool visible) {
    if (headerFrame_ != nullptr) {
        headerFrame_->setVisible(visible);
    }
}

void EditorLogWidget::setFilterText(const QString& text) {
    const QString normalized = text.trimmed();
    if (filterText_ == normalized) {
        return;
    }
    filterText_ = normalized;
    updateLogDisplay();
}

void EditorLogWidget::setOperationFilter(int operation) {
    if (operationFilter_ == operation) {
        return;
    }
    operationFilter_ = operation;
    updateLogDisplay();
}

void EditorLogWidget::setAutoScroll(bool enabled) {
    autoScroll_ = enabled;
}

bool EditorLogWidget::entryMatchesFilter(const LogEntry& entry) const {
    if (operationFilter_ >= 0 &&
        static_cast<int>(entry.operation) != operationFilter_) {
        return false;
    }
    if (filterText_.isEmpty()) {
        return true;
    }
    if (entry.description.contains(filterText_, Qt::CaseInsensitive) ||
        entry.details.contains(filterText_, Qt::CaseInsensitive) ||
        operationName(entry.operation).contains(filterText_, Qt::CaseInsensitive)) {
        return true;
    }
    return false;
}

void EditorLogWidget::log(ELogOperation operation,
                          const QString& description,
                          const QString& details,
                          int stationId,
                          int floor) {
    LogEntry entry;
    entry.timestamp = QDateTime::currentDateTime();
    entry.operation = operation;
    entry.description = description;
    entry.details = details;
    entry.stationId = stationId;
    entry.floor = floor;

    QMutexLocker locker(&mutex_);

    entries_.append(entry);

    // 限制最大条目数
    if (entries_.size() > MAX_LOG_ENTRIES) {
        entries_.removeFirst();
    }

    // UI 刷新与信号都放到锁外：持锁调用 setHtml()/emit 时，一旦有槽再记日志
    // 就会在非递归 QMutex 上自锁死，界面表现为整个窗口卡住。
    locker.unlock();
    updateLogDisplay();
    emit logAdded(entry);
}

// ==================== 辅助方法实现 ====================

QString EditorLogWidget::formatStationIdList(const std::vector<int>& stationIds, int maxDisplay) const {
    if (stationIds.empty()) return QString();

    QStringList idList;
    for (size_t i = 0; i < stationIds.size() && i < static_cast<size_t>(maxDisplay); ++i) {
        idList << QStringLiteral("站点%1").arg(stationIds[i]);
    }

    if (stationIds.size() <= static_cast<size_t>(maxDisplay)) {
        return idList.join(QStringLiteral("、"));
    }
    return idList.join(QStringLiteral("、")) + QStringLiteral("...等%1个").arg(stationIds.size());
}

QString EditorLogWidget::formatPathList(const std::vector<std::pair<int, int>>& paths, int maxDisplay) const {
    if (paths.empty()) return QString();

    QStringList pathList;
    for (size_t i = 0; i < paths.size() && i < static_cast<size_t>(maxDisplay); ++i) {
        pathList << QStringLiteral("站点%1->站点%2").arg(paths[i].first).arg(paths[i].second);
    }

    if (paths.size() <= static_cast<size_t>(maxDisplay)) {
        return pathList.join(QStringLiteral("、"));
    }
    return pathList.join(QStringLiteral("、")) + QStringLiteral("...等%1条").arg(paths.size());
}

QString EditorLogWidget::moveDirectionToString(EMoveDirection direction, double delta, bool isRotation) const {
    QString deltaStr = QString::number(std::abs(delta), 'f', 2);

    if (isRotation) {
        return QStringLiteral("旋转%1度").arg(deltaStr);
    }

    switch (direction) {
        case EMoveDirection::LEFT:
            return QStringLiteral("向左平移%1m").arg(deltaStr);
        case EMoveDirection::RIGHT:
            return QStringLiteral("向右平移%1m").arg(deltaStr);
        case EMoveDirection::UP:
            return QStringLiteral("向上平移%1m").arg(deltaStr);
        case EMoveDirection::DOWN:
            return QStringLiteral("向下平移%1m").arg(deltaStr);
        case EMoveDirection::FORWARD:
            return QStringLiteral("沿yaw正向平移%1m").arg(deltaStr);
        case EMoveDirection::BACKWARD:
            return QStringLiteral("沿yaw负向平移%1m").arg(deltaStr);
        case EMoveDirection::LEFT_YAW:
            return QStringLiteral("沿yaw左侧平移%1m").arg(deltaStr);
        case EMoveDirection::RIGHT_YAW:
            return QStringLiteral("沿yaw右侧平移%1m").arg(deltaStr);
        case EMoveDirection::Z_UP:
            return QStringLiteral("z轴抬升%1m").arg(deltaStr);
        case EMoveDirection::Z_DOWN:
            return QStringLiteral("z轴下降%1m").arg(deltaStr);
        default:
            return QStringLiteral("平移%1m").arg(deltaStr);
    }
}

// ==================== 新的符合用户格式的日志方法 ====================

void EditorLogWidget::logStationMove(const std::vector<int>& stationIds, EMoveDirection direction,
                                    double delta, bool isRotation) {
    if (stationIds.empty()) return;

    QMutexLocker locker(&mutex_);

    LogEntry entry;
    entry.timestamp = QDateTime::currentDateTime();
    entry.operation = ELogOperation::STATION_MOVE;
    entry.stationId = stationIds.front();

    // 格式：移动站点 [站点a、站点b、站点c]  向右平移0.5m
    QString stationList = formatStationIdList(stationIds);
    QString directionStr = moveDirectionToString(direction, delta, isRotation);

    entry.description = QStringLiteral("移动站点 [%1]  %2")
        .arg(stationList)
        .arg(directionStr);

    // 调试输出
    QLOG_INFO() << "[LOG] StationMove:" << entry.description;

    entries_.append(entry);

    if (entries_.size() > MAX_LOG_ENTRIES) {
        entries_.removeFirst();
    }

    // UI 刷新与信号都放到锁外：持锁调用 setHtml()/emit 时，一旦有槽再记日志
    // 就会在非递归 QMutex 上自锁死，界面表现为整个窗口卡住。
    locker.unlock();
    updateLogDisplay();
    emit logAdded(entry);
}

void EditorLogWidget::logStationMoveBatch(const std::vector<int>& stationIds,
                                        double deltaX, double deltaY, double deltaZ) {
    if (stationIds.empty()) return;

    QMutexLocker locker(&mutex_);

    LogEntry entry;
    entry.timestamp = QDateTime::currentDateTime();
    entry.operation = ELogOperation::STATION_MOVE;
    entry.stationId = stationIds.front();

    // 收集所有非零的移动方向
    QStringList moveList;
    if (std::abs(deltaX) > 0.001) {
        if (deltaX > 0) {
            moveList << QStringLiteral("向右平移%1m").arg(deltaX, 0, 'f', 2);
        } else {
            moveList << QStringLiteral("向左平移%1m").arg(-deltaX, 0, 'f', 2);
        }
    }
    if (std::abs(deltaY) > 0.001) {
        if (deltaY > 0) {
            moveList << QStringLiteral("向上平移%1m").arg(deltaY, 0, 'f', 2);
        } else {
            moveList << QStringLiteral("向下平移%1m").arg(-deltaY, 0, 'f', 2);
        }
    }
    if (std::abs(deltaZ) > 0.001) {
        if (deltaZ > 0) {
            moveList << QStringLiteral("z轴抬升%1m").arg(deltaZ, 0, 'f', 2);
        } else {
            moveList << QStringLiteral("z轴下降%1m").arg(-deltaZ, 0, 'f', 2);
        }
    }

    QString stationList = formatStationIdList(stationIds);
    QString moveStr = moveList.join(QStringLiteral("，"));

    // 格式：移动站点 [站点a、站点b]  向右平移0.5m，向上平移0.3m，z轴抬升0.1m
    entry.description = QStringLiteral("移动站点 [%1]  %2")
        .arg(stationList)
        .arg(moveStr);

    // 调试输出
    QLOG_INFO() << "[LOG] StationMoveBatch:" << entry.description;

    entries_.append(entry);

    if (entries_.size() > MAX_LOG_ENTRIES) {
        entries_.removeFirst();
    }

    // UI 刷新与信号都放到锁外：持锁调用 setHtml()/emit 时，一旦有槽再记日志
    // 就会在非递归 QMutex 上自锁死，界面表现为整个窗口卡住。
    locker.unlock();
    updateLogDisplay();
    emit logAdded(entry);
}

void EditorLogWidget::logStationRotateBatch(const std::vector<int>& stationIds, double deltaYaw) {
    if (stationIds.empty()) return;

    QMutexLocker locker(&mutex_);

    LogEntry entry;
    entry.timestamp = QDateTime::currentDateTime();
    entry.operation = ELogOperation::STATION_MOVE;  // 使用移动类型（日志颜色保持一致）
    entry.stationId = stationIds.front();

    // 角度转换为度显示
    double deltaYawDeg = deltaYaw * 180.0 / M_PI;
    QString stationList = formatStationIdList(stationIds);

    // 格式：旋转站点 [站点a、站点b]  顺时针 5°
    if (deltaYawDeg > 0) {
        entry.description = QStringLiteral("旋转站点 [%1]  顺时针 %2°")
            .arg(stationList)
            .arg(deltaYawDeg, 0, 'f', 1);
    } else {
        entry.description = QStringLiteral("旋转站点 [%1]  逆时针 %2°")
            .arg(stationList)
            .arg(-deltaYawDeg, 0, 'f', 1);
    }

    // 调试输出
    QLOG_INFO() << "[LOG] StationRotateBatch:" << entry.description;

    entries_.append(entry);

    if (entries_.size() > MAX_LOG_ENTRIES) {
        entries_.removeFirst();
    }

    // UI 刷新与信号都放到锁外：持锁调用 setHtml()/emit 时，一旦有槽再记日志
    // 就会在非递归 QMutex 上自锁死，界面表现为整个窗口卡住。
    locker.unlock();
    updateLogDisplay();
    emit logAdded(entry);
}

void EditorLogWidget::logStationGroupRotate(const std::vector<int>& stationIds, double deltaYaw) {
    if (stationIds.empty()) return;

    QMutexLocker locker(&mutex_);

    LogEntry entry;
    entry.timestamp = QDateTime::currentDateTime();
    entry.operation = ELogOperation::STATION_MOVE;  // 复用移动类型，保持日志颜色一致
    entry.stationId = stationIds.front();

    const double deltaYawDeg = deltaYaw * 180.0 / M_PI;
    const QString stationList = formatStationIdList(stationIds);

    // 方向用箭头表达，与命令 description() 一致（正 = 逆时针）
    QString angleText;
    if (std::abs(deltaYawDeg) < 1e-9) {
        angleText = QStringLiteral("0°");
    } else if (deltaYawDeg > 0) {
        angleText = QStringLiteral("↺ %1°").arg(deltaYawDeg, 0, 'f', 1);
    } else {
        angleText = QStringLiteral("↻ %1°").arg(-deltaYawDeg, 0, 'f', 1);
    }
    entry.description = QStringLiteral("整体旋转站点 [%1]  %2").arg(stationList).arg(angleText);

    QLOG_INFO() << "[LOG] StationGroupRotate:" << entry.description;

    entries_.append(entry);

    if (entries_.size() > MAX_LOG_ENTRIES) {
        entries_.removeFirst();
    }

    // UI 刷新与信号都放到锁外：持锁调用 setHtml()/emit 时，一旦有槽再记日志
    // 就会在非递归 QMutex 上自锁死，界面表现为整个窗口卡住。
    locker.unlock();
    updateLogDisplay();
    emit logAdded(entry);
}

void EditorLogWidget::logStationsDeletedBatch(const std::vector<int>& stationIds,
                                             const std::vector<std::pair<int, int>>& deletedPaths) {
    if (stationIds.empty()) return;

    QMutexLocker locker(&mutex_);

    LogEntry entry;
    entry.timestamp = QDateTime::currentDateTime();
    entry.operation = ELogOperation::STATION_DELETE;
    entry.stationId = stationIds.front();

    QString stationList = formatStationIdList(stationIds);

    // 格式：删除站点 [站点a、站点b、站点c]  删除路径 [站点a->站点b]
    entry.description = QStringLiteral("删除站点 [%1]").arg(stationList);

    if (!deletedPaths.empty()) {
        QString pathList = formatPathList(deletedPaths);
        entry.description += QStringLiteral("  删除路径 [%1]").arg(pathList);
        entry.details = QStringLiteral("删除%1个站点及%2条相关路径")
            .arg(stationIds.size())
            .arg(deletedPaths.size());
    } else {
        entry.details = QStringLiteral("删除%1个站点").arg(stationIds.size());
    }

    entries_.append(entry);

    if (entries_.size() > MAX_LOG_ENTRIES) {
        entries_.removeFirst();
    }

    // UI 刷新与信号都放到锁外：持锁调用 setHtml()/emit 时，一旦有槽再记日志
    // 就会在非递归 QMutex 上自锁死，界面表现为整个窗口卡住。
    locker.unlock();
    updateLogDisplay();
    emit logAdded(entry);
}

void EditorLogWidget::logRegionAddStations(const QString& regionName, const std::vector<int>& stationIds) {
    if (stationIds.empty()) return;

    QMutexLocker locker(&mutex_);

    LogEntry entry;
    entry.timestamp = QDateTime::currentDateTime();
    entry.operation = ELogOperation::REGION_ADD;
    entry.stationId = stationIds.front();

    QString stationList = formatStationIdList(stationIds);

    // 格式：AAA关联区域添加站点 [站点a、站点b]
    entry.description = QStringLiteral("%1关联区域添加站点 [%2]")
        .arg(regionName)
        .arg(stationList);

    entry.details = QStringLiteral("将%1个站点添加到区域 %2")
        .arg(stationIds.size())
        .arg(regionName);

    entries_.append(entry);

    if (entries_.size() > MAX_LOG_ENTRIES) {
        entries_.removeFirst();
    }

    // UI 刷新与信号都放到锁外：持锁调用 setHtml()/emit 时，一旦有槽再记日志
    // 就会在非递归 QMutex 上自锁死，界面表现为整个窗口卡住。
    locker.unlock();
    updateLogDisplay();
    emit logAdded(entry);
}

void EditorLogWidget::logRegionRemoveStations(const QString& regionName, const std::vector<int>& stationIds) {
    if (stationIds.empty()) return;

    QMutexLocker locker(&mutex_);

    LogEntry entry;
    entry.timestamp = QDateTime::currentDateTime();
    entry.operation = ELogOperation::REGION_DELETE;
    entry.stationId = stationIds.front();

    QString stationList = formatStationIdList(stationIds);

    // 格式：AAA关联区域删除站点 [站点a、站点b]
    entry.description = QStringLiteral("%1关联区域删除站点 [%2]")
        .arg(regionName)
        .arg(stationList);

    entry.details = QStringLiteral("从区域 %1 移除%2个站点")
        .arg(regionName)
        .arg(stationIds.size());

    entries_.append(entry);

    if (entries_.size() > MAX_LOG_ENTRIES) {
        entries_.removeFirst();
    }

    // UI 刷新与信号都放到锁外：持锁调用 setHtml()/emit 时，一旦有槽再记日志
    // 就会在非递归 QMutex 上自锁死，界面表现为整个窗口卡住。
    locker.unlock();
    updateLogDisplay();
    emit logAdded(entry);
}

void EditorLogWidget::logRegionCreateAndAddStations(const QString& regionName, const std::vector<int>& stationIds) {
    if (stationIds.empty()) return;

    QMutexLocker locker(&mutex_);

    LogEntry entry;
    entry.timestamp = QDateTime::currentDateTime();
    entry.operation = ELogOperation::REGION_CREATE_ADD;
    entry.stationId = stationIds.front();

    QString stationList = formatStationIdList(stationIds);

    // 格式：创建AAA关联区域并添加站点 [站点a、站点b]
    entry.description = QStringLiteral("创建%1关联区域并添加站点 [%2]")
        .arg(regionName)
        .arg(stationList);

    entry.details = QStringLiteral("新建区域 %1 并添加%2个站点")
        .arg(regionName)
        .arg(stationIds.size());

    entries_.append(entry);

    if (entries_.size() > MAX_LOG_ENTRIES) {
        entries_.removeFirst();
    }

    // UI 刷新与信号都放到锁外：持锁调用 setHtml()/emit 时，一旦有槽再记日志
    // 就会在非递归 QMutex 上自锁死，界面表现为整个窗口卡住。
    locker.unlock();
    updateLogDisplay();
    emit logAdded(entry);
}

void EditorLogWidget::logStationAttributeChange(int stationId, ELogOperation operation,
                                              const QString& attributeName, const QString& details) {
    QMutexLocker locker(&mutex_);

    LogEntry entry;
    entry.timestamp = QDateTime::currentDateTime();
    entry.operation = operation;
    entry.stationId = stationId;

    QString actionStr;
    switch (operation) {
        case ELogOperation::ATTRIBUTE_ADD:
            actionStr = QStringLiteral("增加");
            break;
        case ELogOperation::ATTRIBUTE_DELETE:
            actionStr = QStringLiteral("删除");
            break;
        case ELogOperation::ATTRIBUTE_MODIFY:
            actionStr = QStringLiteral("修改");
            break;
        default:
            actionStr = QStringLiteral("操作");
            break;
    }

    // 格式：站点a 增加 库位属性  具体属性
    entry.description = QStringLiteral("站点%1 %2 %3")
        .arg(stationId)
        .arg(actionStr)
        .arg(attributeName);

    if (!details.isEmpty()) {
        entry.description += QStringLiteral("  %1").arg(details);
        entry.details = details;
    }

    entries_.append(entry);

    if (entries_.size() > MAX_LOG_ENTRIES) {
        entries_.removeFirst();
    }

    // UI 刷新与信号都放到锁外：持锁调用 setHtml()/emit 时，一旦有槽再记日志
    // 就会在非递归 QMutex 上自锁死，界面表现为整个窗口卡住。
    locker.unlock();
    updateLogDisplay();
    emit logAdded(entry);
}

void EditorLogWidget::logStationAttributeChangeBatch(const std::vector<int>& stationIds,
                                                    ELogOperation operation,
                                                    const QString& attributeName) {
    if (stationIds.empty()) return;

    QMutexLocker locker(&mutex_);

    LogEntry entry;
    entry.timestamp = QDateTime::currentDateTime();
    entry.operation = operation;
    entry.stationId = stationIds.front();

    QString actionStr;
    switch (operation) {
        case ELogOperation::ATTRIBUTE_ADD:
            actionStr = QStringLiteral("增加");
            break;
        case ELogOperation::ATTRIBUTE_DELETE:
            actionStr = QStringLiteral("删除");
            break;
        case ELogOperation::ATTRIBUTE_MODIFY:
            actionStr = QStringLiteral("修改");
            break;
        default:
            actionStr = QStringLiteral("操作");
            break;
    }

    QString stationList = formatStationIdList(stationIds);

    // 格式：批量站点 [站点a、站点b] 增加 库位属性
    if (stationIds.size() == 1) {
        entry.description = QStringLiteral("站点%1 %2 %3")
            .arg(stationIds[0])
            .arg(actionStr)
            .arg(attributeName);
    } else {
        entry.description = QStringLiteral("批量站点 [%1] %2 %3")
            .arg(stationList)
            .arg(actionStr)
            .arg(attributeName);
    }

    entry.details = QStringLiteral("%1个站点%2%3")
        .arg(stationIds.size())
        .arg(actionStr)
        .arg(attributeName);

    entries_.append(entry);

    if (entries_.size() > MAX_LOG_ENTRIES) {
        entries_.removeFirst();
    }

    // UI 刷新与信号都放到锁外：持锁调用 setHtml()/emit 时，一旦有槽再记日志
    // 就会在非递归 QMutex 上自锁死，界面表现为整个窗口卡住。
    locker.unlock();
    updateLogDisplay();
    emit logAdded(entry);
}

void EditorLogWidget::logStationAdded(int stationId, int floor, double x, double y) {
    log(ELogOperation::STATION_ADD,
        QStringLiteral("添加站点 站点%1").arg(stationId),
        QStringLiteral("楼层: %1, 位置: (%.2f, %.2f)").arg(floor).arg(x).arg(y),
        stationId, floor);
}

void EditorLogWidget::logStationDeleted(int stationId) {
    log(ELogOperation::STATION_DELETE,
        QStringLiteral("删除站点 站点%1").arg(stationId),
        QStringLiteral("站点及其相关路径已被删除"),
        stationId);
}

void EditorLogWidget::logStationsDeleted(const std::vector<int>& stationIds) {
    logStationsDeleted(stationIds, 0);
}

void EditorLogWidget::logStationsDeleted(const std::vector<int>& stationIds, int relatedPathCount) {
    if (stationIds.empty()) return;

    // 一次触发按一次记录，合并所有要删除的站点ID
    QMutexLocker locker(&mutex_);

    LogEntry entry;
    entry.timestamp = QDateTime::currentDateTime();
    entry.operation = ELogOperation::STATION_DELETE;

    // 构建合并的描述
    if (stationIds.size() == 1) {
        entry.description = QStringLiteral("删除站点 站点%1").arg(stationIds[0]);
    } else {
        // 构建站点列表
        QStringList stationList;
        for (size_t i = 0; i < stationIds.size() && i < 5; ++i) {
            stationList << QStringLiteral("站点%1").arg(stationIds[i]);
        }
        QString stationStr = stationList.join(QStringLiteral("、"));
        if (stationIds.size() > 5) {
            stationStr += QStringLiteral("...等%1个").arg(stationIds.size());
        }
        entry.description = QStringLiteral("删除站点 [%1]").arg(stationStr);
    }

    // 构建详细信息
    if (relatedPathCount > 0) {
        entry.details = QStringLiteral("共 %1 个站点及 %2 条相关路径已被删除").arg(stationIds.size()).arg(relatedPathCount);
    } else {
        entry.details = QStringLiteral("共 %1 个站点及其相关路径已被删除").arg(stationIds.size());
    }
    entry.stationId = stationIds.front();  // 记录第一个站点ID
    entry.floor = -1;

    entries_.append(entry);

    // 限制最大条目数
    if (entries_.size() > MAX_LOG_ENTRIES) {
        entries_.removeFirst();
    }

    // UI 刷新与信号都放到锁外：持锁调用 setHtml()/emit 时，一旦有槽再记日志
    // 就会在非递归 QMutex 上自锁死，界面表现为整个窗口卡住。
    locker.unlock();
    updateLogDisplay();
    emit logAdded(entry);
}

void EditorLogWidget::logStationMoved(int stationId, double oldX, double oldY, double newX, double newY) {
    log(ELogOperation::STATION_MOVE,
        QStringLiteral("移动站点 站点%1").arg(stationId),
        QStringLiteral("从 (%.2f, %.2f) 移动到 (%.2f, %.2f)").arg(oldX).arg(oldY).arg(newX).arg(newY),
        stationId);
}

void EditorLogWidget::logStationPropertyChanged(int stationId, const QString& propertyName) {
    log(ELogOperation::STATION_MODIFY,
        QStringLiteral("站点%1 修改属性 %2").arg(stationId).arg(propertyName),
        QString(),
        stationId);
}

void EditorLogWidget::logStationFloorChanged(int stationId, int oldFloor, int newFloor) {
    log(ELogOperation::STATION_FLOOR_CHANGE,
        QStringLiteral("站点%1 修改楼层").arg(stationId),
        QStringLiteral("从 %1楼 移动到 %2楼").arg(oldFloor).arg(newFloor),
        stationId);
}

void EditorLogWidget::logStationModified(int stationId) {
    log(ELogOperation::STATION_MODIFY,
        QStringLiteral("站点%1 修改属性").arg(stationId),
        QString(),
        stationId);
}

void EditorLogWidget::logPathAdded(int fromId, int toId) {
    log(ELogOperation::PATH_ADD,
        QStringLiteral("添加路径 [站点%1->站点%2]").arg(fromId).arg(toId),
        QStringLiteral("站点 %1 到站点 %2 的路径已添加").arg(fromId).arg(toId),
        fromId);
}

void EditorLogWidget::logPathDeleted(int fromId, int toId) {
    log(ELogOperation::PATH_DELETE,
        QStringLiteral("删除路径 [站点%1->站点%2]").arg(fromId).arg(toId),
        QStringLiteral("站点 %1 到站点 %2 的路径已删除").arg(fromId).arg(toId),
        fromId);
}

void EditorLogWidget::logPathModified(int fromId, int toId, const QString& propertyName) {
    log(ELogOperation::PATH_MODIFY,
        QStringLiteral("修改路径 [站点%1->站点%2]").arg(fromId).arg(toId),
        QStringLiteral("%1").arg(propertyName),
        fromId);
}

void EditorLogWidget::logRegionOperation(ELogOperation op, int stationId, int regionId) {
    if (op == ELogOperation::REGION_ADD) {
        log(ELogOperation::REGION_ADD,
            QStringLiteral("添加区域 站点%1").arg(stationId),
            QStringLiteral("站点 %1 已关联到区域 %2").arg(stationId).arg(regionId),
            stationId);
    } else if (op == ELogOperation::REGION_DELETE) {
        log(ELogOperation::REGION_DELETE,
            QStringLiteral("从区域 %1 移除站点 站点%2").arg(regionId).arg(stationId),
            QStringLiteral("站点 %1 已从区域 %2 移除").arg(stationId).arg(regionId),
            stationId);
    }
}

void EditorLogWidget::logActionOperation(ELogOperation op, int stationId, const QString& actionType) {
    if (op == ELogOperation::ACTION_ADD) {
        log(ELogOperation::ACTION_ADD,
            QStringLiteral("站点%1 增加 动作属性").arg(stationId),
            QStringLiteral("动作类型: %1").arg(actionType),
            stationId);
    } else if (op == ELogOperation::ACTION_DELETE) {
        log(ELogOperation::ACTION_DELETE,
            QStringLiteral("站点%1 删除 动作属性").arg(stationId),
            QStringLiteral("动作类型: %1").arg(actionType),
            stationId);
    }
}

void EditorLogWidget::logMapSaved(const QString& path) {
    log(ELogOperation::MAP_SAVE,
        QStringLiteral("保存地图"),
        QStringLiteral("保存到: %1").arg(path),
        -1, -1);
}

void EditorLogWidget::logMapLoaded(const QString& mapName, int stationCount, int pathCount) {
    log(ELogOperation::MAP_LOAD,
        QStringLiteral("加载地图: %1").arg(mapName),
        QStringLiteral("包含 %1 个站点, %2 条路径").arg(stationCount).arg(pathCount),
        -1, -1);
}

void EditorLogWidget::logCurvePathCreated(int startStationId, int endStationId,
                                      const std::vector<int>& createdStationIds,
                                      int deletedPathCount, int createdPathCount) {
    QStringList details;
    details << QStringLiteral("创建 %1 个站点").arg(createdStationIds.size());
    details << QStringLiteral("删除 %1 条路径").arg(deletedPathCount);
    details << QStringLiteral("创建 %1 条路径").arg(createdPathCount);

    // 如果有创建的站点ID，显示前5个
    if (!createdStationIds.empty()) {
        QStringList idList;
        int maxShow = std::min(5, (int)createdStationIds.size());
        for (int i = 0; i < maxShow; ++i) {
            idList << QString::number(createdStationIds[i]);
        }
        if (createdStationIds.size() > 5) {
            idList << "...";
        }
        details << QStringLiteral("站点: [%1]").arg(idList.join(", "));
    }

    log(ELogOperation::CURVE_PATH_ADD,
        QStringLiteral("创建曲线路径 [站点%1→站点%2]").arg(startStationId).arg(endStationId),
        details.join(" | "),
        -1, -1);
}

void EditorLogWidget::clearLog() {
    {
        QMutexLocker locker(&mutex_);
        entries_.clear();
    }
    updateLogDisplay();
    emit logCleared();
}

QVector<LogEntry> EditorLogWidget::logEntries() const {
    QMutexLocker locker(&mutex_);
    return entries_;
}

QString EditorLogWidget::exportText() const {
    const QVector<LogEntry> snapshot = logEntries();
    QStringList lines;
    for (const LogEntry& entry : snapshot) {
        const QString stamp = entry.timestamp.isValid()
                                  ? entry.timestamp.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))
                                  : QStringLiteral("-");
        QStringList descriptionLines = entry.description.split(QLatin1Char('\n'));
        for (QString& line : descriptionLines) {
            if (line.endsWith(QLatin1Char('\r'))) {
                line.chop(1);
            }
        }
        lines.append(QStringLiteral("[%1] [%2] %3")
                         .arg(stamp, operationName(entry.operation),
                              descriptionLines.join(QStringLiteral("\n    "))));
        if (!entry.details.isEmpty()) {
            QStringList detailLines = entry.details.split(QLatin1Char('\n'));
            for (QString& line : detailLines) {
                if (line.endsWith(QLatin1Char('\r'))) {
                    line.chop(1);
                }
                lines.append(QStringLiteral("    ") + line);
            }
        }
    }
    return lines.join(QLatin1Char('\n'));
}

void EditorLogWidget::updateLogDisplay() {
    // HTML 不再写死字体；正文默认字体取控件当前字体（默认是面板样式里的
    // monospace 11px，ant_ui 配了字体时则是统一后的字体）。
    if (logTextEdit_ != nullptr) {
        logTextEdit_->document()->setDefaultFont(logTextEdit_->font());
    }
    QString html;
    // 字体不在这里写死：控件字体可能被 ant_ui 的 display.json 字体配置统一覆盖，
    // HTML 内联 font-size/font-family 会压过控件字体，导致日志内容条目不跟随。
    html += lightTheme_
                ? QStringLiteral("<html><body style='background-color:transparent; color:#35475a;'>")
                : QStringLiteral("<html><body style='background-color:#2a2a2a; color:#d0d0d0;'>");

    int visibleCount = 0;
    for (int i = 0; i < entries_.size(); ++i) {
        const LogEntry& entry = entries_[i];
        if (!entryMatchesFilter(entry)) {
            continue;
        }
        ++visibleCount;

        const QString timeStr = formatTimestamp(entry.timestamp);
        const QString color = operationToColor(entry.operation);
        const QString descStr = entry.description.toHtmlEscaped();
        QString detailsInfo;
        if (!entry.details.isEmpty()) {
            QString escapedDetails = entry.details.toHtmlEscaped();
            escapedDetails.replace(QLatin1Char('\n'), QStringLiteral("<br/>"));
            detailsInfo = lightTheme_
                              ? QStringLiteral("<div style='color:#7a8795; margin-top:2px;'>%1</div>")
                                    .arg(escapedDetails)
                              : QStringLiteral("  <span style='color:#888;'>%1</span>")
                                    .arg(escapedDetails);
        }

        if (lightTheme_) {
            html += QStringLiteral(
                "<div style='margin:4px 0; padding:6px 8px; background-color:#f7f9fc;"
                " border-left:3px solid %1;'>"
                "<span style='color:#8a96a3;'>%2</span> "
                "<span style='color:%1; font-weight:600;'>[%3]</span> "
                "<span style='color:#27384a;'>%4</span>"
                "%5</div>"
            ).arg(color, timeStr, operationName(entry.operation), descStr, detailsInfo);
        } else {
            html += QStringLiteral(
                "<div style='margin:2px 0; padding:2px 4px; border-left:3px solid %1;'>"
                "<span style='color:#666;'>%2</span> "
                "<span style='color:%1;'>[%3]</span> "
                "<span style='color:#d0d0d0;'>%4</span>"
                "%5</div>"
            ).arg(color, timeStr, operationName(entry.operation), descStr, detailsInfo);
        }
    }

    if (lightTheme_ && visibleCount == 0) {
        const QString hint = entries_.isEmpty() ? QStringLiteral("暂无操作日志")
                                                : QStringLiteral("没有匹配的日志");
        html += QStringLiteral(
            "<div align='center' style='color:#9aa7b4; padding:28px 0;'>%1</div>"
        ).arg(hint);
    }
    html += QStringLiteral("</body></html>");

    if (logTextEdit_ != nullptr) {
        QScrollBar* scrollBar = logTextEdit_->verticalScrollBar();
        const int previousScroll = scrollBar != nullptr ? scrollBar->value() : 0;
        logTextEdit_->setHtml(html);
        if (scrollBar != nullptr) {
            if (autoScroll_) {
                scrollBar->setValue(scrollBar->maximum());
            } else {
                scrollBar->setValue(qMin(previousScroll, scrollBar->maximum()));
            }
        }
    }

    // 更新计数：无过滤时与旧版一致显示总条数；有过滤时显示 可见/总数。
    visibleLogCount_ = visibleCount;
    if (countLabel_ != nullptr) {
        if (filterText_.isEmpty() && operationFilter_ < 0) {
            countLabel_->setText(QStringLiteral("%1 条").arg(entries_.size()));
        } else {
            countLabel_->setText(QStringLiteral("%1 / %2 条")
                                     .arg(visibleCount)
                                     .arg(entries_.size()));
        }
    }
}

QString EditorLogWidget::formatTimestamp(const QDateTime& dt) const {
    return dt.toString(QStringLiteral("hh:mm:ss"));
}

QString EditorLogWidget::operationName(ELogOperation op) {
    switch (op) {
        case ELogOperation::STATION_ADD:       return QStringLiteral("添加站点");
        case ELogOperation::STATION_DELETE:    return QStringLiteral("删除站点");
        case ELogOperation::STATION_MOVE:      return QStringLiteral("移动站点");
        case ELogOperation::STATION_MODIFY:    return QStringLiteral("修改属性");
        case ELogOperation::STATION_FLOOR_CHANGE: return QStringLiteral("修改楼层");
        case ELogOperation::STATION_POSE_CHANGE:  return QStringLiteral("修改位姿");
        case ELogOperation::PATH_ADD:          return QStringLiteral("添加路径");
        case ELogOperation::PATH_DELETE:       return QStringLiteral("删除路径");
        case ELogOperation::PATH_MODIFY:       return QStringLiteral("修改路径");
        case ELogOperation::REGION_ADD:        return QStringLiteral("添加区域");
        case ELogOperation::REGION_DELETE:     return QStringLiteral("删除区域");
        case ELogOperation::REGION_LINK:       return QStringLiteral("关联区域");
        case ELogOperation::REGION_CREATE_ADD: return QStringLiteral("创建区域");
        case ELogOperation::ACTION_ADD:        return QStringLiteral("添加动作");
        case ELogOperation::ACTION_DELETE:     return QStringLiteral("删除动作");
        case ELogOperation::CARPORT_SET:       return QStringLiteral("设置库位");
        case ELogOperation::CARPORT_REMOVE:    return QStringLiteral("移除库位");
        case ELogOperation::CHARGE_SET:        return QStringLiteral("设置充电");
        case ELogOperation::CHARGE_REMOVE:    return QStringLiteral("移除充电");
        case ELogOperation::ATTRIBUTE_ADD:     return QStringLiteral("添加属性");
        case ELogOperation::ATTRIBUTE_DELETE:   return QStringLiteral("删除属性");
        case ELogOperation::ATTRIBUTE_MODIFY:  return QStringLiteral("修改属性");
        case ELogOperation::MAP_SAVE:          return QStringLiteral("保存地图");
        case ELogOperation::MAP_LOAD:          return QStringLiteral("加载地图");
        case ELogOperation::CURVE_PATH_ADD:    return QStringLiteral("创建曲线路径");
        default:                              return QStringLiteral("其他操作");
    }
}

QString EditorLogWidget::operationToColor(ELogOperation op) const {
    if (lightTheme_) {
        // 浅色底上的深色版本：对比度足够，颜色语义与深色主题保持一致。
        switch (op) {
            case ELogOperation::STATION_ADD:       return QStringLiteral("#2e7d32");
            case ELogOperation::STATION_DELETE:    return QStringLiteral("#c62828");
            case ELogOperation::STATION_MOVE:      return QStringLiteral("#1565c0");
            case ELogOperation::STATION_MODIFY:    return QStringLiteral("#e65100");
            case ELogOperation::STATION_FLOOR_CHANGE: return QStringLiteral("#6a1b9a");
            case ELogOperation::STATION_POSE_CHANGE:  return QStringLiteral("#00838f");
            case ELogOperation::PATH_ADD:          return QStringLiteral("#558b2f");
            case ELogOperation::PATH_DELETE:       return QStringLiteral("#ad1457");
            case ELogOperation::PATH_MODIFY:       return QStringLiteral("#bf360c");
            case ELogOperation::REGION_ADD:        return QStringLiteral("#00695c");
            case ELogOperation::REGION_DELETE:     return QStringLiteral("#5d4037");
            case ELogOperation::REGION_LINK:       return QStringLiteral("#455a64");
            case ELogOperation::REGION_CREATE_ADD: return QStringLiteral("#00838f");
            case ELogOperation::ACTION_ADD:        return QStringLiteral("#827717");
            case ELogOperation::ACTION_DELETE:     return QStringLiteral("#c62828");
            case ELogOperation::CARPORT_SET:       return QStringLiteral("#0277bd");
            case ELogOperation::CARPORT_REMOVE:    return QStringLiteral("#757575");
            case ELogOperation::CHARGE_SET:        return QStringLiteral("#a67c00");
            case ELogOperation::CHARGE_REMOVE:     return QStringLiteral("#757575");
            case ELogOperation::ATTRIBUTE_ADD:     return QStringLiteral("#2e7d32");
            case ELogOperation::ATTRIBUTE_DELETE:   return QStringLiteral("#c62828");
            case ELogOperation::ATTRIBUTE_MODIFY:  return QStringLiteral("#e65100");
            case ELogOperation::MAP_SAVE:          return QStringLiteral("#2e7d32");
            case ELogOperation::MAP_LOAD:          return QStringLiteral("#1565c0");
            case ELogOperation::CURVE_PATH_ADD:    return QStringLiteral("#6a1b9a");
            default:                               return QStringLiteral("#607d8b");
        }
    }
    switch (op) {
        case ELogOperation::STATION_ADD:       return QStringLiteral("#4CAF50");  // 绿色
        case ELogOperation::STATION_DELETE:    return QStringLiteral("#f44336");  // 红色
        case ELogOperation::STATION_MOVE:      return QStringLiteral("#2196F3");  // 蓝色
        case ELogOperation::STATION_MODIFY:    return QStringLiteral("#ff9800");  // 橙色
        case ELogOperation::STATION_FLOOR_CHANGE: return QStringLiteral("#9C27B0"); // 紫色
        case ELogOperation::STATION_POSE_CHANGE:  return QStringLiteral("#00BCD4"); // 青色
        case ELogOperation::PATH_ADD:          return QStringLiteral("#8BC34A");  // 浅绿
        case ELogOperation::PATH_DELETE:       return QStringLiteral("#e91e63");  // 粉红
        case ELogOperation::PATH_MODIFY:       return QStringLiteral("#FF5722");  // 深橙
        case ELogOperation::REGION_ADD:        return QStringLiteral("#009688");  // 蓝绿
        case ELogOperation::REGION_DELETE:     return QStringLiteral("#795548");  // 棕色
        case ELogOperation::REGION_LINK:       return QStringLiteral("#607D8B");  // 灰蓝
        case ELogOperation::REGION_CREATE_ADD: return QStringLiteral("#00BCD4");  // 青色
        case ELogOperation::ACTION_ADD:        return QStringLiteral("#CDDC39");  // 黄绿
        case ELogOperation::ACTION_DELETE:     return QStringLiteral("#F44336");  // 红色
        case ELogOperation::CARPORT_SET:       return QStringLiteral("#03A9F4");  // 浅蓝
        case ELogOperation::CARPORT_REMOVE:    return QStringLiteral("#9E9E9E");  // 灰色
        case ELogOperation::CHARGE_SET:        return QStringLiteral("#FFEB3B");  // 黄色
        case ELogOperation::CHARGE_REMOVE:     return QStringLiteral("#9E9E9E");  // 灰色
        case ELogOperation::ATTRIBUTE_ADD:     return QStringLiteral("#4CAF50");  // 绿色
        case ELogOperation::ATTRIBUTE_DELETE:   return QStringLiteral("#f44336");  // 红色
        case ELogOperation::ATTRIBUTE_MODIFY:  return QStringLiteral("#ff9800");  // 橙色
        case ELogOperation::MAP_SAVE:          return QStringLiteral("#4CAF50");  // 绿色
        case ELogOperation::MAP_LOAD:          return QStringLiteral("#2196F3");  // 蓝色
        case ELogOperation::CURVE_PATH_ADD:   return QStringLiteral("#9C27B0");  // 紫色
        default:                               return QStringLiteral("#9E9E9E");  // 灰色
    }
}

} // namespace forklift_nav

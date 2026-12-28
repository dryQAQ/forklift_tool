/**
 * @file curve_path_panel.cpp
 * @brief 曲线路径编辑浮动面板实现
 */

#include "forklift_nav_deploy/ui/curve_path_panel.h"
#include "forklift_nav_deploy/manager/map_manager.h"
#include "forklift_nav_deploy/ui/layout/rviz_marker_publisher.h"
#include "forklift_nav_deploy/ui/operation_command.h"
#include "forklift_nav_deploy/core/station.h"
#include "forklift_nav_deploy/utils/logger.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QPointF>
#include <QLineF>
#include <QHideEvent>
#include <QtMath>
#include <QMouseEvent>
#include <QApplication>
#include <limits>
#include <algorithm>
#include <unordered_map>
#include <unordered_set>
#include <cmath>

namespace forklift_nav {

// ============================================================================
// CurvePathPanel 实现
// ============================================================================

CurvePathPanel::CurvePathPanel(QWidget* parent)
    : QFrame(parent),
      mapManager_(nullptr),
      operationManager_(nullptr),
      markerPublisher_(nullptr),
      currentFloor_(1),
      endpointsValid_(false),
      isDragging_(false),
      dragStartPos_(0, 0),
      windowStartPos_(0, 0),
      previewDirty_(false) {

    setupUi();

    // 初始化节流定时器（限制预览更新频率为5Hz）
    previewThrottleTimer_ = new QTimer(this);
    previewThrottleTimer_->setSingleShot(true);
    connect(previewThrottleTimer_, &QTimer::timeout, this, [this]() {
        if (previewDirty_) {
            previewDirty_ = false;
            publishPreviewMarkers();
        }
    });

    // 设置窗口属性 - 使用Tool窗口可以实现透明背景和移动
    setWindowFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    setAttribute(Qt::WA_TranslucentBackground, false);
    setFixedWidth(290);

    // 默认隐藏
    hide();
}

void CurvePathPanel::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        // 如果点击的是标题栏区域，开始拖拽
        if (event->y() <= TITLE_BAR_HEIGHT) {
            isDragging_ = true;
            dragStartPos_ = event->globalPos();
            windowStartPos_ = pos();
            event->accept();
            return;
        }
    }
    QFrame::mousePressEvent(event);
}

void CurvePathPanel::mouseMoveEvent(QMouseEvent* event) {
    if (isDragging_ && (event->buttons() & Qt::LeftButton)) {
        // 计算偏移量并移动窗口
        QPoint delta = event->globalPos() - dragStartPos_;
        move(windowStartPos_ + delta);
        event->accept();
        return;
    }
    QFrame::mouseMoveEvent(event);
}

void CurvePathPanel::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        if (isDragging_) {
            isDragging_ = false;
            event->accept();
            return;
        }
    }
    QFrame::mouseReleaseEvent(event);
}

void CurvePathPanel::hideEvent(QHideEvent* event) {
    // 停止节流定时器
    previewThrottleTimer_->stop();
    previewDirty_ = false;

    QFrame::hideEvent(event);
}

void CurvePathPanel::setupUi() {
    // 样式设置
    setStyleSheet(QStringLiteral(
        "CurvePathPanel, QFrame {"
        "  background: rgba(48, 48, 48, 0.98);"
        "  border: 1px solid #666666;"
        "  border-radius: 6px;"
        "}"
        "QLabel#titleBar { color: #ffffff; font-weight: bold; font-size: 13px; background: #2a2a2a; border-radius: 6px 6px 0px 0px; padding: 8px; }"
        "QLabel#title { color: #ffffff; font-weight: bold; font-size: 14px; }"
        "QLabel { color: #e0e0e0; font-size: 12px; }"
        "QSpinBox, QDoubleSpinBox {"
        "  color: white; background: #383838; border: 1px solid #555;"
        "  border-radius: 3px; padding: 3px 6px; font-size: 12px; min-height: 22px;"
        "}"
        "QRadioButton { color: #e0e0e0; font-size: 12px; }"
        "QPushButton {"
        "  color: white; background: #404040; border: 1px solid #666;"
        "  border-radius: 3px; padding: 5px 10px; font-size: 12px; min-height: 26px;"
        "}"
        "QPushButton:hover { background: #505050; }"
        "QPushButton:pressed { background: #303030; }"
        "QPushButton#confirmBtn { background: #4a90d9; border-color: #3a7bc8; }"
        "QPushButton#confirmBtn:hover { background: #5a9ee8; }"
        "QPushButton#cancelBtn { background: #505050; }"
        "QGroupBox { color: #cccccc; font-size: 12px; border: 1px solid #555; border-radius: 4px; margin-top: 8px; padding-top: 8px; }"
        "QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 3px; }"));

    QVBoxLayout* mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(0);

    // 标题栏（可拖拽区域）
    QWidget* titleBar = new QWidget(this);
    titleBar->setObjectName(QStringLiteral("titleBar"));
    titleBar->setFixedHeight(40);
    titleBar->setCursor(Qt::SizeAllCursor);

    QHBoxLayout* titleLayout = new QHBoxLayout(titleBar);
    titleLayout->setContentsMargins(12, 0, 12, 0);

    QLabel* titleIcon = new QLabel(QStringLiteral("〰"), titleBar);
    titleIcon->setStyleSheet(QStringLiteral("color: #4a90d9; font-size: 16px;"));
    titleLayout->addWidget(titleIcon);

    titleLabel_ = new QLabel(QStringLiteral("曲线路径编辑"), titleBar);
    titleLabel_->setObjectName(QStringLiteral("title"));
    titleLayout->addWidget(titleLabel_);

    QLabel* dragHint = new QLabel(QStringLiteral("拖动移动面板"), titleBar);
    dragHint->setStyleSheet(QStringLiteral("color: #888888; font-size: 10px;"));
    titleLayout->addWidget(dragHint, 0, Qt::AlignRight);

    mainLayout->addWidget(titleBar);

    // 内容区域
    QWidget* contentWidget = new QWidget(this);
    QVBoxLayout* contentLayout = new QVBoxLayout(contentWidget);
    contentLayout->setContentsMargins(15, 15, 15, 15);
    contentLayout->setSpacing(10);

    // ===== 站点选择区域 =====
    QGroupBox* stationGroup = new QGroupBox(QStringLiteral("站点选择"), this);
    QGridLayout* stationLayout = new QGridLayout(stationGroup);
    const QString stationIdSpinBoxStyle = QStringLiteral(
        "QSpinBox { color: #f5f7fa; background-color: #30353b; "
        "border: 1px solid #69727d; border-radius: 3px; padding: 3px 22px 3px 7px; }"
        "QSpinBox:focus { border-color: #4a90d9; }"
        "QSpinBox:disabled { color: #9aa4af; background-color: #252a30; }"
        "QSpinBox QLineEdit { color: #f5f7fa; background-color: #30353b; }"
        "QSpinBox::up-button, QSpinBox::down-button { background-color: #444b53; "
        "border-left: 1px solid #69727d; width: 18px; }"
        "QSpinBox::up-button:hover, QSpinBox::down-button:hover { background-color: #56616d; }");

    stationLayout->addWidget(new QLabel(QStringLiteral("起点站点ID:")), 0, 0);
    startStationIdBox_ = new QSpinBox(this);
    startStationIdBox_->setRange(0, 9999);
    startStationIdBox_->setValue(0);
    startStationIdBox_->setStyleSheet(stationIdSpinBoxStyle);
    connect(startStationIdBox_, QOverload<int>::of(&QSpinBox::valueChanged),
            this, &CurvePathPanel::onStartStationIdChanged);
    stationLayout->addWidget(startStationIdBox_, 0, 1);

    stationLayout->addWidget(new QLabel(QStringLiteral("终点站点ID:")), 0, 2);
    endStationIdBox_ = new QSpinBox(this);
    endStationIdBox_->setRange(0, 9999);
    endStationIdBox_->setValue(5);
    endStationIdBox_->setStyleSheet(stationIdSpinBoxStyle);
    connect(endStationIdBox_, QOverload<int>::of(&QSpinBox::valueChanged),
            this, &CurvePathPanel::onEndStationIdChanged);
    stationLayout->addWidget(endStationIdBox_, 0, 3);

    contentLayout->addWidget(stationGroup);

    // ===== 控制点参数区域 =====
    QGroupBox* cpGroup = new QGroupBox(QStringLiteral("控制点 (Ctrl+左键拖拽)"), this);
    QGridLayout* cpLayout = new QGridLayout(cpGroup);

    cpLayout->addWidget(new QLabel(QStringLiteral("控制点1:")), 0, 0);
    cpLayout->addWidget(new QLabel(QStringLiteral("X:")), 0, 1);
    cp1XSpinBox_ = new QDoubleSpinBox(this);
    cp1XSpinBox_->setRange(-1000, 1000);
    cp1XSpinBox_->setDecimals(3);
    cp1XSpinBox_->setSingleStep(0.1);
    connect(cp1XSpinBox_, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &CurvePathPanel::onControlPoint1XChanged);
    cpLayout->addWidget(cp1XSpinBox_, 0, 2);

    cpLayout->addWidget(new QLabel(QStringLiteral("Y:")), 0, 3);
    cp1YSpinBox_ = new QDoubleSpinBox(this);
    cp1YSpinBox_->setRange(-1000, 1000);
    cp1YSpinBox_->setDecimals(3);
    cp1YSpinBox_->setSingleStep(0.1);
    connect(cp1YSpinBox_, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &CurvePathPanel::onControlPoint1YChanged);
    cpLayout->addWidget(cp1YSpinBox_, 0, 4);

    cpLayout->addWidget(new QLabel(QStringLiteral("控制点2:")), 1, 0);
    cpLayout->addWidget(new QLabel(QStringLiteral("X:")), 1, 1);
    cp2XSpinBox_ = new QDoubleSpinBox(this);
    cp2XSpinBox_->setRange(-1000, 1000);
    cp2XSpinBox_->setDecimals(3);
    cp2XSpinBox_->setSingleStep(0.1);
    connect(cp2XSpinBox_, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &CurvePathPanel::onControlPoint2XChanged);
    cpLayout->addWidget(cp2XSpinBox_, 1, 2);

    cpLayout->addWidget(new QLabel(QStringLiteral("Y:")), 1, 3);
    cp2YSpinBox_ = new QDoubleSpinBox(this);
    cp2YSpinBox_->setRange(-1000, 1000);
    cp2YSpinBox_->setDecimals(3);
    cp2YSpinBox_->setSingleStep(0.1);
    connect(cp2YSpinBox_, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &CurvePathPanel::onControlPoint2YChanged);
    cpLayout->addWidget(cp2YSpinBox_, 1, 4);

    // 重置控制点按钮
    resetCpBtn_ = new QPushButton(QStringLiteral("重置控制点"), this);
    resetCpBtn_->setToolTip(QStringLiteral("恢复默认控制点位置"));
    connect(resetCpBtn_, &QPushButton::clicked, this, &CurvePathPanel::onResetControlPointsClicked);
    cpLayout->addWidget(resetCpBtn_, 2, 0, 1, 5);

    // 一键部署最优曲线路径按钮
    autoOptimizeBtn_ = new QPushButton(QStringLiteral("一键优化"), this);
    autoOptimizeBtn_->setToolTip(QStringLiteral("基于相邻站点方向自动计算最优控制点"));
    autoOptimizeBtn_->setStyleSheet(QStringLiteral("background-color: #2ecc71; color: white; font-weight: bold;"));
    connect(autoOptimizeBtn_, &QPushButton::clicked, this, &CurvePathPanel::onAutoOptimizeClicked);
    cpLayout->addWidget(autoOptimizeBtn_, 3, 0, 1, 5);

    contentLayout->addWidget(cpGroup);

    // ===== 高级参数区域 =====
    QGroupBox* advancedGroup = new QGroupBox(QStringLiteral("高级参数"), this);
    QHBoxLayout* advancedLayout = new QHBoxLayout(advancedGroup);

    advancedLayout->addWidget(new QLabel(QStringLiteral("曲线采样间距 (m):")));
    segmentSpacingBox_ = new QDoubleSpinBox(this);
    segmentSpacingBox_->setRange(0.1, 10.0);
    segmentSpacingBox_->setDecimals(2);
    segmentSpacingBox_->setSingleStep(0.1);
    segmentSpacingBox_->setValue(0.1);
    connect(segmentSpacingBox_, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &CurvePathPanel::onSegmentSpacingChanged);
    advancedLayout->addWidget(segmentSpacingBox_);
    advancedLayout->addStretch();

    contentLayout->addWidget(advancedGroup);

    // ===== 曲线信息显示 =====
    QGroupBox* infoGroup = new QGroupBox(QStringLiteral("曲线信息"), this);
    QHBoxLayout* infoLayout = new QHBoxLayout(infoGroup);

    stationCountLabel_ = new QLabel(QStringLiteral("预计站点数: --"), this);
    curveLengthLabel_ = new QLabel(QStringLiteral("曲线长度: -- m"), this);
    infoLayout->addWidget(stationCountLabel_);
    infoLayout->addWidget(curveLengthLabel_);
    infoLayout->addStretch();

    contentLayout->addWidget(infoGroup);

    // ===== 按钮区域 =====
    QHBoxLayout* buttonLayout = new QHBoxLayout();

    confirmBtn_ = new QPushButton(QStringLiteral("确定"), this);
    confirmBtn_->setObjectName(QStringLiteral("confirmBtn"));
    connect(confirmBtn_, &QPushButton::clicked, this, &CurvePathPanel::onConfirmClicked);
    buttonLayout->addWidget(confirmBtn_);

    cancelBtn_ = new QPushButton(QStringLiteral("取消"), this);
    cancelBtn_->setObjectName(QStringLiteral("cancelBtn"));
    connect(cancelBtn_, &QPushButton::clicked, this, &CurvePathPanel::onCancelClicked);
    buttonLayout->addWidget(cancelBtn_);

    mainLayout->addLayout(buttonLayout);

    // 添加提示信息
    QLabel* tipLabel = new QLabel(QStringLiteral("提示: 在RViz中按Ctrl+左键拖拽控制点调整曲线"), this);
    tipLabel->setStyleSheet(QStringLiteral("color: #888888; font-size: 10px; background: #383838; border-radius: 4px; padding: 8px;"));
    tipLabel->setWordWrap(true);
    tipLabel->setAlignment(Qt::AlignCenter);
    contentLayout->addWidget(tipLabel);

    mainLayout->addWidget(contentWidget);
}

void CurvePathPanel::setMapManager(MapManager* manager) {
    mapManager_ = manager;
}

void CurvePathPanel::setOperationManager(OperationManager* manager) {
    operationManager_ = manager;
}

void CurvePathPanel::setMarkerPublisher(RvizMarkerPublisher* publisher) {
    markerPublisher_ = publisher;
}

void CurvePathPanel::setCurrentFloor(int floor) {
    currentFloor_ = floor;
}

void CurvePathPanel::setInitialStationIds(int startId, int endId) {
    LOG_INFO("CurvePathPanel::setInitialStationIds: before set startBox=%d, endBox=%d, requested start=%d, end=%d",
             startStationIdBox_->value(), endStationIdBox_->value(), startId, endId);
    if (startId >= 0) {
        startStationIdBox_->setValue(startId);
    }
    if (endId >= 0) {
        endStationIdBox_->setValue(endId);
    }
    LOG_INFO("CurvePathPanel::setInitialStationIds: after set startBox=%d, endBox=%d",
             startStationIdBox_->value(), endStationIdBox_->value());
}

void CurvePathPanel::setSelectedStationIds(const std::vector<int>& stationIds) {
    selectedStationIds_ = stationIds;
    QString ids;
    for (int id : stationIds) {
        ids += QString::number(id) + " ";
    }
    LOG_INFO("CurvePathPanel::setSelectedStationIds: received %zu stations, ids=[%s]",
             stationIds.size(), ids.toStdString().c_str());
}

void CurvePathPanel::setEditStationSequence(const std::vector<int>& stationIds) {
    selectedStationIds_ = stationIds;
    QString ids;
    for (int id : stationIds) {
        ids += QString::number(id) + " ";
    }
    LOG_INFO("CurvePathPanel::setEditStationSequence: received ordered sequence with %zu stations, ids=[%s]",
             stationIds.size(), ids.toStdString().c_str());

    if (stationIds.size() >= 2) {
        LOG_INFO("CurvePathPanel::setEditStationSequence: before set startBox=%d, endBox=%d, first=%d, last=%d",
                 startStationIdBox_->value(), endStationIdBox_->value(), stationIds.front(), stationIds.back());
        startStationIdBox_->setValue(stationIds.front());
        endStationIdBox_->setValue(stationIds.back());
        LOG_INFO("CurvePathPanel::setEditStationSequence: after set startBox=%d, endBox=%d",
                 startStationIdBox_->value(), endStationIdBox_->value());
    }
}

std::vector<int> CurvePathPanel::getOrderedStationIdsForFitting(const std::vector<int>& stationIds) const {
    const std::vector<int> topologyOrderedIds = getTopologyOrderedStationIds(stationIds);
    if (topologyOrderedIds.size() >= 2) {
        return topologyOrderedIds;
    }

    if (stationIds.size() <= 2 || !mapManager_) {
        return stationIds;
    }

    struct StationProjection {
        int id;
        QPointF pos;
        double primary = 0.0;
        double secondary = 0.0;
    };

    std::vector<StationProjection> points;
    points.reserve(stationIds.size());

    double sumX = 0.0;
    double sumY = 0.0;
    for (int id : stationIds) {
        const Station* station = mapManager_->getStation(id);
        if (!station) continue;
        QPointF pos(station->pose.position.x, station->pose.position.y);
        points.push_back({id, pos, 0.0, 0.0});
        sumX += pos.x();
        sumY += pos.y();
    }

    if (points.size() <= 2) {
        std::vector<int> fallback;
        fallback.reserve(points.size());
        for (const auto& point : points) {
            fallback.push_back(point.id);
        }
        return fallback;
    }

    const double centerX = sumX / static_cast<double>(points.size());
    const double centerY = sumY / static_cast<double>(points.size());

    double covXX = 0.0;
    double covXY = 0.0;
    double covYY = 0.0;
    for (const auto& point : points) {
        const double dx = point.pos.x() - centerX;
        const double dy = point.pos.y() - centerY;
        covXX += dx * dx;
        covXY += dx * dy;
        covYY += dy * dy;
    }

    double axisX = 1.0;
    double axisY = 0.0;
    if (std::abs(covXY) > 1e-9 || std::abs(covXX - covYY) > 1e-9) {
        const double trace = covXX + covYY;
        const double det = covXX * covYY - covXY * covXY;
        const double disc = std::sqrt(std::max(0.0, trace * trace * 0.25 - det));
        const double lambda = trace * 0.5 + disc;
        if (std::abs(covXY) > 1e-9) {
            axisX = lambda - covYY;
            axisY = covXY;
        } else if (covXX >= covYY) {
            axisX = 1.0;
            axisY = 0.0;
        } else {
            axisX = 0.0;
            axisY = 1.0;
        }

        const double norm = std::sqrt(axisX * axisX + axisY * axisY);
        if (norm > 1e-9) {
            axisX /= norm;
            axisY /= norm;
        }
    }

    const double perpX = -axisY;
    const double perpY = axisX;
    for (auto& point : points) {
        const double dx = point.pos.x() - centerX;
        const double dy = point.pos.y() - centerY;
        point.primary = dx * axisX + dy * axisY;
        point.secondary = dx * perpX + dy * perpY;
    }

    std::sort(points.begin(), points.end(), [](const StationProjection& lhs, const StationProjection& rhs) {
        if (std::abs(lhs.primary - rhs.primary) > 1e-6) {
            return lhs.primary < rhs.primary;
        }
        if (std::abs(lhs.secondary - rhs.secondary) > 1e-6) {
            return lhs.secondary < rhs.secondary;
        }
        return lhs.id < rhs.id;
    });

    QString ids;
    for (const auto& point : points) {
        ids += QString::number(point.id) + " ";
    }
    LOG_INFO("CurvePathPanel::getOrderedStationIdsForFitting: ordered %zu stations by principal axis, ids=[%s] axis=(%.3f, %.3f)",
             points.size(), ids.toStdString().c_str(), axisX, axisY);

    std::vector<int> orderedIds;
    orderedIds.reserve(points.size());
    for (const auto& point : points) {
        orderedIds.push_back(point.id);
    }
    return orderedIds;
}

std::vector<int> CurvePathPanel::getTopologyOrderedStationIds(const std::vector<int>& stationIds) const {
    if (stationIds.size() <= 2 || !mapManager_) {
        return stationIds;
    }

    auto data = mapManager_->getData();
    if (!data) {
        return {};
    }

    std::unordered_map<int, const Station*> selectedStations;
    std::unordered_map<int, std::vector<int>> adjacency;
    selectedStations.reserve(stationIds.size());
    adjacency.reserve(stationIds.size());

    for (const auto& station : data->stations) {
        if (std::find(stationIds.begin(), stationIds.end(), station.id) != stationIds.end()) {
            selectedStations[station.id] = &station;
            adjacency[station.id] = {};
        }
    }

    if (selectedStations.size() != stationIds.size()) {
        return {};
    }

    for (const auto& entry : selectedStations) {
        const Station* station = entry.second;
        for (const auto& path : station->outgoingPaths) {
            if (selectedStations.count(path.toStationId) > 0) {
                adjacency[station->id].push_back(path.toStationId);
                if (std::find(adjacency[path.toStationId].begin(), adjacency[path.toStationId].end(), station->id) == adjacency[path.toStationId].end()) {
                    adjacency[path.toStationId].push_back(station->id);
                }
            }
        }
    }

    std::vector<int> endpoints;
    endpoints.reserve(2);
    for (const auto& entry : adjacency) {
        std::vector<int> neighbors = entry.second;
        std::sort(neighbors.begin(), neighbors.end());
        neighbors.erase(std::unique(neighbors.begin(), neighbors.end()), neighbors.end());
        adjacency[entry.first] = neighbors;
        if (neighbors.size() == 1) {
            endpoints.push_back(entry.first);
        }
    }

    if (endpoints.size() != 2) {
        return {};
    }

    const int startId = endpoints.front();
    const int endId = endpoints.back();
    std::vector<int> orderedIds;
    orderedIds.reserve(stationIds.size());
    std::unordered_set<int> visited;

    int currentId = startId;
    int previousId = -1;
    while (currentId >= 0 && visited.count(currentId) == 0) {
        orderedIds.push_back(currentId);
        visited.insert(currentId);
        if (currentId == endId) {
            break;
        }

        int nextId = -1;
        for (int neighborId : adjacency[currentId]) {
            if (neighborId != previousId && visited.count(neighborId) == 0) {
                nextId = neighborId;
                break;
            }
        }

        previousId = currentId;
        currentId = nextId;
    }

    if (orderedIds.size() != stationIds.size() || orderedIds.back() != endId) {
        return {};
    }

    QString ids;
    for (int id : orderedIds) {
        ids += QString::number(id) + " ";
    }
    LOG_INFO("CurvePathPanel::getTopologyOrderedStationIds: ordered %zu stations by connectivity, endpoints=%d->%d, ids=[%s]",
             orderedIds.size(), startId, endId, ids.toStdString().c_str());

    return orderedIds;
}

bool CurvePathPanel::isNoOpCurveReedit(const std::vector<QVector3D>& middleStationPositions, int startId, int endId) const {
    if (!mapManager_ || selectedStationIds_.size() <= 2) {
        return false;
    }

    std::vector<int> orderedIds = getOrderedStationIdsForFitting(selectedStationIds_);
    if (orderedIds.size() <= 2) {
        return false;
    }

    if (orderedIds.front() != startId || orderedIds.back() != endId) {
        return false;
    }

    std::vector<int> originalMiddleIds;
    originalMiddleIds.reserve(orderedIds.size() - 2);
    for (size_t i = 1; i + 1 < orderedIds.size(); ++i) {
        originalMiddleIds.push_back(orderedIds[i]);
    }

    if (originalMiddleIds.size() != middleStationPositions.size()) {
        LOG_INFO("CurvePathPanel::isNoOpCurveReedit: middle station count changed, original=%zu new=%zu",
                 originalMiddleIds.size(), middleStationPositions.size());
        return false;
    }

    constexpr double kPositionTolerance = 0.05;
    constexpr double kZTolerance = 0.05;

    for (size_t i = 0; i < originalMiddleIds.size(); ++i) {
        const Station* station = mapManager_->getStation(originalMiddleIds[i]);
        if (!station) {
            return false;
        }

        const QVector3D& newPos = middleStationPositions[i];
        const double dx = station->pose.position.x - newPos.x();
        const double dy = station->pose.position.y - newPos.y();
        const double dz = station->pose.position.z - newPos.z();
        if (std::abs(dx) > kPositionTolerance ||
            std::abs(dy) > kPositionTolerance ||
            std::abs(dz) > kZTolerance) {
            LOG_INFO("CurvePathPanel::isNoOpCurveReedit: station %d changed, old=(%.3f, %.3f, %.3f) new=(%.3f, %.3f, %.3f)",
                     station->id,
                     station->pose.position.x, station->pose.position.y, station->pose.position.z,
                     newPos.x(), newPos.y(), newPos.z());
            return false;
        }
    }

    LOG_INFO("CurvePathPanel::isNoOpCurveReedit: detected no-op reedit for %zu middle stations",
             originalMiddleIds.size());
    return true;
}

void CurvePathPanel::resetControlPoints() {
    controlPoint1_ = QPointF();
    controlPoint2_ = QPointF();
}

std::vector<int> CurvePathPanel::getPreviewEndpointStationIds() const {
    std::vector<int> endpointIds;

    if (selectedStationIds_.size() < 2 || !mapManager_) {
        int startId = startStationIdBox_->value();
        int endId = endStationIdBox_->value();
        if (startId >= 0) {
            endpointIds.push_back(startId);
        }
        if (endId >= 0 && endId != startId) {
            endpointIds.push_back(endId);
        }
        return endpointIds;
    }

    if (selectedStationIds_.size() == 2) {
        endpointIds = selectedStationIds_;
        return endpointIds;
    }

    const int startBoxId = startStationIdBox_->value();
    const int endBoxId = endStationIdBox_->value();
    if (startBoxId >= 0 && endBoxId >= 0) {
        bool startFound = false;
        bool endFound = false;
        for (int id : selectedStationIds_) {
            if (id == startBoxId) startFound = true;
            if (id == endBoxId) endFound = true;
        }
        if (startFound && endFound) {
            endpointIds.push_back(startBoxId);
            if (endBoxId != startBoxId) {
                endpointIds.push_back(endBoxId);
            }
            return endpointIds;
        }
    }

    const std::vector<int> orderedIds = getOrderedStationIdsForFitting(selectedStationIds_);
    if (!orderedIds.empty()) {
        endpointIds.push_back(orderedIds.front());
        if (orderedIds.back() != orderedIds.front()) {
            endpointIds.push_back(orderedIds.back());
        }
    }

    return endpointIds;
}

void CurvePathPanel::showPanel() {
    LOG_INFO("CurvePathPanel::showPanel: START, current startBox=%d, endBox=%d, selectedStationIds_.size()=%zu",
             startStationIdBox_->value(), endStationIdBox_->value(), selectedStationIds_.size());

    if (selectedStationIds_.size() >= 2 && mapManager_) {
        selectedStationIds_ = getOrderedStationIdsForFitting(selectedStationIds_);

        QString ids;
        for (int id : selectedStationIds_) {
            ids += QString::number(id) + " ";
        }
        LOG_INFO("CurvePathPanel::showPanel: processing ordered selected stations, ids=[%s]",
                 ids.toStdString().c_str());

        const int startId = selectedStationIds_.front();
        const int endId = selectedStationIds_.back();
        LOG_INFO("CurvePathPanel::showPanel: applying ordered endpoints start=%d, end=%d", startId, endId);
        startStationIdBox_->setValue(startId);
        endStationIdBox_->setValue(endId);
    } else {
        LOG_INFO("CurvePathPanel::showPanel: selectedStationIds_.size()=%zu, mapManager_=%p",
                 selectedStationIds_.size(), static_cast<void*>(mapManager_));
    }

    resetControlPoints();

    // 验证输入并初始化
    LOG_INFO("CurvePathPanel::showPanel: before final validateInputs, startBox=%d, endBox=%d",
             startStationIdBox_->value(), endStationIdBox_->value());
    if (validateInputs()) {
        LOG_INFO("CurvePathPanel::showPanel: validateInputs OK, start=(%.2f, %.2f), end=(%.2f, %.2f)",
                 startPosition_.x(), startPosition_.y(), endPosition_.x(), endPosition_.y());

        const bool loadedExistingCurve = false;
        // 调整控制点，使曲线尽量穿过多选的中间站点
        if (!loadedExistingCurve && selectedStationIds_.size() > 2) {
            adjustControlPointsForMultiSelect();
            // 同步控制点到 CurveControlHandler
            emit controlPointsChanged(controlPoint1_, controlPoint2_);
            // 更新曲线信息显示
            updateCurveInfo();
            // 【移动到show()之后】发布多选站点预览（突出显示中间站点）
            // 现在使用 QTimer::singleShot 在 show() 之后发布
        } else if (!loadedExistingCurve) {
            // 只有2个站点时，使用默认控制点
            initializeDefaultControlPoints();
        }

        // showPanel时立即更新预览，不走节流
        previewDirty_ = false;
        previewThrottleTimer_->stop();
        updateCurveInfo();
        publishPreviewMarkers();

        // 【重要】先显示面板，再发布多选预览
        show();

        // 【重要】在面板显示之后再发布多选预览标记
        // 仅高亮最终起终点，避免中间框选点造成误导
        if (selectedStationIds_.size() > 2) {
            const std::vector<int> endpointIds = getPreviewEndpointStationIds();
            QTimer::singleShot(50, this, [this, endpointIds]() {
                if (markerPublisher_) {
                    markerPublisher_->publishMultiSelectPreview(endpointIds);
                }
            });
        }

        LOG_INFO("CurvePathPanel::showPanel: DONE, controlPoint1_=(%.2f, %.2f), controlPoint2_=(%.2f, %.2f)",
                 controlPoint1_.x(), controlPoint1_.y(), controlPoint2_.x(), controlPoint2_.y());
    } else {
        LOG_WARN("CurvePathPanel::showPanel: validateInputs FAILED");
    }
}

void CurvePathPanel::hidePanel() {
    // 停止节流定时器
    previewThrottleTimer_->stop();
    previewDirty_ = false;

    // 清除预览
    if (markerPublisher_) {
        markerPublisher_->clearCurvePathPreview();
        markerPublisher_->clearMultiSelectPreview();
        markerPublisher_->publish(currentFloor_);
    }
    hide();
}

void CurvePathPanel::onStartStationIdChanged() {
    LOG_INFO("CurvePathPanel::onStartStationIdChanged: startBox=%d, endBox=%d, selectedStationIds_.size()=%zu",
             startStationIdBox_->value(), endStationIdBox_->value(), selectedStationIds_.size());
    if (validateInputs()) {
        LOG_INFO("CurvePathPanel::onStartStationIdChanged: validateInputs OK, start=(%.2f, %.2f), end=(%.2f, %.2f)",
                 startPosition_.x(), startPosition_.y(), endPosition_.x(), endPosition_.y());
        initializeDefaultControlPoints();
        updatePreview();
        emit controlPointsChanged(controlPoint1_, controlPoint2_);
    } else {
        LOG_WARN("CurvePathPanel::onStartStationIdChanged: validateInputs FAILED, startBox=%d, endBox=%d",
                 startStationIdBox_->value(), endStationIdBox_->value());
    }
}

void CurvePathPanel::onEndStationIdChanged() {
    LOG_INFO("CurvePathPanel::onEndStationIdChanged: startBox=%d, endBox=%d, selectedStationIds_.size()=%zu",
             startStationIdBox_->value(), endStationIdBox_->value(), selectedStationIds_.size());
    if (validateInputs()) {
        LOG_INFO("CurvePathPanel::onEndStationIdChanged: validateInputs OK, start=(%.2f, %.2f), end=(%.2f, %.2f)",
                 startPosition_.x(), startPosition_.y(), endPosition_.x(), endPosition_.y());
        initializeDefaultControlPoints();
        updatePreview();
        emit controlPointsChanged(controlPoint1_, controlPoint2_);
    } else {
        LOG_WARN("CurvePathPanel::onEndStationIdChanged: validateInputs FAILED, startBox=%d, endBox=%d",
                 startStationIdBox_->value(), endStationIdBox_->value());
    }
}

void CurvePathPanel::onControlPoint1XChanged() {
    controlPoint1_.setX(cp1XSpinBox_->value());
    updatePreview();
}

void CurvePathPanel::onControlPoint1YChanged() {
    controlPoint1_.setY(cp1YSpinBox_->value());
    updatePreview();
}

void CurvePathPanel::onControlPoint2XChanged() {
    controlPoint2_.setX(cp2XSpinBox_->value());
    updatePreview();
}

void CurvePathPanel::onControlPoint2YChanged() {
    controlPoint2_.setY(cp2YSpinBox_->value());
    updatePreview();
}

void CurvePathPanel::onSegmentSpacingChanged() {
    updateCurveInfo();
    updatePreview();
}

void CurvePathPanel::onResetControlPointsClicked() {
    initializeDefaultControlPoints();
    updatePreview();
    // 发出控制点改变信号，同步到 CurveControlHandler
    emit controlPointsChanged(controlPoint1_, controlPoint2_);
}

void CurvePathPanel::onAutoOptimizeClicked() {
    // 计算最优控制点
    controlPoint1_ = calculateOptimalControlPoint1();
    controlPoint2_ = calculateOptimalControlPoint2();

    // 更新UI显示
    cp1XSpinBox_->setValue(controlPoint1_.x());
    cp1YSpinBox_->setValue(controlPoint1_.y());
    cp2XSpinBox_->setValue(controlPoint2_.x());
    cp2YSpinBox_->setValue(controlPoint2_.y());

    // 更新预览
    updatePreview();

    // 发出控制点改变信号，同步到 CurveControlHandler
    emit controlPointsChanged(controlPoint1_, controlPoint2_);

    LOG_INFO("CurvePathPanel::onAutoOptimizeClicked: Optimized CP1=(%.2f, %.2f), CP2=(%.2f, %.2f)",
             controlPoint1_.x(), controlPoint1_.y(), controlPoint2_.x(), controlPoint2_.y());
}

QPointF CurvePathPanel::calculateOptimalControlPoint1() const {
    // 查找起点站点B的前一个站点A
    if (!mapManager_) {
        return (startPosition_ + endPosition_) / 2.0;
    }

    auto data = mapManager_->getData();
    if (!data) {
        return (startPosition_ + endPosition_) / 2.0;
    }

    int startId = startStationIdBox_->value();
    int endId = endStationIdBox_->value();

    // 查找站点B的前一个站点A
    // 【关键】排除连接到终点C的路径，否则会找到自己创建的循环路径
    QPointF pointA;
    bool foundPrev = false;
    double minDistance = std::numeric_limits<double>::max();

    for (const auto& station : data->stations) {
        // 跳过终点站点C，避免找到刚创建的循环路径
        if (station.id == endId) {
            continue;
        }
        for (const auto& path : station.outgoingPaths) {
            // 查找任意站点 -> B 的路径
            if (path.toStationId == startId) {
                QPointF stationPos(station.pose.position.x, station.pose.position.y);
                double dist = QLineF(stationPos, startPosition_).length();
                if (dist < minDistance) {
                    minDistance = dist;
                    pointA = stationPos;
                    foundPrev = true;
                }
            }
        }
    }

    if (!foundPrev) {
        LOG_WARN("CurvePathPanel::calculateOptimalControlPoint1: No previous station found for %d (excluding %d), using default",
                 startId, endId);
        return startPosition_ + (endPosition_ - startPosition_) * 0.3;
    }

    // 计算距离R = B到C的距离
    QLineF lineBC(startPosition_, endPosition_);
    double R = lineBC.length();

    // 当前编辑方向与地图邻接方向相反，从B沿A->B方向反向延伸。
    QPointF dirAB;
    if (minDistance > 0.001) {
        dirAB = (startPosition_ - pointA) / minDistance;  // A->B方向
    } else {
        dirAB = QPointF(1, 0);
    }

    QPointF P1 = startPosition_ - dirAB * (R / 2.0);

    LOG_INFO("CurvePathPanel::calculateOptimalControlPoint1: startId=%d (B), found prev station A at (%.2f, %.2f), "
             "P1=(%.2f, %.2f), dir=(%.2f, %.2f), R=%.2f",
             startId, pointA.x(), pointA.y(), P1.x(), P1.y(), dirAB.x(), dirAB.y(), R);

    return P1;
}

QPointF CurvePathPanel::calculateOptimalControlPoint2() const {
    // 查找终点站点C的后一个站点D
    if (!mapManager_) {
        return (startPosition_ + endPosition_) / 2.0;
    }

    auto data = mapManager_->getData();
    if (!data) {
        return (startPosition_ + endPosition_) / 2.0;
    }

    int startId = startStationIdBox_->value();
    int endId = endStationIdBox_->value();

    // 查找从终点C出发的路径，获取后一个站点D
    // 【关键】排除连接到起点B的路径，避免找到刚创建的循环路径
    QPointF pointD;
    bool foundNext = false;
    double minDistance = std::numeric_limits<double>::max();

    Station* endStation = data->getStation(endId);
    if (endStation) {
        for (const auto& path : endStation->outgoingPaths) {
            // 跳过连接到起点B的路径
            if (path.toStationId == startId) {
                continue;
            }
            const Station* targetStation = data->getStation(path.toStationId);
            if (targetStation) {
                QPointF targetPos(targetStation->pose.position.x, targetStation->pose.position.y);
                double dist = QLineF(endPosition_, targetPos).length();
                if (dist < minDistance) {
                    minDistance = dist;
                    pointD = targetPos;
                    foundNext = true;
                }
            }
        }
    }

    if (!foundNext) {
        LOG_WARN("CurvePathPanel::calculateOptimalControlPoint2: No next station found for %d (excluding %d), using default",
                 endId, startId);
        return endPosition_ + (startPosition_ - endPosition_) * 0.3;
    }

    // 计算距离R = B到C的距离
    QLineF lineBC(startPosition_, endPosition_);
    double R = lineBC.length();

    // 当前编辑方向与地图邻接方向相反，反向延伸终点控制点。
    QPointF dirCD;
    if (minDistance > 0.001) {
        dirCD = (pointD - endPosition_) / minDistance;  // C->D方向
    } else {
        dirCD = QPointF(-1, 0);
    }

    QPointF P2 = endPosition_ + dirCD * (R / 2.0);

    LOG_INFO("CurvePathPanel::calculateOptimalControlPoint2: endId=%d (C), found next station D at (%.2f, %.2f), "
             "P2=(%.2f, %.2f), dir=(%.2f, %.2f), R=%.2f",
             endId, pointD.x(), pointD.y(), P2.x(), P2.y(), dirCD.x(), dirCD.y(), R);

    return P2;
}

void CurvePathPanel::onConfirmClicked() {
    if (!operationManager_) {
        LOG_WARN("CurvePathPanel: operationManager_ is null, cannot create command");
        return;
    }

    if (!validateInputs()) {
        return;
    }

    // 生成中间站点位置
    double spacing = segmentSpacingBox_->value();
    std::vector<QVector3D> middleStationPositions = insertStationsAlongCurve(spacing);
    const bool pureJsonV2Curve = false;

    // 获取起点和终点ID
    int startId = startStationIdBox_->value();
    int endId = endStationIdBox_->value();

    if (!pureJsonV2Curve && isNoOpCurveReedit(middleStationPositions, startId, endId)) {
        LOG_INFO("CurvePathPanel::onConfirmClicked: no-op curve reedit detected, preserving existing station IDs");
        selectedStationIds_.clear();
        hidePanel();
        return;
    }

    // 检查原有路径信息
    Station* startStation = mapManager_->getStation(startId);
    Station* endStation = mapManager_->getStation(endId);
    std::vector<std::pair<int, int>> deletedPaths;
    std::vector<CurvePathAttributes> originalPathAttrs;
    std::vector<int> stationsToDelete;  // 需要删除的中间站点ID
    std::vector<int> reusableMiddleStationIds;  // 可复用的原中间站点ID（按顺序）
    std::vector<int> createdStationIds; // 新创建的站点ID（用于日志）
    std::vector<int> orderedIds;

    if (!selectedStationIds_.empty() && selectedStationIds_.size() > 2) {
        orderedIds = getOrderedStationIdsForFitting(selectedStationIds_);
        std::vector<int> originalMiddleStationIds;
        for (size_t i = 1; i + 1 < orderedIds.size(); ++i) {
            originalMiddleStationIds.push_back(orderedIds[i]);
        }

        if (pureJsonV2Curve) {
            stationsToDelete = originalMiddleStationIds;
        } else {
            const size_t targetReusableCount = std::min(originalMiddleStationIds.size(), middleStationPositions.size());
            if (targetReusableCount == 0 || originalMiddleStationIds.empty()) {
                stationsToDelete = originalMiddleStationIds;
            } else if (targetReusableCount == originalMiddleStationIds.size()) {
                reusableMiddleStationIds = originalMiddleStationIds;
            } else {
                std::vector<bool> selected(originalMiddleStationIds.size(), false);
                reusableMiddleStationIds.reserve(targetReusableCount);
                for (size_t i = 0; i < targetReusableCount; ++i) {
                    size_t mappedIndex = 0;
                    if (targetReusableCount > 1 && originalMiddleStationIds.size() > 1) {
                        mappedIndex = static_cast<size_t>(std::llround(
                            static_cast<double>(i) * static_cast<double>(originalMiddleStationIds.size() - 1) /
                            static_cast<double>(targetReusableCount - 1)));
                    }
                    mappedIndex = std::min(mappedIndex, originalMiddleStationIds.size() - 1);
                    while (mappedIndex + 1 < originalMiddleStationIds.size() && selected[mappedIndex]) {
                        ++mappedIndex;
                    }
                    while (selected[mappedIndex] && mappedIndex > 0) {
                        --mappedIndex;
                    }
                    selected[mappedIndex] = true;
                    reusableMiddleStationIds.push_back(originalMiddleStationIds[mappedIndex]);
                }

                std::sort(reusableMiddleStationIds.begin(), reusableMiddleStationIds.end(),
                          [&originalMiddleStationIds](int lhs, int rhs) {
                              const auto lhsIt = std::find(originalMiddleStationIds.begin(), originalMiddleStationIds.end(), lhs);
                              const auto rhsIt = std::find(originalMiddleStationIds.begin(), originalMiddleStationIds.end(), rhs);
                              return lhsIt < rhsIt;
                          });

                for (size_t i = 0; i < originalMiddleStationIds.size(); ++i) {
                    if (!selected[i]) {
                        stationsToDelete.push_back(originalMiddleStationIds[i]);
                    }
                }
            }
        }
    }

    if (pureJsonV2Curve) {
        middleStationPositions.clear();
        reusableMiddleStationIds.clear();
    }

    // 【多选优化】如果有多选站点，清除中间站点的路径和站点本身
    if (!selectedStationIds_.empty() && selectedStationIds_.size() > 2) {
        const size_t reusableCount = std::min(reusableMiddleStationIds.size(), middleStationPositions.size());
        for (int id : reusableMiddleStationIds) {
            if (id == startId || id == endId) continue;

            Station* station = mapManager_->getStation(id);
            if (station) {
                for (const auto& path : station->outgoingPaths) {
                    deletedPaths.push_back({id, path.toStationId});
                    Station* targetStation = mapManager_->getStation(path.toStationId);
                    if (targetStation) {
                        for (const auto& reversePath : targetStation->outgoingPaths) {
                            if (reversePath.toStationId == id) {
                                deletedPaths.push_back({path.toStationId, id});
                                break;
                            }
                        }
                    }
                }
            }
        }
        for (int id : stationsToDelete) {
            if (id == startId || id == endId) continue;
            Station* station = mapManager_->getStation(id);
            if (station) {
                for (const auto& path : station->outgoingPaths) {
                    deletedPaths.push_back({id, path.toStationId});
                    Station* targetStation = mapManager_->getStation(path.toStationId);
                    if (targetStation) {
                        for (const auto& reversePath : targetStation->outgoingPaths) {
                            if (reversePath.toStationId == id) {
                                deletedPaths.push_back({path.toStationId, id});
                                break;
                            }
                        }
                    }
                }
            }
        }
        std::sort(deletedPaths.begin(), deletedPaths.end());
        deletedPaths.erase(std::unique(deletedPaths.begin(), deletedPaths.end()), deletedPaths.end());
        LOG_INFO("CurvePathPanel: Will reuse %zu intermediate stations, delete %zu extra stations and %zu paths for multi-select",
                 reusableCount, stationsToDelete.size(), deletedPaths.size());
    }

    // 检查起点到终点的原有路径
    if (startStation && endStation) {
        for (const auto& path : startStation->outgoingPaths) {
            if (path.toStationId == endId) {
                deletedPaths.push_back(std::make_pair(startId, endId));
                originalPathAttrs.push_back(CurvePathAttributes(startId, endId, path.type, path.speed));
                LOG_INFO("CurvePathPanel: Will delete original path %d->%d", startId, endId);
                break;
            }
        }

        for (const auto& reversePath : endStation->outgoingPaths) {
            if (reversePath.toStationId == startId) {
                deletedPaths.push_back(std::make_pair(endId, startId));
                originalPathAttrs.push_back(CurvePathAttributes(endId, startId, reversePath.type, reversePath.speed));
                LOG_INFO("CurvePathPanel: Will delete original path %d->%d (reverse)", endId, startId);
                break;
            }
        }
    }

    if (orderedIds.size() >= 2) {
        for (size_t i = 0; i + 1 < orderedIds.size(); ++i) {
            const int fromId = orderedIds[i];
            const int toId = orderedIds[i + 1];
            Station* fromStation = mapManager_->getStation(fromId);
            if (!fromStation) {
                continue;
            }

            for (const auto& path : fromStation->outgoingPaths) {
                if (path.toStationId == toId) {
                    originalPathAttrs.push_back(CurvePathAttributes(fromId, toId, path.type, path.speed, static_cast<int>(i)));
                    break;
                }
            }
        }

        for (size_t i = orderedIds.size() - 1; i > 0; --i) {
            const int fromId = orderedIds[i];
            const int toId = orderedIds[i - 1];
            Station* fromStation = mapManager_->getStation(fromId);
            if (!fromStation) {
                continue;
            }

            for (const auto& path : fromStation->outgoingPaths) {
                if (path.toStationId == toId) {
                    const int reverseSequence = static_cast<int>(orderedIds.size() - 1 - i);
                    originalPathAttrs.push_back(CurvePathAttributes(fromId, toId, path.type, path.speed, reverseSequence));
                    break;
                }
            }
        }
    }

    std::sort(deletedPaths.begin(), deletedPaths.end());
    deletedPaths.erase(std::unique(deletedPaths.begin(), deletedPaths.end()), deletedPaths.end());

    // 如果既没有原有路径，也没有中间站点，则不执行任何操作
    if (!pureJsonV2Curve && deletedPaths.empty() && middleStationPositions.empty() && stationsToDelete.empty()) {
        LOG_INFO("CurvePathPanel: No original path, no middle stations, no stations to delete, doing nothing");
        hidePanel();
        return;
    }

    // 【关键修复】使用 CreateCurvePathCommand 封装整个操作
    // stationsToDelete 会在命令中被处理
    std::unique_ptr<CreateCurvePathCommand> cmd(
        new CreateCurvePathCommand(
            mapManager_,
            currentFloor_,
            startId,
            endId,
            middleStationPositions,  // 使用 QVector3D 格式，包含 z 值
            deletedPaths,
            stationsToDelete,  // 删除的中间站点
            originalPathAttrs,  // 原有路径属性（继承给新路径）
            reusableMiddleStationIds,
            controlPoint1_,
            controlPoint2_,
            spacing
        )
    );

    // 执行命令（会自动记录到撤销栈）
    operationManager_->execute(std::move(cmd));

    // 清除预览和选中的站点列表
    if (markerPublisher_) {
        markerPublisher_->clearCurvePathPreview();
        markerPublisher_->clearMultiSelectPreview();
    }
    selectedStationIds_.clear();

    emit curvePathCreated(std::vector<int>{startId, endId}, deletedPaths);

    // 隐藏面板
    hidePanel();
}

void CurvePathPanel::onCancelClicked() {
    selectedStationIds_.clear();
    emit curvePathCancelled();
    hidePanel();
}

bool CurvePathPanel::validateInputs() {
    endpointsValid_ = false;
    if (!mapManager_) {
        return false;
    }

    int startId = startStationIdBox_->value();
    int endId = endStationIdBox_->value();

    // 获取站点位置和Z值
    QPointF startPos;
    QPointF endPos;
    bool startFound = false;
    bool endFound = false;
    startZ_ = 0.0;
    endZ_ = 0.0;

    auto data = mapManager_->getData();
    if (data) {
        for (const auto& station : data->stations) {
            if (station.id == startId) {
                startPos = QPointF(station.pose.position.x, station.pose.position.y);
                startZ_ = station.pose.position.z;
                startFound = true;
            }
            if (station.id == endId) {
                endPos = QPointF(station.pose.position.x, station.pose.position.y);
                endZ_ = station.pose.position.z;
                endFound = true;
            }
        }
    }

    endpointsValid_ = startFound && endFound && startId != endId;
    if (!endpointsValid_) {
        LOG_WARN("CurvePathPanel: Invalid station positions (start=%d, end=%d)", startId, endId);
        return false;
    }

    startPosition_ = startPos;
    endPosition_ = endPos;

    LOG_INFO("CurvePathPanel: validateInputs - startId=%d, startPos=(%.2f, %.2f), startZ=%.3f, endId=%d, endPos=(%.2f, %.2f), endZ=%.3f",
             startId, startPos.x(), startPos.y(), startZ_, endId, endPos.x(), endPos.y(), endZ_);

    return true;
}

void CurvePathPanel::adjustControlPointsForMultiSelect() {
    LOG_INFO("CurvePathPanel::adjustControlPointsForMultiSelect: START, selectedStationIds_.size()=%zu", selectedStationIds_.size());

    if (selectedStationIds_.size() <= 2 || mapManager_ == nullptr) {
        LOG_WARN("CurvePathPanel::adjustControlPointsForMultiSelect: not enough stations or mapManager is null");
        return;
    }

    int startId = startStationIdBox_->value();
    int endId = endStationIdBox_->value();
    LOG_INFO("CurvePathPanel::adjustControlPointsForMultiSelect: startId=%d, endId=%d, startPos=(%.2f, %.2f), endPos=(%.2f, %.2f)",
             startId, endId, startPosition_.x(), startPosition_.y(), endPosition_.x(), endPosition_.y());

    std::vector<QPointF> middlePoints;
    for (int id : selectedStationIds_) {
        if (id == startId || id == endId) continue;
        const Station* station = mapManager_->getStation(id);
        if (station) {
            QPointF pos(station->pose.position.x, station->pose.position.y);
            middlePoints.push_back(pos);
            LOG_INFO("CurvePathPanel::adjustControlPointsForMultiSelect: middle point %d at (%.2f, %.2f)", id, pos.x(), pos.y());
        } else {
            LOG_WARN("CurvePathPanel::adjustControlPointsForMultiSelect: failed to get position for station %d", id);
        }
    }

    if (middlePoints.empty()) {
        LOG_WARN("CurvePathPanel::adjustControlPointsForMultiSelect: no valid middle points found");
        return;
    }

    const QPointF p0 = startPosition_;
    const QPointF p3 = endPosition_;
    const QLineF line(p0, p3);
    const double length = line.length();
    if (length < 1e-6) {
        LOG_WARN("CurvePathPanel::adjustControlPointsForMultiSelect: start/end distance too small, length=%.6f", length);
        return;
    }

    const QPointF lineDir = line.unitVector().p2() - line.unitVector().p1();
    const QPointF perpendicularDir(-lineDir.y(), lineDir.x());
    const QPointF midpoint = (p0 + p3) / 2.0;

    // chord-length 参数化：比单纯直线投影更贴近点列顺序
    std::vector<QPointF> fitPoints;
    fitPoints.reserve(middlePoints.size() + 2);
    fitPoints.push_back(p0);
    for (const auto& pt : middlePoints) {
        fitPoints.push_back(pt);
    }
    fitPoints.push_back(p3);

    std::vector<double> cumulative;
    cumulative.reserve(fitPoints.size());
    cumulative.push_back(0.0);
    for (size_t i = 1; i < fitPoints.size(); ++i) {
        QPointF delta = fitPoints[i] - fitPoints[i - 1];
        cumulative.push_back(cumulative.back() + std::sqrt(delta.x() * delta.x() + delta.y() * delta.y()));
    }

    const double totalChordLength = cumulative.back();
    if (totalChordLength < 1e-6) {
        LOG_WARN("CurvePathPanel::adjustControlPointsForMultiSelect: total chord length too small, totalChordLength=%.6f", totalChordLength);
        return;
    }

    std::vector<double> middleTValues;
    middleTValues.reserve(middlePoints.size());
    int clampedHeadCount = 0;
    int clampedTailCount = 0;
    double minRawT = std::numeric_limits<double>::max();
    double maxRawT = std::numeric_limits<double>::lowest();
    for (size_t i = 1; i + 1 < fitPoints.size(); ++i) {
        double rawT = cumulative[i] / totalChordLength;
        minRawT = std::min(minRawT, rawT);
        maxRawT = std::max(maxRawT, rawT);
        if (rawT < 0.05) {
            ++clampedHeadCount;
        }
        if (rawT > 0.95) {
            ++clampedTailCount;
        }
        middleTValues.push_back(std::max(0.05, std::min(0.95, rawT)));
    }

    // 线性最小二乘：固定 t 后对 P1/P2 求解
    double m11 = 0.0, m12 = 0.0, m22 = 0.0;
    double bxX = 0.0, byX = 0.0;
    double bxY = 0.0, byY = 0.0;

    for (size_t i = 0; i < middlePoints.size(); ++i) {
        const double t = middleTValues[i];
        const double u = 1.0 - t;
        const double a = 3.0 * u * u * t;
        const double b = 3.0 * u * t * t;
        const double c0 = u * u * u;
        const double c3 = t * t * t;
        const QPointF rhs = middlePoints[i] - p0 * c0 - p3 * c3;

        m11 += a * a;
        m12 += a * b;
        m22 += b * b;
        bxX += a * rhs.x();
        byX += b * rhs.x();
        bxY += a * rhs.y();
        byY += b * rhs.y();
    }

    QPointF cp1Candidate = p0 + lineDir * length * 0.33;
    QPointF cp2Candidate = p0 + lineDir * length * 0.67;
    const double det = m11 * m22 - m12 * m12;
    if (std::abs(det) > 1e-9) {
        const double invDet = 1.0 / det;
        cp1Candidate.setX((bxX * m22 - byX * m12) * invDet);
        cp2Candidate.setX((m11 * byX - m12 * bxX) * invDet);
        cp1Candidate.setY((bxY * m22 - byY * m12) * invDet);
        cp2Candidate.setY((m11 * byY - m12 * bxY) * invDet);
    } else {
        LOG_WARN("CurvePathPanel::adjustControlPointsForMultiSelect: least-squares matrix near singular, fallback to default chord controls");
    }

    auto evaluateError = [&](const QPointF& cp1, const QPointF& cp2) {
        double sse = 0.0;
        double maxDist = 0.0;
        for (size_t i = 0; i < middlePoints.size(); ++i) {
            const double t = middleTValues[i];
            QPointF curvePt = calculateBezierPoint(static_cast<float>(t), p0, cp1, cp2, p3);
            QPointF delta = middlePoints[i] - curvePt;
            double dist2 = delta.x() * delta.x() + delta.y() * delta.y();
            sse += dist2;
            maxDist = std::max(maxDist, std::sqrt(dist2));
        }
        return std::make_pair(sse, maxDist);
    };

    auto projectControl = [&](const QPointF& cp) {
        QPointF local = cp - midpoint;
        double along = local.x() * lineDir.x() + local.y() * lineDir.y();
        double perp = local.x() * perpendicularDir.x() + local.y() * perpendicularDir.y();
        return QPointF(along, perp);
    };

    auto unprojectControl = [&](const QPointF& local) {
        return midpoint + lineDir * local.x() + perpendicularDir * local.y();
    };

    const auto initialError = evaluateError(cp1Candidate, cp2Candidate);

    // 局部搜索：在沿弦/垂弦局部坐标系下细化 P1/P2
    QPointF cp1Local = projectControl(cp1Candidate);
    QPointF cp2Local = projectControl(cp2Candidate);
    QPointF bestCp1Local = cp1Local;
    QPointF bestCp2Local = cp2Local;
    double bestSse = initialError.first;
    double bestMaxDist = initialError.second;

    double stepAlong = std::max(0.2, length * 0.08);
    double stepPerp = std::max(0.2, length * 0.08);
    const double maxAlong = length * 0.9;
    const double maxPerp = std::max(length * 2.0, 1.0);

    for (int iter = 0; iter < 12; ++iter) {
        bool improved = false;
        for (int da1 = -1; da1 <= 1; ++da1) {
            for (int dp1 = -1; dp1 <= 1; ++dp1) {
                for (int da2 = -1; da2 <= 1; ++da2) {
                    for (int dp2 = -1; dp2 <= 1; ++dp2) {
                        QPointF candidateCp1Local = bestCp1Local + QPointF(da1 * stepAlong, dp1 * stepPerp);
                        QPointF candidateCp2Local = bestCp2Local + QPointF(da2 * stepAlong, dp2 * stepPerp);

                        candidateCp1Local.setX(std::max(-maxAlong, std::min(maxAlong, candidateCp1Local.x())));
                        candidateCp1Local.setY(std::max(-maxPerp, std::min(maxPerp, candidateCp1Local.y())));
                        candidateCp2Local.setX(std::max(-maxAlong, std::min(maxAlong, candidateCp2Local.x())));
                        candidateCp2Local.setY(std::max(-maxPerp, std::min(maxPerp, candidateCp2Local.y())));

                        QPointF candidateCp1 = unprojectControl(candidateCp1Local);
                        QPointF candidateCp2 = unprojectControl(candidateCp2Local);
                        auto error = evaluateError(candidateCp1, candidateCp2);

                        if (error.first + 1e-9 < bestSse ||
                            (std::abs(error.first - bestSse) <= 1e-9 && error.second < bestMaxDist)) {
                            bestSse = error.first;
                            bestMaxDist = error.second;
                            bestCp1Local = candidateCp1Local;
                            bestCp2Local = candidateCp2Local;
                            improved = true;
                        }
                    }
                }
            }
        }

        if (!improved) {
            stepAlong *= 0.5;
            stepPerp *= 0.5;
            if (stepAlong < 0.02 && stepPerp < 0.02) {
                break;
            }
        }
    }

    controlPoint1_ = unprojectControl(bestCp1Local);
    controlPoint2_ = unprojectControl(bestCp2Local);

    // 诊断：相对起终点弦的统计信息
    double signedOffsetSum = 0.0;
    double absOffsetSum = 0.0;
    double maxAbsOffset = 0.0;
    int positiveOffsetCount = 0;
    int negativeOffsetCount = 0;
    QPointF weightedCenter;
    double totalWeight = 0.0;
    for (size_t i = 0; i < middlePoints.size(); ++i) {
        const double t = middleTValues[i];
        const QPointF projection = p0 + lineDir * t * length;
        const double signedOffset = (middlePoints[i] - projection).x() * lineDir.y() - (middlePoints[i] - projection).y() * lineDir.x();
        signedOffsetSum += signedOffset;
        absOffsetSum += std::abs(signedOffset);
        maxAbsOffset = std::max(maxAbsOffset, std::abs(signedOffset));
        if (signedOffset > 1e-6) {
            ++positiveOffsetCount;
        } else if (signedOffset < -1e-6) {
            ++negativeOffsetCount;
        }

        double weight = 1.0 - std::abs(t - 0.5) * 2.0;
        weight = std::max(0.1, weight);
        weightedCenter += middlePoints[i] * weight;
        totalWeight += weight;
    }
    if (totalWeight > 0.0) {
        weightedCenter /= totalWeight;
    }
    const double avgPerpOffset = signedOffsetSum / middlePoints.size();
    const double avgAbsPerpOffset = absOffsetSum / middlePoints.size();
    const QPointF toCenter = weightedCenter - midpoint;
    const double centerAlong = toCenter.x() * lineDir.x() + toCenter.y() * lineDir.y();
    const double centerPerp = toCenter.x() * perpendicularDir.x() + toCenter.y() * perpendicularDir.y();

    // 用最终曲线重新估计最近距离
    const int sampleCount = 100;
    double bezierAvgNearest = 0.0;
    double bezierMaxNearest = 0.0;
    for (size_t i = 0; i < middlePoints.size(); ++i) {
        double bestDist = std::numeric_limits<double>::max();
        for (int s = 0; s <= sampleCount; ++s) {
            double t = static_cast<double>(s) / static_cast<double>(sampleCount);
            QPointF curvePt = calculateBezierPoint(static_cast<float>(t), p0, controlPoint1_, controlPoint2_, p3);
            QPointF delta = middlePoints[i] - curvePt;
            double dist = std::sqrt(delta.x() * delta.x() + delta.y() * delta.y());
            if (dist < bestDist) {
                bestDist = dist;
            }
        }
        bezierAvgNearest += bestDist;
        bezierMaxNearest = std::max(bezierMaxNearest, bestDist);
    }
    bezierAvgNearest /= middlePoints.size();

    LOG_INFO("CurvePathPanel::adjustControlPointsForMultiSelect: fitting diagnostics lineLength=%.3f, totalChordLength=%.3f, middleCount=%zu, rawT=[%.3f, %.3f], clampedHead=%d, clampedTail=%d",
             length, totalChordLength, middlePoints.size(), minRawT, maxRawT, clampedHeadCount, clampedTailCount);
    LOG_INFO("CurvePathPanel::adjustControlPointsForMultiSelect: fitting diagnostics offset avgSigned=%.3f, avgAbs=%.3f, maxAbs=%.3f, positive=%d, negative=%d",
             avgPerpOffset, avgAbsPerpOffset, maxAbsOffset, positiveOffsetCount, negativeOffsetCount);
    LOG_INFO("CurvePathPanel::adjustControlPointsForMultiSelect: fitting diagnostics weightedCenter=(%.3f, %.3f), centerAlong=%.3f, centerPerp=%.3f",
             weightedCenter.x(), weightedCenter.y(), centerAlong, centerPerp);
    LOG_INFO("CurvePathPanel::adjustControlPointsForMultiSelect: fitting diagnostics leastSquares initialSSE=%.3f, initialMax=%.3f, optimizedSSE=%.3f, optimizedMax=%.3f, finalStepAlong=%.3f, finalStepPerp=%.3f",
             initialError.first, initialError.second, bestSse, bestMaxDist, stepAlong, stepPerp);
    LOG_INFO("CurvePathPanel::adjustControlPointsForMultiSelect: fitting diagnostics bezierNearest avg=%.3f, max=%.3f",
             bezierAvgNearest, bezierMaxNearest);

    cp1XSpinBox_->setValue(controlPoint1_.x());
    cp1YSpinBox_->setValue(controlPoint1_.y());
    cp2XSpinBox_->setValue(controlPoint2_.x());
    cp2YSpinBox_->setValue(controlPoint2_.y());

    LOG_INFO("CurvePathPanel::adjustControlPointsForMultiSelect: adjusted CP1=(%.2f, %.2f), CP2=(%.2f, %.2f) to fit %zu middle points, optimizedSSE=%.2f, bezierAvgNearest=%.2f",
             controlPoint1_.x(), controlPoint1_.y(), controlPoint2_.x(), controlPoint2_.y(), middlePoints.size(), bestSse, bezierAvgNearest);
}

QPointF CurvePathPanel::clampToRange(const QPointF& point, const QPointF& center, double maxOffset) {
    QPointF offset = point - center;
    double dist = std::sqrt(offset.x() * offset.x() + offset.y() * offset.y());
    if (dist > maxOffset) {
        return center + offset * (maxOffset / dist);
    }
    return point;
}

void CurvePathPanel::initializeDefaultControlPoints() {
    if (!endpointsValid_) {
        return;
    }

    // 默认控制点位置：基于起点和终点的垂直平分线
    QPointF midpoint = (startPosition_ + endPosition_) / 2.0;

    // 计算起点到终点的方向向量
    QLineF line(startPosition_, endPosition_);
    double length = line.length();

    // 默认弯曲程度：路径长度的30%
    double offset = length * 0.3;

    // 垂直方向偏移
    QLineF perpendicular = line.normalVector();
    perpendicular.setLength(offset);
    perpendicular.translate(midpoint - perpendicular.pointAt(0));

    controlPoint1_ = perpendicular.pointAt(0.3);
    controlPoint2_ = perpendicular.pointAt(0.7);

    // 更新UI显示
    cp1XSpinBox_->setValue(controlPoint1_.x());
    cp1YSpinBox_->setValue(controlPoint1_.y());
    cp2XSpinBox_->setValue(controlPoint2_.x());
    cp2YSpinBox_->setValue(controlPoint2_.y());

    updateCurveInfo();
}

QPointF CurvePathPanel::calculateBezierPoint(float t, const QPointF& p0, const QPointF& p1,
                                             const QPointF& p2, const QPointF& p3) const {
    float u = 1.0f - t;
    float tt = t * t;
    float uu = u * u;
    float uuu = uu * u;
    float ttt = tt * t;

    QPointF result;
    result.setX(uuu * p0.x() + 3 * uu * t * p1.x() + 3 * u * tt * p2.x() + ttt * p3.x());
    result.setY(uuu * p0.y() + 3 * uu * t * p1.y() + 3 * u * tt * p2.y() + ttt * p3.y());
    return result;
}

std::vector<QPointF> CurvePathPanel::generateCurvePoints() {
    sampledPoints_.clear();

    if (!endpointsValid_) {
        return sampledPoints_;
    }

    // 使用100个采样点
    const int numSamples = 100;
    for (int i = 0; i <= numSamples; ++i) {
        float t = static_cast<float>(i) / static_cast<float>(numSamples);
        QPointF point = calculateBezierPoint(t, startPosition_, controlPoint1_,
                                             controlPoint2_, endPosition_);
        sampledPoints_.push_back(point);
    }

    return sampledPoints_;
}

std::vector<QVector3D> CurvePathPanel::insertStationsAlongCurve(double spacing) const {
    std::vector<QVector3D> stations;

    if (!endpointsValid_) {
        return stations;
    }

    // 生成采样点
    std::vector<QPointF> curvePoints = sampledPoints_;
    if (curvePoints.empty()) {
        const_cast<CurvePathPanel*>(this)->generateCurvePoints();
        curvePoints = sampledPoints_;
    }

    if (curvePoints.size() < 2) {
        return stations;
    }

    // 计算曲线总长度
    double totalLength = 0.0;
    std::vector<double> segmentLengths;
    for (size_t i = 1; i < curvePoints.size(); ++i) {
        double dist = QLineF(curvePoints[i-1], curvePoints[i]).length();
        segmentLengths.push_back(dist);
        totalLength += dist;
    }

    if (totalLength < spacing * 2) {
        // 曲线太短，不插入中间站点
        return stations;
    }

    // 沿曲线累积距离插入站点，只返回中间站点（包括 x, y, z）
    // Z 轴进行线性插值（基于累积距离占总长度的比例）
    double stationSpacing = spacing;
    double totalAccumulated = stationSpacing;  // 从第一个间距开始（跳过起点）
    double curveLengthWithoutStart = totalLength - stationSpacing;  // 去掉起点后的长度

    // 预先计算每个采样点到起点的累积距离
    std::vector<double> pointDistances(curvePoints.size(), 0.0);
    double accDist = 0.0;
    pointDistances[0] = 0.0;
    for (size_t i = 1; i < curvePoints.size(); ++i) {
        accDist += QLineF(curvePoints[i-1], curvePoints[i]).length();
        pointDistances[i] = accDist;
    }

    size_t pointIndex = 1;  // 从第二个点开始
    while (totalAccumulated < totalLength) {
        // 找到 totalAccumulated 所在的线段
        while (pointIndex < curvePoints.size() && pointDistances[pointIndex] <= totalAccumulated) {
            ++pointIndex;
        }
        if (pointIndex >= curvePoints.size()) break;

        // 在 pointIndex-1 和 pointIndex 之间插值
        double segmentStart = pointDistances[pointIndex - 1];
        double segmentLength = pointDistances[pointIndex] - segmentStart;
        double ratio = (totalAccumulated - segmentStart) / segmentLength;

        double x = curvePoints[pointIndex - 1].x() +
                   ratio * (curvePoints[pointIndex].x() - curvePoints[pointIndex - 1].x());
        double y = curvePoints[pointIndex - 1].y() +
                   ratio * (curvePoints[pointIndex].y() - curvePoints[pointIndex - 1].y());

        // Z 轴基于整条曲线累积距离的比例进行线性插值
        double curveRatio = (totalAccumulated - stationSpacing) / curveLengthWithoutStart;
        double z = startZ_ + curveRatio * (endZ_ - startZ_);
        stations.push_back(QVector3D(x, y, z));

        totalAccumulated += stationSpacing;
    }

    return stations;
}

double CurvePathPanel::calculateYaw(const QPointF& prev, const QPointF& current) const {
    double dx = current.x() - prev.x();
    double dy = current.y() - prev.y();
    return qAtan2(dy, dx);
}

void CurvePathPanel::updateCurveInfo() {
    // 生成采样点
    generateCurvePoints();

    if (sampledPoints_.empty()) {
        stationCountLabel_->setText(QStringLiteral("预计站点数: --"));
        curveLengthLabel_->setText(QStringLiteral("曲线长度: -- m"));
        return;
    }

    // 计算曲线长度
    double length = 0.0;
    for (size_t i = 1; i < sampledPoints_.size(); ++i) {
        length += QLineF(sampledPoints_[i-1], sampledPoints_[i]).length();
    }

    // 计算站点数量
    double spacing = segmentSpacingBox_->value();
    int stationCount = static_cast<int>(length / spacing) + 1;
    stationCount = qMax(2, stationCount);

    stationCountLabel_->setText(QStringLiteral("预计站点数: %1").arg(stationCount));
    curveLengthLabel_->setText(QStringLiteral("曲线长度: %1 m").arg(length, 0, 'f', 2));
}

void CurvePathPanel::updatePreview() {
    // 标记需要更新
    previewDirty_ = true;
    updateCurveInfo();

    // 如果定时器未运行，启动它
    if (!previewThrottleTimer_->isActive()) {
        previewThrottleTimer_->start(PREVIEW_THROTTLE_MS);
    }
}

void CurvePathPanel::updateControlPointDisplay(const QPointF& cp1, const QPointF& cp2) {
    // 阻止信号，避免循环更新
    cp1XSpinBox_->blockSignals(true);
    cp1YSpinBox_->blockSignals(true);
    cp2XSpinBox_->blockSignals(true);
    cp2YSpinBox_->blockSignals(true);

    cp1XSpinBox_->setValue(cp1.x());
    cp1YSpinBox_->setValue(cp1.y());
    cp2XSpinBox_->setValue(cp2.x());
    cp2YSpinBox_->setValue(cp2.y());

    controlPoint1_ = cp1;
    controlPoint2_ = cp2;

    cp1XSpinBox_->blockSignals(false);
    cp1YSpinBox_->blockSignals(false);
    cp2XSpinBox_->blockSignals(false);
    cp2YSpinBox_->blockSignals(false);

    updatePreview();
}

void CurvePathPanel::setControlPoints(const QPointF& cp1, const QPointF& cp2) {
    controlPoint1_ = cp1;
    controlPoint2_ = cp2;

    // 阻止信号，避免循环更新
    cp1XSpinBox_->blockSignals(true);
    cp1YSpinBox_->blockSignals(true);
    cp2XSpinBox_->blockSignals(true);
    cp2YSpinBox_->blockSignals(true);

    cp1XSpinBox_->setValue(cp1.x());
    cp1YSpinBox_->setValue(cp1.y());
    cp2XSpinBox_->setValue(cp2.x());
    cp2YSpinBox_->setValue(cp2.y());

    cp1XSpinBox_->blockSignals(false);
    cp1YSpinBox_->blockSignals(false);
    cp2XSpinBox_->blockSignals(false);
    cp2YSpinBox_->blockSignals(false);

    updatePreview();
}

void CurvePathPanel::publishPreviewMarkers() {
    if (!markerPublisher_) {
        LOG_WARN("CurvePathPanel::publishPreviewMarkers: markerPublisher_ is null!");
        return;
    }

    LOG_INFO("CurvePathPanel::publishPreviewMarkers: START");

    // 生成曲线采样点
    generateCurvePoints();

    if (sampledPoints_.empty()) {
        LOG_INFO("CurvePathPanel::publishPreviewMarkers: sampledPoints_ is empty, clearing preview");
        markerPublisher_->clearCurvePathPreview();
        return;
    }

    LOG_INFO("CurvePathPanel::publishPreviewMarkers: sampledPoints_ has %zu points", sampledPoints_.size());

    // 生成虚拟站点位置
    double spacing = segmentSpacingBox_->value();
    std::vector<QVector3D> stationPositions = insertStationsAlongCurve(spacing);

    LOG_INFO("CurvePathPanel::publishPreviewMarkers: stationPositions has %zu positions", stationPositions.size());

    // 发布预览标记
    markerPublisher_->publishCurvePathPreview(
        startPosition_,
        endPosition_,
        controlPoint1_,
        controlPoint2_,
        sampledPoints_,
        stationPositions
    );

    LOG_INFO("CurvePathPanel::publishPreviewMarkers: DONE");
}

} // namespace forklift_nav

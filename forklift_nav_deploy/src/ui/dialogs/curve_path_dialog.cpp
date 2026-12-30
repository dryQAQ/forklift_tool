/**
 * @file curve_path_dialog.cpp
 * @brief 曲线路径编辑对话框实现
 */

#include "forklift_nav_deploy/ui/dialogs/curve_path_dialog.h"
#include "forklift_nav_deploy/manager/map_manager.h"
#include "forklift_nav_deploy/utils/logger.h"

#include <QPainter>
#include <QMessageBox>
#include <QMouseEvent>
#include <QtMath>
#include <QApplication>

namespace forklift_nav {

// ============================================================================
// CurveCanvasWidget 实现
// ============================================================================

CurveCanvasWidget::CurveCanvasWidget(QWidget* parent)
    : QWidget(parent), canvasScale_(1.0) {
    setMinimumSize(400, 300);
    setMaximumSize(600, 400);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setMouseTracking(true);

    // 默认世界坐标范围
    worldBounds_ = QRectF(-10, -10, 20, 20);
}

void CurveCanvasWidget::setEndpoints(const QPointF& start, const QPointF& end) {
    startPoint_ = start;
    endPoint_ = end;

    // 更新世界坐标范围
    double minX = qMin(start.x(), end.x()) - 5;
    double maxX = qMax(start.x(), end.x()) + 5;
    double minY = qMin(start.y(), end.y()) - 5;
    double maxY = qMax(start.y(), end.y()) + 5;
    worldBounds_ = QRectF(minX, minY, maxX - minX, maxY - minY);

    initializeDefaultControlPoints();
    updateSampledPoints();
    update();
}

void CurveCanvasWidget::setControlPoints(const QPointF& cp1, const QPointF& cp2) {
    controlPoint1_ = cp1;
    controlPoint2_ = cp2;
    updateSampledPoints();
    update();
}

void CurveCanvasWidget::initializeDefaultControlPoints() {
    // 默认控制点位置：基于起点和终点的垂直平分线
    QPointF midpoint = (startPoint_ + endPoint_) / 2.0;

    // 计算起点到终点的方向向量
    QLineF line(startPoint_, endPoint_);
    double length = line.length();

    // 默认弯曲程度：路径长度的30%
    double offset = length * 0.3;

    // 垂直方向偏移
    QLineF perpendicular = line.normalVector();
    perpendicular.setLength(offset);
    perpendicular.translate(midpoint - perpendicular.pointAt(0));

    controlPoint1_ = perpendicular.pointAt(0.3);
    controlPoint2_ = perpendicular.pointAt(0.7);
}

QPointF CurveCanvasWidget::calculateBezierPoint(float t, const QPointF& p0,
                                                 const QPointF& p1,
                                                 const QPointF& p2,
                                                 const QPointF& p3) const {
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

void CurveCanvasWidget::updateSampledPoints() {
    sampledPoints_.clear();

    // 使用100个采样点
    const int numSamples = 100;
    for (int i = 0; i <= numSamples; ++i) {
        float t = static_cast<float>(i) / static_cast<float>(numSamples);
        QPointF point = calculateBezierPoint(t, startPoint_, controlPoint1_,
                                             controlPoint2_, endPoint_);
        sampledPoints_.push_back(point);
    }
}

std::vector<QPointF> CurveCanvasWidget::getInsertedStationPositions() const {
    // 这个方法会被外部调用，获取沿曲线的站点位置
    return sampledPoints_;
}

QPointF CurveCanvasWidget::worldToCanvas(const QPointF& worldPos) const {
    QRectF canvasRect = rect();
    double scaleX = canvasRect.width() / worldBounds_.width();
    double scaleY = canvasRect.height() / worldBounds_.height();
    double scale = qMin(scaleX, scaleY);

    // 计算居中偏移
    double scaledWidth = worldBounds_.width() * scale;
    double scaledHeight = worldBounds_.height() * scale;
    double offsetX = (canvasRect.width() - scaledWidth) / 2.0;
    double offsetY = (canvasRect.height() - scaledHeight) / 2.0;

    double canvasX = (worldPos.x() - worldBounds_.left()) * scale + offsetX;
    double canvasY = (canvasRect.height() - 1) - ((worldPos.y() - worldBounds_.top()) * scale + offsetY);

    return QPointF(canvasX, canvasY);
}

QPointF CurveCanvasWidget::canvasToWorld(const QPointF& canvasPos) const {
    QRectF canvasRect = rect();
    double scaleX = canvasRect.width() / worldBounds_.width();
    double scaleY = canvasRect.height() / worldBounds_.height();
    double scale = qMin(scaleX, scaleY);

    double scaledWidth = worldBounds_.width() * scale;
    double scaledHeight = worldBounds_.height() * scale;
    double offsetX = (canvasRect.width() - scaledWidth) / 2.0;
    double offsetY = (canvasRect.height() - scaledHeight) / 2.0;

    double worldX = (canvasPos.x() - offsetX) / scale + worldBounds_.left();
    double worldY = ((canvasRect.height() - 1) - canvasPos.y() - offsetY) / scale + worldBounds_.top();

    return QPointF(worldX, worldY);
}

void CurveCanvasWidget::paintEvent(QPaintEvent* event) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    // 背景
    painter.fillRect(rect(), QColor(30, 30, 30));

    if (startPoint_.isNull() || endPoint_.isNull()) {
        painter.setPen(Qt::white);
        painter.drawText(rect(), Qt::AlignCenter, QStringLiteral("请选择起点和终点站点"));
        return;
    }

    // 绘制网格
    painter.setPen(QColor(50, 50, 50));
    for (int i = 0; i <= 10; ++i) {
        double x = rect().width() * i / 10.0;
        double y = rect().height() * i / 10.0;
        painter.drawLine(x, 0, x, rect().height());
        painter.drawLine(0, y, rect().width(), y);
    }

    // 绘制曲线
    if (!sampledPoints_.empty()) {
        QPainterPath path;
        path.moveTo(worldToCanvas(sampledPoints_.front()));

        for (size_t i = 1; i < sampledPoints_.size(); ++i) {
            path.lineTo(worldToCanvas(sampledPoints_[i]));
        }

        painter.setPen(QPen(QColor(100, 180, 255), 2));
        painter.drawPath(path);
    }

    // 绘制控制线（起点-控制点1，控制点1-控制点2，控制点2-终点）
    painter.setPen(QPen(QColor(100, 100, 100), 1, Qt::DashLine));
    painter.drawLine(worldToCanvas(startPoint_), worldToCanvas(controlPoint1_));
    painter.drawLine(worldToCanvas(controlPoint1_), worldToCanvas(controlPoint2_));
    painter.drawLine(worldToCanvas(controlPoint2_), worldToCanvas(endPoint_));

    // 绘制控制点
    painter.setBrush(QColor(255, 100, 100));
    painter.setPen(Qt::white);
    painter.drawEllipse(worldToCanvas(controlPoint1_), 8, 8);

    painter.setBrush(QColor(100, 255, 100));
    painter.setPen(Qt::white);
    painter.drawEllipse(worldToCanvas(controlPoint2_), 8, 8);

    // 绘制端点
    painter.setBrush(QColor(255, 200, 0));
    painter.setPen(Qt::white);
    painter.drawEllipse(worldToCanvas(startPoint_), 10, 10);

    painter.setBrush(QColor(0, 200, 255));
    painter.setPen(Qt::white);
    painter.drawEllipse(worldToCanvas(endPoint_), 10, 10);

    // 绘制标签
    painter.setPen(Qt::white);
    painter.setFont(QFont("Arial", 9));
    painter.drawText(worldToCanvas(startPoint_) + QPointF(12, -5), QStringLiteral("起点"));
    painter.drawText(worldToCanvas(endPoint_) + QPointF(12, -5), QStringLiteral("终点"));
    painter.drawText(worldToCanvas(controlPoint1_) + QPointF(12, -5), QStringLiteral("CP1"));
    painter.drawText(worldToCanvas(controlPoint2_) + QPointF(12, -5), QStringLiteral("CP2"));

    // 绘制说明
    painter.setPen(QColor(180, 180, 180));
    painter.drawText(rect().adjusted(5, -20, -5, 0),
                     Qt::AlignBottom | Qt::AlignLeft,
                     QStringLiteral("提示: 按住 Ctrl + 左键拖拽控制点 (CP1/CP2)"));
}

void CurveCanvasWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        // 只有按住 Ctrl 才允许拖拽控制点
        if (event->modifiers() & Qt::ControlModifier) {
            QPointF worldPos = canvasToWorld(event->pos());
            QPointF cp1Canvas = worldToCanvas(controlPoint1_);
            QPointF cp2Canvas = worldToCanvas(controlPoint2_);

            // 检测是否点击了控制点1
            if (QLineF(event->pos(), cp1Canvas).length() <= CONTROL_POINT_HIT_RADIUS) {
                dragMode_ = DragMode::CONTROL_POINT_1;
                setCursor(Qt::SizeAllCursor);
                event->accept();
                return;
            }

            // 检测是否点击了控制点2
            if (QLineF(event->pos(), cp2Canvas).length() <= CONTROL_POINT_HIT_RADIUS) {
                dragMode_ = DragMode::CONTROL_POINT_2;
                setCursor(Qt::SizeAllCursor);
                event->accept();
                return;
            }
        }
    }
    QWidget::mousePressEvent(event);
}

void CurveCanvasWidget::mouseMoveEvent(QMouseEvent* event) {
    if (dragMode_ != DragMode::NONE) {
        QPointF worldPos = canvasToWorld(event->pos());

        if (dragMode_ == DragMode::CONTROL_POINT_1) {
            controlPoint1_ = worldPos;
            updateSampledPoints();
            emit controlPoint1Changed(controlPoint1_);
        } else if (dragMode_ == DragMode::CONTROL_POINT_2) {
            controlPoint2_ = worldPos;
            updateSampledPoints();
            emit controlPoint2Changed(controlPoint2_);
        }

        update();
        event->accept();
    }
    QWidget::mouseMoveEvent(event);
}

void CurveCanvasWidget::mouseReleaseEvent(QMouseEvent* event) {
    if (dragMode_ != DragMode::NONE) {
        dragMode_ = DragMode::NONE;
        setCursor(Qt::ArrowCursor);
        event->accept();
    }
    QWidget::mouseReleaseEvent(event);
}

// ============================================================================
// CurvePathDialog 实现
// ============================================================================

CurvePathDialog::CurvePathDialog(QWidget* parent)
    : QDialog(parent), mapManager_(nullptr), currentFloor_(1) {
    setupUi();

    // 设置窗口属性
    setWindowTitle(QStringLiteral("添加曲线路径"));
    setMinimumSize(600, 550);
    setModal(true);

    // 连接信号槽
    connect(startStationIdBox_, QOverload<int>::of(&QSpinBox::valueChanged),
            this, &CurvePathDialog::onStartStationIdChanged);
    connect(endStationIdBox_, QOverload<int>::of(&QSpinBox::valueChanged),
            this, &CurvePathDialog::onEndStationIdChanged);
    connect(previewBtn_, &QPushButton::clicked,
            this, &CurvePathDialog::onPreviewClicked);
    connect(confirmBtn_, &QPushButton::clicked,
            this, &CurvePathDialog::onConfirmClicked);
    connect(cancelBtn_, &QPushButton::clicked,
            this, &CurvePathDialog::reject);
}

CurvePathDialog::~CurvePathDialog() = default;

void CurvePathDialog::setupUi() {
    QVBoxLayout* mainLayout = new QVBoxLayout(this);
    const QString stationIdSpinBoxStyle = QStringLiteral(
        "QSpinBox { color: #f5f7fa; background-color: #30353b; "
        "border: 1px solid #69727d; border-radius: 3px; padding: 3px 22px 3px 7px; }"
        "QSpinBox:focus { border-color: #4a90d9; }"
        "QSpinBox:disabled { color: #9aa4af; background-color: #252a30; }"
        "QSpinBox QLineEdit { color: #f5f7fa; background-color: #30353b; }"
        "QSpinBox::up-button, QSpinBox::down-button { background-color: #444b53; "
        "border-left: 1px solid #69727d; width: 18px; }"
        "QSpinBox::up-button:hover, QSpinBox::down-button:hover { background-color: #56616d; }");

    // ===== 站点选择区域 =====
    QGroupBox* stationGroup = new QGroupBox(QStringLiteral("站点选择"));
    QGridLayout* stationLayout = new QGridLayout(stationGroup);

    stationLayout->addWidget(new QLabel(QStringLiteral("起点站点ID:")), 0, 0);
    startStationIdBox_ = new QSpinBox();
    startStationIdBox_->setRange(1, 9999);
    startStationIdBox_->setValue(1);
    startStationIdBox_->setStyleSheet(stationIdSpinBoxStyle);
    stationLayout->addWidget(startStationIdBox_, 0, 1);

    stationLayout->addWidget(new QLabel(QStringLiteral("终点站点ID:")), 0, 2);
    endStationIdBox_ = new QSpinBox();
    endStationIdBox_->setRange(1, 9999);
    endStationIdBox_->setValue(5);
    endStationIdBox_->setStyleSheet(stationIdSpinBoxStyle);
    stationLayout->addWidget(endStationIdBox_, 0, 3);

    // 【优化】移除路径方向控件，路径属性跟随原有路径（若有）
    // 若原本有路径，则保持原有方向；若无路径，则不创建新路径

    mainLayout->addWidget(stationGroup);

    // ===== 曲线预览区域 =====
    QGroupBox* previewGroup = new QGroupBox(QStringLiteral("曲线预览"));
    QVBoxLayout* previewLayout = new QVBoxLayout(previewGroup);

    previewCanvas_ = new CurveCanvasWidget();
    previewLayout->addWidget(previewCanvas_);

    // 曲线信息
    QHBoxLayout* infoLayout = new QHBoxLayout();
    stationCountLabel_ = new QLabel(QStringLiteral("预计站点数: --"));
    curveLengthLabel_ = new QLabel(QStringLiteral("曲线长度: -- m"));
    infoLayout->addWidget(stationCountLabel_);
    infoLayout->addWidget(curveLengthLabel_);
    infoLayout->addStretch();
    previewLayout->addLayout(infoLayout);

    mainLayout->addWidget(previewGroup);

    // ===== 控制点参数区域 =====
    QGroupBox* controlPointGroup = new QGroupBox(QStringLiteral("控制点参数"));
    QGridLayout* cpLayout = new QGridLayout(controlPointGroup);

    cpLayout->addWidget(new QLabel(QStringLiteral("控制点1:")), 0, 0);
    cpLayout->addWidget(new QLabel(QStringLiteral("X:")), 0, 1);
    cp1XSpinBox_ = new QDoubleSpinBox();
    cp1XSpinBox_->setRange(-1000, 1000);
    cp1XSpinBox_->setDecimals(3);
    cp1XSpinBox_->setSingleStep(0.1);
    cpLayout->addWidget(cp1XSpinBox_, 0, 2);

    cpLayout->addWidget(new QLabel(QStringLiteral("Y:")), 0, 3);
    cp1YSpinBox_ = new QDoubleSpinBox();
    cp1YSpinBox_->setRange(-1000, 1000);
    cp1YSpinBox_->setDecimals(3);
    cp1YSpinBox_->setSingleStep(0.1);
    cpLayout->addWidget(cp1YSpinBox_, 0, 4);

    cpLayout->addWidget(new QLabel(QStringLiteral("控制点2:")), 1, 0);
    cpLayout->addWidget(new QLabel(QStringLiteral("X:")), 1, 1);
    cp2XSpinBox_ = new QDoubleSpinBox();
    cp2XSpinBox_->setRange(-1000, 1000);
    cp2XSpinBox_->setDecimals(3);
    cp2XSpinBox_->setSingleStep(0.1);
    cpLayout->addWidget(cp2XSpinBox_, 1, 2);

    cpLayout->addWidget(new QLabel(QStringLiteral("Y:")), 1, 3);
    cp2YSpinBox_ = new QDoubleSpinBox();
    cp2YSpinBox_->setRange(-1000, 1000);
    cp2YSpinBox_->setDecimals(3);
    cp2YSpinBox_->setSingleStep(0.1);
    cpLayout->addWidget(cp2YSpinBox_, 1, 4);

    mainLayout->addWidget(controlPointGroup);

    // 连接控制点坐标变化信号
    connect(cp1XSpinBox_, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &CurvePathDialog::onControlPoint1Changed);
    connect(cp1YSpinBox_, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &CurvePathDialog::onControlPoint1Changed);
    connect(cp2XSpinBox_, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &CurvePathDialog::onControlPoint2Changed);
    connect(cp2YSpinBox_, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &CurvePathDialog::onControlPoint2Changed);

    // ===== 高级参数区域 =====
    QGroupBox* advancedGroup = new QGroupBox(QStringLiteral("高级参数"));
    QHBoxLayout* advancedLayout = new QHBoxLayout(advancedGroup);

    advancedLayout->addWidget(new QLabel(QStringLiteral("站点分割间距 (m):")));
    segmentSpacingBox_ = new QDoubleSpinBox();
    segmentSpacingBox_->setRange(0.1, 10.0);
    segmentSpacingBox_->setDecimals(2);
    segmentSpacingBox_->setSingleStep(0.1);
    segmentSpacingBox_->setValue(0.1);
    advancedLayout->addWidget(segmentSpacingBox_);
    advancedLayout->addStretch();

    connect(segmentSpacingBox_, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &CurvePathDialog::onSegmentSpacingChanged);

    mainLayout->addWidget(advancedGroup);

    // ===== 按钮区域 =====
    QHBoxLayout* buttonLayout = new QHBoxLayout();
    buttonLayout->addStretch();

    previewBtn_ = new QPushButton(QStringLiteral("预览"));
    previewBtn_->setDefault(false);
    previewBtn_->setAutoDefault(false);
    buttonLayout->addWidget(previewBtn_);

    confirmBtn_ = new QPushButton(QStringLiteral("确定"));
    confirmBtn_->setDefault(true);
    buttonLayout->addWidget(confirmBtn_);

    cancelBtn_ = new QPushButton(QStringLiteral("取消"));
    cancelBtn_->setDefault(false);
    cancelBtn_->setAutoDefault(false);
    buttonLayout->addWidget(cancelBtn_);

    mainLayout->addLayout(buttonLayout);

    // 连接画布的控制点变化信号
    connect(previewCanvas_, &CurveCanvasWidget::controlPoint1Changed,
            this, [this](const QPointF& pos) {
                cp1XSpinBox_->setValue(pos.x());
                cp1YSpinBox_->setValue(pos.y());
            });
    connect(previewCanvas_, &CurveCanvasWidget::controlPoint2Changed,
            this, [this](const QPointF& pos) {
                cp2XSpinBox_->setValue(pos.x());
                cp2YSpinBox_->setValue(pos.y());
            });
}

void CurvePathDialog::onStartStationIdChanged() {
    // 更新预览
    if (validateInputs()) {
        updatePreview();
    }
}

void CurvePathDialog::onEndStationIdChanged() {
    // 更新预览
    if (validateInputs()) {
        updatePreview();
    }
}

void CurvePathDialog::onControlPoint1Changed() {
    QPointF cp1(cp1XSpinBox_->value(), cp1YSpinBox_->value());
    QPointF cp2(cp2XSpinBox_->value(), cp2YSpinBox_->value());
    previewCanvas_->setControlPoints(cp1, cp2);
    updateCurveInfo();
}

void CurvePathDialog::onControlPoint2Changed() {
    QPointF cp1(cp1XSpinBox_->value(), cp1YSpinBox_->value());
    QPointF cp2(cp2XSpinBox_->value(), cp2YSpinBox_->value());
    previewCanvas_->setControlPoints(cp1, cp2);
    updateCurveInfo();
}

void CurvePathDialog::onSegmentSpacingChanged() {
    updateCurveInfo();
}

void CurvePathDialog::onPreviewClicked() {
    if (!validateInputs()) {
        return;
    }
    updatePreview();
    QMessageBox::information(this, QStringLiteral("预览"),
                             QStringLiteral("曲线预览已更新。\n"
                                           "按住 Ctrl + 左键拖拽控制点可以调整曲线形状。"));
}

void CurvePathDialog::onConfirmClicked() {
    if (!validateInputs()) {
        return;
    }

    executeCreation();

    if (!createdStationIds_.empty()) {
        QString info = QStringLiteral("已创建 %1 个站点和 %2 条路径")
                           .arg(createdStationIds_.size())
                           .arg(createdPaths_.size());
        QMessageBox::information(this, QStringLiteral("成功"), info);

        emit curvePathCreated(createdStationIds_, createdPaths_);
        accept();
    }
}

bool CurvePathDialog::validateInputs() {
    if (!mapManager_) {
        QMessageBox::warning(this, QStringLiteral("错误"), QStringLiteral("地图管理器未设置"));
        return false;
    }

    int startId = startStationIdBox_->value();
    int endId = endStationIdBox_->value();

    // 检查站点是否存在
    if (!mapManager_->getStation(startId)) {
        QMessageBox::warning(this, QStringLiteral("错误"),
                            QStringLiteral("起点站点 %1 不存在").arg(startId));
        return false;
    }

    if (!mapManager_->getStation(endId)) {
        QMessageBox::warning(this, QStringLiteral("错误"),
                            QStringLiteral("终点站点 %1 不存在").arg(endId));
        return false;
    }

    if (startId == endId) {
        QMessageBox::warning(this, QStringLiteral("错误"),
                            QStringLiteral("起点和终点不能相同"));
        return false;
    }

    return true;
}

QPointF CurvePathDialog::getStationPosition(int stationId) const {
    if (!mapManager_) {
        return QPointF();
    }

    Station* station = mapManager_->getStation(stationId);
    if (station) {
        return QPointF(station->pose.position.x, station->pose.position.y);
    }
    return QPointF();
}

std::vector<QPointF> CurvePathDialog::generateCurvePoints() const {
    std::vector<QPointF> points;

    if (startPosition_.isNull() || endPosition_.isNull()) {
        return points;
    }

    QPointF cp1(cp1XSpinBox_->value(), cp1YSpinBox_->value());
    QPointF cp2(cp2XSpinBox_->value(), cp2YSpinBox_->value());

    const int numSamples = 100;
    for (int i = 0; i <= numSamples; ++i) {
        float t = static_cast<float>(i) / static_cast<float>(numSamples);

        float u = 1.0f - t;
        float tt = t * t;
        float uu = u * u;
        float uuu = uu * u;
        float ttt = tt * t;

        double x = uuu * startPosition_.x() + 3 * uu * t * cp1.x()
                    + 3 * u * tt * cp2.x() + ttt * endPosition_.x();
        double y = uuu * startPosition_.y() + 3 * uu * t * cp1.y()
                    + 3 * u * tt * cp2.y() + ttt * endPosition_.y();

        points.emplace_back(x, y);
    }

    return points;
}

std::vector<QPointF> CurvePathDialog::insertStationsAlongCurve(double spacing) {
    std::vector<QPointF> curvePoints = generateCurvePoints();
    std::vector<QPointF> stations;

    if (curvePoints.empty()) {
        return stations;
    }

    // 添加起点
    stations.push_back(curvePoints.front());

    // 计算沿曲线的累积距离
    double accumulated = 0;
    for (size_t i = 1; i < curvePoints.size(); ++i) {
        double segmentLength = QLineF(curvePoints[i - 1], curvePoints[i]).length();
        accumulated += segmentLength;

        if (accumulated >= spacing) {
            accumulated = 0;
            stations.push_back(curvePoints[i]);
        }
    }

    // 确保终点被添加
    if (stations.empty() || QLineF(stations.back(), curvePoints.back()).length() > 0.01) {
        stations.push_back(curvePoints.back());
    }

    return stations;
}

double CurvePathDialog::calculateYaw(const QPointF& prev, const QPointF& current) const {
    return std::atan2(current.y() - prev.y(), current.x() - prev.x());
}

void CurvePathDialog::updatePreview() {
    int startId = startStationIdBox_->value();
    int endId = endStationIdBox_->value();

    startPosition_ = getStationPosition(startId);
    endPosition_ = getStationPosition(endId);

    if (!startPosition_.isNull() && !endPosition_.isNull()) {
        // 初始化默认控制点
        QPointF cp1, cp2;
        initializeDefaultControlPoints(startPosition_, endPosition_, cp1, cp2);

        cp1XSpinBox_->setValue(cp1.x());
        cp1YSpinBox_->setValue(cp1.y());
        cp2XSpinBox_->setValue(cp2.x());
        cp2YSpinBox_->setValue(cp2.y());

        previewCanvas_->setEndpoints(startPosition_, endPosition_);
        previewCanvas_->setControlPoints(cp1, cp2);

        updateCurveInfo();
    }
}

void CurvePathDialog::updateCurveInfo() {
    double spacing = segmentSpacingBox_->value();
    std::vector<QPointF> stations = insertStationsAlongCurve(spacing);

    // 计算曲线总长度
    std::vector<QPointF> curvePoints = generateCurvePoints();
    double totalLength = 0;
    for (size_t i = 1; i < curvePoints.size(); ++i) {
        totalLength += QLineF(curvePoints[i - 1], curvePoints[i]).length();
    }

    stationCountLabel_->setText(QStringLiteral("预计站点数: %1 (含起终点)")
                                     .arg(stations.size()));
    curveLengthLabel_->setText(QStringLiteral("曲线长度: %1 m").arg(totalLength, 0, 'f', 2));
}

void CurvePathDialog::initializeDefaultControlPoints(const QPointF& start,
                                                      const QPointF& end,
                                                      QPointF& cp1,
                                                      QPointF& cp2) {
    QPointF midpoint = (start + end) / 2.0;
    QLineF line(start, end);
    double length = line.length();

    // 默认弯曲程度：路径长度的30%
    double offset = length * 0.3;

    // 垂直方向偏移
    QLineF perpendicular = line.normalVector();
    perpendicular.setLength(offset);
    perpendicular.translate(midpoint - perpendicular.pointAt(0));

    cp1 = perpendicular.pointAt(0.3);
    cp2 = perpendicular.pointAt(0.7);
}

void CurvePathDialog::executeCreation() {
    if (!mapManager_) {
        return;
    }

    createdStationIds_.clear();
    createdPaths_.clear();
    deletedPaths_.clear();

    int startId = startStationIdBox_->value();
    int endId = endStationIdBox_->value();

    double spacing = segmentSpacingBox_->value();
    std::vector<QPointF> stationPositions = insertStationsAlongCurve(spacing);

    if (stationPositions.empty()) {
        QMessageBox::warning(this, QStringLiteral("错误"),
                            QStringLiteral("未能生成有效的站点位置"));
        return;
    }

    // 【优化1】检查起点到终点之间是否存在原有路径
    Station* startStation = mapManager_->getStation(startId);
    Station* endStation = mapManager_->getStation(endId);
    bool originalPathExists = false;
    bool originalPathBidirectional = false;
    double originalPathSpeed = 20.0;
    EPathType originalPathType = EPathType::NORMAL;

    if (startStation && endStation) {
        // 检查起点站点的所有路径
        for (const auto& path : startStation->outgoingPaths) {
            if (path.toStationId == endId) {
                originalPathExists = true;
                originalPathSpeed = path.speed;
                originalPathType = path.type;

                // 检查反向路径是否存在（判断是否双向）
                for (const auto& reversePath : endStation->outgoingPaths) {
                    if (reversePath.toStationId == startId) {
                        originalPathBidirectional = true;
                        break;
                    }
                }
                break;
            }
        }
    }

    // 【优化2】如果原有路径存在，先删除它
    if (originalPathExists) {
        // 删除起点到终点的正向路径
        mapManager_->removePath(startId, endId);
        deletedPaths_.push_back({startId, endId});

        // 如果是双向，删除反向路径
        if (originalPathBidirectional) {
            mapManager_->removePath(endId, startId);
            deletedPaths_.push_back({endId, startId});
        }

        LOG_INFO("CurvePathDialog: Removed original path %d->%d (bidirectional: %d)",
                 startId, endId, originalPathBidirectional);
    }

    // 创建新站点（中间站点）- 航向角沿路径方向
    // 注意：起点站点ID=startId，终点站点ID=endId 是已存在的
    // 我们只创建中间的站点
    for (size_t i = 1; i < stationPositions.size() - 1; ++i) {
        double yaw = calculateYaw(stationPositions[i - 1], stationPositions[i]);

        // 将 yaw 转换为四元数 (绕Z轴旋转)
        double qx = 0.0;
        double qy = 0.0;
        double qz = sin(yaw / 2.0);
        double qw = cos(yaw / 2.0);

        int stationId = mapManager_->addStation(currentFloor_,
                                                 stationPositions[i].x(),
                                                 stationPositions[i].y(),
                                                 0.0,   // z
                                                 qx, qy, qz, qw);

        if (stationId >= 0) {
            createdStationIds_.push_back(stationId);
        }
    }

    // 【优化3】创建新路径
    // 路径连接顺序: startId -> 中间站点1 -> ... -> 中间站点N -> endId
    if (createdStationIds_.empty()) {
        // 没有中间站点的情况
        if (originalPathExists) {
            // 直接重建原有路径
            mapManager_->addPath(startId, endId, originalPathType, originalPathSpeed);
            createdPaths_.push_back({startId, endId});

            if (originalPathBidirectional) {
                mapManager_->addPath(endId, startId, originalPathType, originalPathSpeed);
                createdPaths_.push_back({endId, startId});
            }
        }
        // 如果原本没有路径，则不创建任何路径
    } else {
        // 有中间站点的情况
        // 1. 起点 -> 第一个中间站点
        mapManager_->addPath(startId, createdStationIds_[0], originalPathType, originalPathSpeed);
        createdPaths_.push_back({startId, createdStationIds_[0]});

        // 2. 中间站点之间
        for (size_t i = 0; i < createdStationIds_.size() - 1; ++i) {
            mapManager_->addPath(createdStationIds_[i], createdStationIds_[i + 1],
                                 originalPathType, originalPathSpeed);
            createdPaths_.push_back({createdStationIds_[i], createdStationIds_[i + 1]});
        }

        // 3. 最后一个中间站点 -> 终点
        mapManager_->addPath(createdStationIds_.back(), endId,
                            originalPathType, originalPathSpeed);
        createdPaths_.push_back({createdStationIds_.back(), endId});

        // 【优化】如果原有路径是双向，同时创建反向路径
        if (originalPathBidirectional) {
            // 反向路径: 终点 -> 最后一个中间站点
            mapManager_->addPath(endId, createdStationIds_.back(), originalPathType, originalPathSpeed);
            createdPaths_.push_back({endId, createdStationIds_.back()});

            // 反向中间站点之间
            for (size_t i = createdStationIds_.size() - 1; i > 0; --i) {
                mapManager_->addPath(createdStationIds_[i], createdStationIds_[i - 1],
                                     originalPathType, originalPathSpeed);
                createdPaths_.push_back({createdStationIds_[i], createdStationIds_[i - 1]});
            }

            // 反向路径: 第一个中间站点 -> 起点
            mapManager_->addPath(createdStationIds_[0], startId, originalPathType, originalPathSpeed);
            createdPaths_.push_back({createdStationIds_[0], startId});
        }
    }

    // 发送通知
    if (!deletedPaths_.empty()) {
        mapManager_->notifyPathsRemoved(deletedPaths_);
    }
    if (!createdStationIds_.empty()) {
        mapManager_->notifyStationsAdded(createdStationIds_);
    }
    if (!createdPaths_.empty()) {
        mapManager_->notifyPathsAdded(createdPaths_);
    }
}

} // namespace forklift_nav

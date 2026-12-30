/**
 * @file editor_layout_manager.cpp
 * @brief 编辑器UI布局管理器实现
 */
#include "forklift_nav_deploy/ui/layout/editor_layout_manager.h"
#include "forklift_nav_deploy/ui/editor_log_widget.h"
#include "forklift_nav_deploy/ui/vehicle_model_selector.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <algorithm>

namespace forklift_nav {

QString EditorLayoutManager::panelStyle() {
    return QStringLiteral(
        "QFrame#editorPanel {"
        "  background: rgba(48, 48, 48, 0.94);"
        "  border: 1px solid #666666;"
        "  border-radius: 4px;"
        "}"
        "QFrame#editorToolPanel {"
        "  background: rgba(48, 48, 48, 0.94);"
        "  border: 1px solid #666666;"
        "  border-radius: 4px;"
        "}"
        "QLabel#panelTitle { color: #ffffff; font-weight: bold; font-size: 13px; }"
        "QLabel { color: #f0f0f0; font-size: 12px; }"
        "QPushButton#chromeBtn {"
        "  color: white; background: #303030; border: 1px solid #707070; border-radius: 3px;"
        "  padding: 5px 10px; font-size: 12px; min-height: 26px;"
        "}"
        "QPushButton#chromeBtn:hover { background: #404040; border-color: #888888; }"
        "QPushButton#chromeBtn:pressed { background: #202020; border-color: #505050; }"
        "QToolButton {"
        "  color: white; background: #303030; border: 1px solid #666666; border-radius: 3px;"
        "  padding: 5px 10px; font-size: 12px; min-height: 26px;"
        "}"
        "QToolButton:checked { background: #404040; border: 1px solid #aaaaaa; }"
        "QToolButton:hover { background: #404040; border-color: #888888; }"
        "QListWidget { color: #f0f0f0; background: #383838; border: 1px solid #555; font-size: 11px; }"
        "QListWidget::item:selected { background: #505050; }"
        "QCheckBox { color: #f0f0f0; font-size: 12px; }"
        "QTableWidget { color: #f0f0f0; background: #383838; gridline-color: #555555; font-size: 11px; }"
        "QHeaderView::section { color: white; background: #404040; border: 1px solid #555; padding: 3px; }");
}

QString EditorLayoutManager::buttonStyle() {
    return QStringLiteral(
        "QPushButton#chromeBtn {"
        "  color: white; background: #303030; border: 1px solid #707070; border-radius: 3px;"
        "  padding: 5px 10px; font-size: 12px; min-height: 26px;"
        "}"
        "QPushButton#chromeBtn:hover { background: #404040; border-color: #888888; }"
        "QPushButton#chromeBtn:pressed { background: #202020; border-color: #505050; }");
}

QString EditorLayoutManager::toolButtonStyle() {
    return QStringLiteral(
        "QToolButton {"
        "  color: white; background: #303030; border: 1px solid #666666; border-radius: 3px;"
        "  padding: 5px 10px; font-size: 12px; min-height: 26px;"
        "}"
        "QToolButton:checked { background: #404040; border: 1px solid #aaaaaa; }"
        "QToolButton:hover { background: #404040; border-color: #888888; }");
}

QString EditorLayoutManager::orientationFrameStyle() {
    return QStringLiteral(
        "QFrame { background: #1a1a1a; border: 2px solid #888888; border-radius: 36px; }");
}

EditorLayoutManager::EditorLayoutManager(QObject* parent)
    : QObject(parent) {
}

EditorLayoutManager::~EditorLayoutManager() = default;

void EditorLayoutManager::initialize(QWidget* canvasRoot, QWidget* backgroundWidget,
                                     const LayoutParams& params, Profile profile) {
    canvasRoot_ = canvasRoot;
    backgroundWidget_ = backgroundWidget;
    params_ = params;
    profile_ = profile;

    createTopLeftControls();
    createToolBarControls();
    createCurvePathControls();
    if (profile_ == Profile::JsonV2) {
        createAlignControls();
        createZoneStationControls();
    }
    // 【已禁用】createTopCenterControls();
    createFloorViewControls();
    createLogControls();
    createBottomControls();

    relayout();
}

void EditorLayoutManager::setParams(const LayoutParams& params) {
    params_ = params;
    relayout();
}

void EditorLayoutManager::setSidePanel(QWidget* panel) {
    sidePanel_ = panel;
    relayout();
}

void EditorLayoutManager::createTopLeftControls() {
    if (!canvasRoot_) return;

    // 控件1: 退出编辑 + 导入点云 + 导入地图（横向排列）
    topLeftFrame_ = new QFrame(canvasRoot_);
    topLeftFrame_->setObjectName(QStringLiteral("editorToolPanel"));
    topLeftFrame_->setStyleSheet(panelStyle());

    exitEditBtn_ = new QPushButton(QStringLiteral("退出编辑"), topLeftFrame_);
    exitEditBtn_->setObjectName(QStringLiteral("chromeBtn"));
    connect(exitEditBtn_, &QPushButton::clicked, this, &EditorLayoutManager::exitEditClicked);

    importPcdBtn_ = new QPushButton(QStringLiteral("导入点云"), topLeftFrame_);
    importPcdBtn_->setObjectName(QStringLiteral("chromeBtn"));
    connect(importPcdBtn_, &QPushButton::clicked, this, &EditorLayoutManager::importPcdClicked);

    exportPcdImageBtn_ = new QPushButton(QStringLiteral("导出图片"), topLeftFrame_);
    exportPcdImageBtn_->setObjectName(QStringLiteral("chromeBtn"));
    connect(exportPcdImageBtn_, &QPushButton::clicked, this, &EditorLayoutManager::exportPcdImageClicked);

    importMapBtn_ = new QPushButton(QStringLiteral("导入地图"), topLeftFrame_);
    importMapBtn_->setObjectName(QStringLiteral("chromeBtn"));
    connect(importMapBtn_, &QPushButton::clicked, this, &EditorLayoutManager::importMapClicked);

    auto* tlLay = new QHBoxLayout(topLeftFrame_);
    tlLay->setContentsMargins(10, 6, 10, 6);
    tlLay->setSpacing(8);
    tlLay->addWidget(exitEditBtn_);
    tlLay->addWidget(importPcdBtn_);
    tlLay->addWidget(exportPcdImageBtn_);
    tlLay->addWidget(importMapBtn_);
}

void EditorLayoutManager::createToolBarControls() {
    if (!canvasRoot_) return;

    // 控件2: 添加站点（独立面板）
    toolStationFrame_ = new QFrame(canvasRoot_);
    toolStationFrame_->setObjectName(QStringLiteral("editorToolPanel"));
    toolStationFrame_->setStyleSheet(panelStyle());

    toolStationBtn_ = new QToolButton(toolStationFrame_);
    toolStationBtn_->setCheckable(true);
    toolStationBtn_->setText(QStringLiteral("添加站点"));
    connect(toolStationBtn_, &QToolButton::toggled, this, &EditorLayoutManager::toolStationToggled);

    auto* tsLay = new QVBoxLayout(toolStationFrame_);
    tsLay->setContentsMargins(10, 6, 10, 6);
    tsLay->setSpacing(0);
    tsLay->addWidget(toolStationBtn_);

    // 控件3: 添加路径（点击弹出对话框）
    toolRouteFrame_ = new QFrame(canvasRoot_);
    toolRouteFrame_->setObjectName(QStringLiteral("editorToolPanel"));
    toolRouteFrame_->setStyleSheet(panelStyle());

    toolRouteBtn_ = new QToolButton(toolRouteFrame_);
    toolRouteBtn_->setCheckable(false);  // 非切换按钮，点击弹出对话框
    toolRouteBtn_->setText(QStringLiteral("添加路径"));
    connect(toolRouteBtn_, &QToolButton::clicked,
            this, &EditorLayoutManager::toolRouteClicked);

    auto* trLay = new QVBoxLayout(toolRouteFrame_);
    trLay->setContentsMargins(10, 6, 10, 6);
    trLay->setSpacing(0);
    trLay->addWidget(toolRouteBtn_);
}

void EditorLayoutManager::createCurvePathControls() {
    if (!canvasRoot_) return;

    // 控件4: 添加曲线路径（独立面板）
    toolCurvePathFrame_ = new QFrame(canvasRoot_);
    toolCurvePathFrame_->setObjectName(QStringLiteral("editorToolPanel"));
    toolCurvePathFrame_->setStyleSheet(panelStyle());

    toolCurvePathBtn_ = new QToolButton(toolCurvePathFrame_);
    toolCurvePathBtn_->setCheckable(false);  // 非切换按钮，点击弹出对话框
    toolCurvePathBtn_->setText(QStringLiteral("添加曲线路径"));
    connect(toolCurvePathBtn_, &QToolButton::clicked, this, &EditorLayoutManager::toolCurvePathClicked);

    auto* cpLay = new QVBoxLayout(toolCurvePathFrame_);
    cpLay->setContentsMargins(10, 6, 10, 6);
    cpLay->setSpacing(0);
    cpLay->addWidget(toolCurvePathBtn_);
}

void EditorLayoutManager::createAlignControls() {
    if (!canvasRoot_) return;

    // 控件5: 对齐站点（独立面板，位于添加曲线路径下方）
    toolAlignFrame_ = new QFrame(canvasRoot_);
    toolAlignFrame_->setObjectName(QStringLiteral("editorToolPanel"));
    toolAlignFrame_->setStyleSheet(panelStyle());

    toolAlignBtn_ = new QToolButton(toolAlignFrame_);
    toolAlignBtn_->setCheckable(false);
    toolAlignBtn_->setText(QStringLiteral("对齐站点"));
    toolAlignBtn_->setToolTip(QStringLiteral("对选中的多个站点进行横向/纵向对齐"));
    connect(toolAlignBtn_, &QToolButton::clicked,
            this, &EditorLayoutManager::toolAlignClicked);

    auto* alignLay = new QVBoxLayout(toolAlignFrame_);
    alignLay->setContentsMargins(10, 6, 10, 6);
    alignLay->setSpacing(0);
    alignLay->addWidget(toolAlignBtn_);
}

void EditorLayoutManager::createZoneStationControls() {
    if (!canvasRoot_) return;

    toolZoneStationFrame_ = new QFrame(canvasRoot_);
    toolZoneStationFrame_->setObjectName(QStringLiteral("editorToolPanel"));
    toolZoneStationFrame_->setStyleSheet(panelStyle());

    toolZoneStationBtn_ = new QToolButton(toolZoneStationFrame_);
    toolZoneStationBtn_->setObjectName(QStringLiteral("zoneStationAction"));
    toolZoneStationBtn_->setCheckable(false);
    toolZoneStationBtn_->setText(QStringLiteral("区域站点"));
    toolZoneStationBtn_->setToolTip(
        QStringLiteral("按区域查看当前楼层的会员站点，点击区域高亮对应站点"));
    connect(toolZoneStationBtn_, &QToolButton::clicked,
            this, &EditorLayoutManager::toolZoneStationClicked);

    auto* zoneLay = new QVBoxLayout(toolZoneStationFrame_);
    zoneLay->setContentsMargins(10, 6, 10, 6);
    zoneLay->setSpacing(0);
    zoneLay->addWidget(toolZoneStationBtn_);
}

void EditorLayoutManager::createTopCenterControls() {
    if (!canvasRoot_) return;

    topCenterFrame_ = new QFrame(canvasRoot_);
    topCenterFrame_->setObjectName(QStringLiteral("editorPanel"));
    topCenterFrame_->setStyleSheet(panelStyle());

    // 【已禁用】标题标签
    // titleLabel_ = new QLabel(QStringLiteral("地图编辑"), topCenterFrame_);
    // titleLabel_->setObjectName(QStringLiteral("panelTitle"));
    // titleLabel_->setAlignment(Qt::AlignCenter);
    titleLabel_ = nullptr;  // 设为nullptr以避免使用

    orientationFrame_ = new QFrame(topCenterFrame_);
    orientationFrame_->setFixedSize(72, 72);
    orientationFrame_->setStyleSheet(orientationFrameStyle());

    auto* oriLay = new QVBoxLayout(orientationFrame_);
    oriLay->setContentsMargins(0, 0, 0, 0);

    auto* oriArrow = new QLabel(QStringLiteral("▼"), orientationFrame_);
    oriArrow->setAlignment(Qt::AlignCenter);
    oriArrow->setStyleSheet(QStringLiteral(
        "color: #cccccc; font-size: 22px; border: none; background: transparent;"));
    oriLay->addWidget(oriArrow);

    auto* oriCap = new QLabel(QStringLiteral("车头"), orientationFrame_);
    oriCap->setAlignment(Qt::AlignCenter);
    oriCap->setStyleSheet(QStringLiteral(
        "color: #aaaaaa; font-size: 10px; border: none; background: transparent;"));
    oriLay->addWidget(oriCap);

    auto* tcLay = new QVBoxLayout(topCenterFrame_);
    tcLay->setContentsMargins(10, 6, 10, 6);
    tcLay->setSpacing(6);
    if (titleLabel_) {
        tcLay->addWidget(titleLabel_);
    }
    tcLay->addWidget(orientationFrame_, 0, Qt::AlignHCenter);
    
}

void EditorLayoutManager::createFloorViewControls() {
    if (!canvasRoot_) return;

    // 楼层和视角选择器浮层面板（放在右上角）
    floatFloorFrame_ = new QFrame(canvasRoot_);
    floatFloorFrame_->setObjectName(QStringLiteral("editorPanel"));
    floatFloorFrame_->setStyleSheet(panelStyle());

    floorTitleLabel_ = new QLabel(QStringLiteral("楼层："), floatFloorFrame_);
    floorCombo_ = new QComboBox(floatFloorFrame_);
    connect(floorCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &EditorLayoutManager::floorSelectionChanged);

    modelTitleLabel_ = new QLabel(QStringLiteral("模型："), floatFloorFrame_);
    modelCombo_ = new VehicleModelSelector(floatFloorFrame_);
    connect(modelCombo_, &VehicleModelSelector::modelFileChanged,
            this, &EditorLayoutManager::vehicleModelChanged);
    connect(modelCombo_, &VehicleModelSelector::modelTransformChanged,
            this, &EditorLayoutManager::vehicleModelTransformChanged);
    // 导入右侧：打开“调整模型位置”对话框，微调显示模型的位置与整体旋转。
    // 按需求暂时隐藏该编辑入口（保留控件与逻辑，便于后续恢复）。
    adjustModelBtn_ = new QPushButton(QStringLiteral("调整模型位置"), floatFloorFrame_);
    adjustModelBtn_->setObjectName(QStringLiteral("modelAdjustBtn"));
    adjustModelBtn_->setToolTip(QStringLiteral("调整车体显示模型的位置和整体旋转（仅影响显示）"));
    connect(adjustModelBtn_, &QPushButton::clicked, modelCombo_,
            &VehicleModelSelector::openAdjustDialog);
    // 模型相关控件（标题、下拉框、调整按钮）暂时整体隐藏：默认模型仍按
    // ~/work/PARAM 下的 STL 自动渲染，控件与逻辑保留，后续需要时去掉 hide() 即可。
    modelTitleLabel_->hide();
    modelCombo_->hide();
    adjustModelBtn_->hide();

    viewTitleLabel_ = new QLabel(QStringLiteral("视角："), floatFloorFrame_);
    viewCombo_ = new QComboBox(floatFloorFrame_);
    viewCombo_->addItem(QStringLiteral("TopDownOrtho"), "rviz/TopDownOrtho");
    viewCombo_->addItem(QStringLiteral("XYOrbit"), "rviz/XYOrbit");
    viewCombo_->setCurrentIndex(0);
    connect(viewCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &EditorLayoutManager::viewChanged);

    auto* flLay = new QHBoxLayout(floatFloorFrame_);
    flLay->setContentsMargins(10, 6, 10, 6);
    flLay->setSpacing(8);
    // 模型选择在楼层左侧，依次为：模型、楼层、视角。
    flLay->addWidget(modelTitleLabel_);
    flLay->addWidget(modelCombo_);
    flLay->addWidget(adjustModelBtn_);
    flLay->addSpacing(10);
    flLay->addWidget(floorTitleLabel_);
    flLay->addWidget(floorCombo_);
    floorCombo_->setFixedWidth(80);
    flLay->addSpacing(10);
    flLay->addWidget(viewTitleLabel_);
    flLay->addWidget(viewCombo_);
    flLay->addStretch();
}

void EditorLayoutManager::createBottomControls() {
    if (!canvasRoot_) return;

    // 车体实时信息圆形按钮（跟随主界面风格）
    vehicleInfoBtn_ = new QPushButton(QStringLiteral("车体\n实时\n信息"), canvasRoot_);
    vehicleInfoBtn_->setFixedSize(72, 72);
    vehicleInfoBtn_->setStyleSheet(
        "QPushButton { border-radius: 36px; background: #303030; color: white; font-weight: bold; "
        "border: 2px solid #707070; }"
        "QPushButton:hover { background: #404040; }");
    connect(vehicleInfoBtn_, &QPushButton::clicked, this, &EditorLayoutManager::vehicleInfoClicked);

    // 初始化位置：普通按钮，位于“车体实时信息”按钮正上方
    initPoseBtn_ = new QPushButton(QStringLiteral("初始化位置"), canvasRoot_);
    initPoseBtn_->setObjectName(QStringLiteral("chromeBtn"));
    initPoseBtn_->setStyleSheet(buttonStyle());
    initPoseBtn_->setFixedSize(96, 32);
    initPoseBtn_->setToolTip(QStringLiteral("手动设置位姿并写入初始定位文件"));
    connect(initPoseBtn_, &QPushButton::clicked, this, &EditorLayoutManager::initPoseClicked);
}

void EditorLayoutManager::createLogControls() {
    if (!canvasRoot_) return;

    // 日志记录面板（放在楼层视角选择器下方，左右对称）
    floatLogFrame_ = new QFrame(canvasRoot_);
    floatLogFrame_->setObjectName(QStringLiteral("editorPanel"));
    floatLogFrame_->setStyleSheet(panelStyle());
    // 初始宽度，后续在relayout中动态设置为与楼层视角选择器一致

    // 创建日志控件
    logWidget_ = new EditorLogWidget(floatLogFrame_);

    auto* logLayout = new QVBoxLayout(floatLogFrame_);
    logLayout->setContentsMargins(0, 0, 0, 0);
    logLayout->setSpacing(0);
    logLayout->addWidget(logWidget_);
}

void EditorLayoutManager::relayout() {
    if (!canvasRoot_ || !backgroundWidget_) return;

    const QRect cr = canvasRoot_->rect();
    backgroundWidget_->setGeometry(cr);

    const int m = params_.margin;
    const int topRowH = params_.topRowHeight;
    const int bottomMinH = params_.bottomMinHeight;

    // 控件1: 退出编辑 + 导入点云 + 导入地图
    if (topLeftFrame_) {
        topLeftFrame_->setFixedWidth(300);
        topLeftFrame_->adjustSize();
        topLeftFrame_->resize(topLeftFrame_->width(), 60);
        topLeftFrame_->move(m, m);
        topLeftFrame_->raise();
    }

    // 控件2: 添加站点（独立面板，在退出编辑下方）
    if (toolStationFrame_) {
        toolStationFrame_->adjustSize();
        toolStationFrame_->move(topLeftFrame_->x(), topLeftFrame_->y() + topLeftFrame_->height() + m);
        toolStationFrame_->raise();
    }

    // 控件3: 添加路径（独立面板，在添加站点下方）
    if (toolRouteFrame_) {
        toolRouteFrame_->adjustSize();
        toolRouteFrame_->move(toolStationFrame_->x(), toolStationFrame_->y() + toolStationFrame_->height() + m);
        toolRouteFrame_->raise();
    }

    // 控件4: 添加曲线路径（独立面板，在添加路径下方）
    if (toolCurvePathFrame_) {
        toolCurvePathFrame_->adjustSize();
        toolCurvePathFrame_->move(toolRouteFrame_->x(), toolRouteFrame_->y() + toolRouteFrame_->height() + m);
        toolCurvePathFrame_->raise();
    }

    // 控件5: 对齐站点（独立面板，在添加曲线路径下方）
    if (toolAlignFrame_ && toolCurvePathFrame_) {
        toolAlignFrame_->adjustSize();
        toolAlignFrame_->move(toolCurvePathFrame_->x(),
                              toolCurvePathFrame_->y() + toolCurvePathFrame_->height() + m);
        toolAlignFrame_->raise();
    }

    if (toolZoneStationFrame_ && toolAlignFrame_) {
        toolZoneStationFrame_->adjustSize();
        toolZoneStationFrame_->move(toolAlignFrame_->x(),
                                    toolAlignFrame_->y() + toolAlignFrame_->height() + m);
        toolZoneStationFrame_->raise();
    }

    // 顶部中央
    if (topCenterFrame_) {
        topCenterFrame_->adjustSize();
        topCenterFrame_->move((cr.width() - topCenterFrame_->width()) / 2, m);
        topCenterFrame_->raise();
    }

    // 楼层和视角选择器放在右上角
    if (floatFloorFrame_) {
        floatFloorFrame_->adjustSize();
        floatFloorFrame_->move(cr.width() - floatFloorFrame_->width() - m, m);
        floatFloorFrame_->raise();
    }

    // 日志记录面板（放在楼层视角选择器正下方，与楼层视角选择器等宽，实现左右对称）
    if (floatFloorFrame_ && floatLogFrame_ && logWidget_) {
        // 根据日志控件的显示模式设置高度
        const int collapsedHeight = 40;  // 折叠时只显示标题栏
        const int expandedHeight = 200;  // 展开时的最大高度

        int logHeight = (logWidget_->getDisplayMode() == EditorLogWidget::DisplayMode::COLLAPSED)
                        ? collapsedHeight : expandedHeight;

        floatLogFrame_->setFixedHeight(logHeight);
        // 日志面板使用与楼层视角选择器相同的宽度，实现左右对称
        floatLogFrame_->setFixedWidth(floatFloorFrame_->width());
        floatLogFrame_->adjustSize();

        // 右边界与楼层视角选择器对齐（这样左边界也自然对齐）
        int logX = cr.width() - floatLogFrame_->width() - m;
        int logY = m + floatFloorFrame_->height() + m;
        floatLogFrame_->move(logX, logY);
        floatLogFrame_->raise();
    }

    // 车体实时信息按钮：左下角
    if (vehicleInfoBtn_) {
        vehicleInfoBtn_->move(m, cr.height() - vehicleInfoBtn_->height() - m);
        vehicleInfoBtn_->raise();
    }

    // 初始化位置按钮：车体实时信息按钮正上方
    if (initPoseBtn_) {
        const int infoTop = cr.height() - (vehicleInfoBtn_ ? vehicleInfoBtn_->height() : 0) - m;
        initPoseBtn_->move(m, std::max(m, infoTop - initPoseBtn_->height() - 8));
        initPoseBtn_->raise();
    }

    // 曲线路径浮动面板：右侧中间位置
    if (sidePanel_) {
        sidePanel_->resize(sidePanel_->width(), 600);
        int panelX = cr.width() - sidePanel_->width() - m;
        int panelY = m + floatFloorFrame_->height() + m + floatLogFrame_->height() + m;
        sidePanel_->move(panelX, panelY);
        sidePanel_->raise();
    }
}

} // namespace forklift_nav

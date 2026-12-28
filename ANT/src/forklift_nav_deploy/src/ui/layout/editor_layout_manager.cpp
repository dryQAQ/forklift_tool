/**
 * @file editor_layout_manager.cpp
 * @brief 编辑器UI布局管理器实现
 */
#include "forklift_nav_deploy/ui/layout/editor_layout_manager.h"
#include "forklift_nav_deploy/ui/editor_log_widget.h"
#include "forklift_nav_deploy/ui/vehicle_model_selector.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLayout>
#include <QAbstractItemModel>
#include <QAction>
#include <QMenu>
#include <QTimer>
#include <QToolBar>

namespace forklift_nav {

QString EditorLayoutManager::panelStyle() {
    return QStringLiteral(
        "QFrame#editorPanel {"
        "  background: rgba(48, 48, 48, 0.94);"
        "  border: 1px solid #666666;"
        "  border-radius: 4px;"
        "}"
        // 左上入口本身就是工具栏；外层 panel 负责底色/边框，工具栏只排按钮。
        "QToolBar#editorTopLeftToolBar { background: transparent; border: none; }"
        "QLabel#panelTitle { color: #ffffff; font-weight: bold; font-size: 13px; }"
        "QLabel { color: #f0f0f0; font-size: 12px; }"
        "QPushButton#chromeBtn {"
        "  color: white; background: #303030; border: 1px solid #707070; border-radius: 3px;"
        "  padding: 5px 10px; font-size: 12px; min-height: 26px;"
        "}"
        "QPushButton#chromeBtn:hover { background: #404040; }"
        "QPushButton#chromeBtn:pressed { background: #202020; }"
        "QToolButton {"
        "  color: white; background: #303030; border: 1px solid #666666; border-radius: 3px;"
        "  padding: 5px 10px; font-size: 12px; min-height: 26px;"
        "}"
        "QToolButton:checked { background: #2a2a2a; border: 1px solid #aaaaaa; }"
        "QToolButton:hover { background: #383838; }"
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
        "QPushButton#chromeBtn:hover { background: #404040; }"
        "QPushButton#chromeBtn:pressed { background: #202020; }");
}

QString EditorLayoutManager::toolButtonStyle() {
    return QStringLiteral(
        "QToolButton {"
        "  color: white; background: #303030; border: 1px solid #666666; border-radius: 3px;"
        "  padding: 5px 10px; font-size: 12px; min-height: 26px;"
        "}"
        "QToolButton:checked { background: #2a2a2a; border: 1px solid #aaaaaa; }"
        "QToolButton:hover { background: #383838; }");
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
    }
    // 【已禁用】createTopCenterControls();
    createFloorViewControls();
    createLogControls();
    createBottomControls();
    createToolActions();

    relayout();

    // 工具栏宽度依赖 QToolButton 抛光后的 sizeHint；初始化时窗口尚未 show，
    // 事件循环开始后再排一次，避免第一次布局把按钮挤到溢出菜单里。
    QTimer::singleShot(0, this, [this]() { relayout(); });
}

void EditorLayoutManager::setParams(const LayoutParams& params) {
    params_ = params;
    relayout();
}

void EditorLayoutManager::setSidePanel(QWidget* panel) {
    sidePanel_ = panel;
    relayout();
}

void EditorLayoutManager::setTopLeftPanelVisible(bool visible) {
    topLeftPanelVisible_ = visible;
    if (topLeftFrame_ != nullptr) {
        topLeftFrame_->setVisible(visible);
    }
    relayout();
}

void EditorLayoutManager::createTopLeftControls() {
    if (!canvasRoot_) return;

    // 控件1: 左上文字工具栏（导入点云 / 导出点云 / 导入地图）。
    // 入口用 QAction 建模：后续加图标只需 setIcon，菜单/快捷键也能复用同一 action。
    topLeftFrame_ = new QFrame(canvasRoot_);
    topLeftFrame_->setObjectName(QStringLiteral("editorPanel"));
    topLeftFrame_->setStyleSheet(panelStyle());

    topLeftToolBar_ = new QToolBar(topLeftFrame_);
    topLeftToolBar_->setObjectName(QStringLiteral("editorTopLeftToolBar"));
    topLeftToolBar_->setMovable(false);
    topLeftToolBar_->setFloatable(false);
    topLeftToolBar_->setToolButtonStyle(Qt::ToolButtonTextOnly);

    importPcdAction_ = new QAction(QStringLiteral("导入点云"), topLeftToolBar_);
    importPcdAction_->setObjectName(QStringLiteral("importPcdAction"));
    connect(importPcdAction_, &QAction::triggered, this,
            &EditorLayoutManager::importPcdClicked);

    exportPcdImageAction_ = new QAction(QStringLiteral("导出点云"), topLeftToolBar_);
    exportPcdImageAction_->setObjectName(QStringLiteral("exportPcdImageAction"));
    connect(exportPcdImageAction_, &QAction::triggered, this,
            &EditorLayoutManager::exportPcdImageClicked);

    importMapAction_ = new QAction(QStringLiteral("导入地图"), topLeftToolBar_);
    importMapAction_->setObjectName(QStringLiteral("importMapAction"));
    connect(importMapAction_, &QAction::triggered, this,
            &EditorLayoutManager::importMapClicked);

    // 退出编辑：暂无业务需求，action 保留在工具栏里但隐藏（隐藏不是删除）。
    exitEditAction_ = new QAction(QStringLiteral("退出编辑"), topLeftToolBar_);
    exitEditAction_->setObjectName(QStringLiteral("exitEditAction"));
    connect(exitEditAction_, &QAction::triggered, this,
            &EditorLayoutManager::exitEditClicked);

    topLeftToolBar_->addAction(importPcdAction_);
    topLeftToolBar_->addAction(exportPcdImageAction_);
    topLeftToolBar_->addAction(importMapAction_);
    topLeftToolBar_->addAction(exitEditAction_);
    exitEditAction_->setVisible(false);

    auto* tlLay = new QHBoxLayout(topLeftFrame_);
    tlLay->setContentsMargins(10, 6, 10, 6);
    tlLay->setSpacing(0);
    tlLay->addWidget(topLeftToolBar_);
}

void EditorLayoutManager::createToolBarControls() {
    if (!canvasRoot_) return;

    // 控件2: 添加站点（独立面板）
    toolStationFrame_ = new QFrame(canvasRoot_);
    toolStationFrame_->setObjectName(QStringLiteral("editorPanel"));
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
    toolRouteFrame_->setObjectName(QStringLiteral("editorPanel"));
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
    toolCurvePathFrame_->setObjectName(QStringLiteral("editorPanel"));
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

    // 控件5: 对齐站点（JSON 编辑页专用，独立面板，位于添加曲线路径下方）
    toolAlignFrame_ = new QFrame(canvasRoot_);
    toolAlignFrame_->setObjectName(QStringLiteral("editorPanel"));
    toolAlignFrame_->setStyleSheet(panelStyle());

    toolAlignBtn_ = new QToolButton(toolAlignFrame_);
    toolAlignBtn_->setCheckable(false);  // 非切换按钮，点击打开对齐弹窗
    toolAlignBtn_->setText(QStringLiteral("对齐站点"));
    connect(toolAlignBtn_, &QToolButton::clicked, this,
            &EditorLayoutManager::toolAlignStationsClicked);

    auto* alignLay = new QVBoxLayout(toolAlignFrame_);
    alignLay->setContentsMargins(10, 6, 10, 6);
    alignLay->setSpacing(0);
    alignLay->addWidget(toolAlignBtn_);
}

void EditorLayoutManager::createToolActions() {
    // 画布左侧三个按钮 + 右上楼层下拉框的 action 形式。独立运行时仍用原按钮/下拉框；
    // ant_ui 嵌入页把 action 搬到顶部工具菜单栏，并隐藏原控件。
    if (toolStationBtn_ != nullptr) {
        addStationAction_ = new QAction(QStringLiteral("添加站点"), this);
        addStationAction_->setObjectName(QStringLiteral("addStationAction"));
        addStationAction_->setCheckable(true);
        connect(addStationAction_, &QAction::toggled, toolStationBtn_,
                &QToolButton::setChecked);
        connect(toolStationBtn_, &QToolButton::toggled, addStationAction_,
                &QAction::setChecked);
    }
    if (toolRouteBtn_ != nullptr) {
        addRouteAction_ = new QAction(QStringLiteral("添加路径"), this);
        addRouteAction_->setObjectName(QStringLiteral("addRouteAction"));
        connect(addRouteAction_, &QAction::triggered, toolRouteBtn_, &QToolButton::click);
    }
    if (toolCurvePathBtn_ != nullptr) {
        addCurvePathAction_ = new QAction(QStringLiteral("添加曲线路径"), this);
        addCurvePathAction_->setObjectName(QStringLiteral("addCurvePathAction"));
        connect(addCurvePathAction_, &QAction::triggered, toolCurvePathBtn_,
                &QToolButton::click);
    }
    if (toolAlignBtn_ != nullptr) {
        addAlignStationsAction_ = new QAction(QStringLiteral("对齐站点"), this);
        addAlignStationsAction_->setObjectName(QStringLiteral("alignStationsAction"));
        connect(addAlignStationsAction_, &QAction::triggered, toolAlignBtn_,
                &QToolButton::click);
    }
    if (floorCombo_ != nullptr && canvasRoot_ != nullptr) {
        floorMenu_ = new QMenu(canvasRoot_);
        floorAction_ = new QAction(QStringLiteral("楼层：—"), this);
        floorAction_->setObjectName(QStringLiteral("floorAction"));
        floorAction_->setMenu(floorMenu_);
        connect(floorMenu_, &QMenu::aboutToShow, this,
                &EditorLayoutManager::rebuildFloorMenu);
        connect(floorMenu_, &QMenu::triggered, this, [this](QAction* action) {
            if (floorCombo_ == nullptr || action == nullptr) return;
            const int index = action->data().toInt();
            if (index >= 0 && index < floorCombo_->count()) {
                floorCombo_->setCurrentIndex(index);
            }
        });
        connect(floorCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged),
                this, [this](int) {
                    // 只更新文字/勾选，不在这里 clear()：本槽可能由 floorMenu_ 的
                    // action triggered 间接触发，清空菜单会删掉正在发信号的 action。
                    if (floorAction_ != nullptr) {
                        floorAction_->setText(
                            floorCombo_->count() > 0
                                ? QStringLiteral("楼层：%1").arg(floorCombo_->currentText())
                                : QStringLiteral("楼层：—"));
                    }
                    if (floorMenu_ == nullptr) return;
                    for (QAction* menuAction : floorMenu_->actions()) {
                        menuAction->setChecked(menuAction->data().toInt() ==
                                               floorCombo_->currentIndex());
                    }
                });
        if (QAbstractItemModel* model = floorCombo_->model()) {
            connect(model, &QAbstractItemModel::rowsInserted, this,
                    &EditorLayoutManager::rebuildFloorMenu);
            connect(model, &QAbstractItemModel::rowsRemoved, this,
                    &EditorLayoutManager::rebuildFloorMenu);
            connect(model, &QAbstractItemModel::modelReset, this,
                    &EditorLayoutManager::rebuildFloorMenu);
        }
        rebuildFloorMenu();
    }
}

void EditorLayoutManager::rebuildFloorMenu() {
    if (floorCombo_ == nullptr || floorMenu_ == nullptr) return;
    floorMenu_->clear();
    for (int index = 0; index < floorCombo_->count(); ++index) {
        QAction* action = floorMenu_->addAction(floorCombo_->itemText(index));
        action->setData(index);
        action->setCheckable(true);
        action->setChecked(index == floorCombo_->currentIndex());
    }
    if (floorAction_ != nullptr) {
        floorAction_->setText(floorCombo_->count() > 0
                                  ? QStringLiteral("楼层：%1").arg(floorCombo_->currentText())
                                  : QStringLiteral("楼层：—"));
    }
}

void EditorLayoutManager::refreshFloorAction() {
    rebuildFloorMenu();
}

void EditorLayoutManager::setCanvasToolButtonsVisible(bool visible) {
    canvasToolButtonsVisible_ = visible;
    if (toolStationFrame_ != nullptr) toolStationFrame_->setVisible(visible);
    if (toolRouteFrame_ != nullptr) toolRouteFrame_->setVisible(visible);
    if (toolCurvePathFrame_ != nullptr) toolCurvePathFrame_->setVisible(visible);
    if (toolAlignFrame_ != nullptr) toolAlignFrame_->setVisible(visible);
    relayout();
}

void EditorLayoutManager::setFloorViewControlsVisible(bool visible) {
    if (!visible && floatFloorFrame_ != nullptr && floatFloorFrame_->width() > 0) {
        hiddenFloorViewLogWidth_ = floatFloorFrame_->width();
    }
    floorViewControlsVisible_ = visible;
    if (floatFloorFrame_ != nullptr) floatFloorFrame_->setVisible(visible);
    relayout();
}

void EditorLayoutManager::setVehicleInfoButtonVisible(bool visible) {
    if (vehicleInfoBtn_ != nullptr) vehicleInfoBtn_->setVisible(visible);
    relayout();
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
    adjustModelBtn_ = new QPushButton(QStringLiteral("调整模型位置"), floatFloorFrame_);
    adjustModelBtn_->setObjectName(QStringLiteral("modelAdjustBtn"));
    adjustModelBtn_->setToolTip(QStringLiteral("调整车体显示模型的位置和整体旋转（仅影响显示）"));
    connect(adjustModelBtn_, &QPushButton::clicked, modelCombo_,
            &VehicleModelSelector::openAdjustDialog);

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
        "QPushButton { border-radius: 36px; background: #4a90d9; color: white; font-weight: bold; "
        "border: 2px solid #2d6cb5; }"
        "QPushButton:hover { background: #5a9ee8; }");
    connect(vehicleInfoBtn_, &QPushButton::clicked, this, &EditorLayoutManager::vehicleInfoClicked);
}

void EditorLayoutManager::createLogControls() {
    if (!canvasRoot_) return;

    // 默认日志浮层（放在楼层视角选择器下方）；嵌入页可 detachLogWidget() 接管。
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

EditorLogWidget* EditorLayoutManager::detachLogWidget() {
    if (!logWidget_) return nullptr;
    if (logWidgetDetached_) return logWidget_;

    logWidgetDetached_ = true;
    if (floatLogFrame_) {
        // 必须先脱离旧布局再交给新宿主，否则 QLayout 仍持有该控件。
        if (QLayout* logLayout = floatLogFrame_->layout()) {
            logLayout->removeWidget(logWidget_);
        }
        floatLogFrame_->hide();
    }
    return logWidget_;
}

void EditorLayoutManager::relayout() {
    if (!canvasRoot_ || !backgroundWidget_) return;

    const QRect cr = canvasRoot_->rect();
    backgroundWidget_->setGeometry(cr);

    const int m = params_.margin;
    const int topRowH = params_.topRowHeight;
    const int bottomMinH = params_.bottomMinHeight;

    // 控件1: 左上文字工具栏（宽度随三个 action 自适应，高度保持 60）；
    // 嵌入方接管 action 后整块面板隐藏。
    const bool showTopLeftPanel = topLeftPanelVisible_ && topLeftFrame_ != nullptr;
    if (showTopLeftPanel) {
        topLeftFrame_->adjustSize();
        // 20 = QHBoxLayout 左右边距，2 = QFrame 边框，8 = 余量：
        // 给足宽度，避免 QToolBar 把最后一个按钮移进溢出菜单。
        const int toolbarWidth = topLeftToolBar_ ? topLeftToolBar_->sizeHint().width() + 30
                                                 : topLeftFrame_->width();
        topLeftFrame_->resize(toolbarWidth, 60);
        topLeftFrame_->move(m, m);
        topLeftFrame_->raise();
    }

    // 控件2: 添加站点（独立面板；左上面板隐藏时贴画布顶部）
    if (toolStationFrame_) {
        toolStationFrame_->adjustSize();
        const int stationY =
            showTopLeftPanel ? topLeftFrame_->y() + topLeftFrame_->height() + m : m;
        toolStationFrame_->move(m, stationY);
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

    // 控件5: 对齐站点（JSON 编辑页专用，在添加曲线路径下方）
    if (toolAlignFrame_ && toolCurvePathFrame_) {
        toolAlignFrame_->adjustSize();
        toolAlignFrame_->move(toolCurvePathFrame_->x(),
                              toolCurvePathFrame_->y() + toolCurvePathFrame_->height() + m);
        toolAlignFrame_->raise();
    }

    // 顶部中央
    if (topCenterFrame_) {
        topCenterFrame_->adjustSize();
        topCenterFrame_->move((cr.width() - topCenterFrame_->width()) / 2, m);
        topCenterFrame_->raise();
    }

    // 楼层和视角选择器放在右上角（嵌入页接管楼层、隐藏模型/视角后整块隐藏）
    int logWidth = hiddenFloorViewLogWidth_;
    int logY = m;
    if (floorViewControlsVisible_ && floatFloorFrame_) {
        floatFloorFrame_->adjustSize();
        floatFloorFrame_->move(cr.width() - floatFloorFrame_->width() - m, m);
        floatFloorFrame_->raise();
        logWidth = floatFloorFrame_->width();
        logY = m + floatFloorFrame_->height() + m;
    }

    // 日志记录面板：选择器可见时贴在它下方并等宽；选择器隐藏时仍在右上角，
    // 沿用隐藏前的宽度，避免日志栏被挤成一条窄条。
    // 被嵌入页接管（detachLogWidget）后不再参与画布浮层布局。
    if (!logWidgetDetached_ && floatLogFrame_ && logWidget_) {
        // 根据日志控件的显示模式设置高度
        const int collapsedHeight = 40;  // 折叠时只显示标题栏
        const int expandedHeight = 200;  // 展开时的最大高度

        int logHeight = (logWidget_->getDisplayMode() == EditorLogWidget::DisplayMode::COLLAPSED)
                        ? collapsedHeight : expandedHeight;

        floatLogFrame_->setFixedHeight(logHeight);
        floatLogFrame_->setFixedWidth(logWidth);
        floatLogFrame_->adjustSize();

        // 右边界与楼层视角选择器对齐（这样左边界也自然对齐）
        int logX = cr.width() - floatLogFrame_->width() - m;
        floatLogFrame_->move(logX, logY);
        floatLogFrame_->raise();
    }

    // 车体实时信息按钮：左下角
    if (vehicleInfoBtn_) {
        vehicleInfoBtn_->move(m, cr.height() - vehicleInfoBtn_->height() - m);
        vehicleInfoBtn_->raise();
    }

    // 曲线路径浮动面板：右侧中间位置
    if (sidePanel_) {
        sidePanel_->resize(sidePanel_->width(), 600);
        int panelX = cr.width() - sidePanel_->width() - m;
        int panelY = (floorViewControlsVisible_ && floatFloorFrame_)
                         ? m + floatFloorFrame_->height() + m
                         : m;
        if (floatLogFrame_) panelY += floatLogFrame_->height() + m;
        sidePanel_->move(panelX, panelY);
        sidePanel_->raise();
    }
}

} // namespace forklift_nav

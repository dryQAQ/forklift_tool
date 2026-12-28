/**
 * @file editor_layout_manager.h
 * @brief 编辑器UI布局管理器
 *
 * 提供地图编辑模式的UI布局管理功能，包括：
 * - 控件创建和初始化
 * - 浮动面板定位和大小管理
 * - 响应窗口大小变化
 */
#ifndef EDITOR_LAYOUT_MANAGER_H
#define EDITOR_LAYOUT_MANAGER_H

#include <QObject>
#include <QWidget>
#include <QFrame>
#include <QPushButton>
#include <QToolButton>
#include <QComboBox>
#include <QLabel>

class QAction;
class QMenu;
class QToolBar;

namespace forklift_nav {

struct VehicleModelTransform;

class EditorLogWidget;
class VehicleModelSelector;

/**
 * @brief 编辑器UI布局管理器
 *
 * 封装编辑器模式下的所有UI控件创建和布局管理：
 * - 左上文字工具栏（导入点云/导出点云/导入地图；退出编辑保留为隐藏 action）
 * - 左侧工具按钮（添加站点/路径/曲线路径）
 * - 顶部中央（标题、方向指示器）
 * - 右上角（楼层和视角选择器）
 * - 右下角（车体实时信息按钮）
 * - 日志记录面板（默认浮层，位于楼层视角选择器下方；嵌入页可接管）
 * - 曲线路径浮动面板（右侧）
 * - 布局重排
 */
class EditorLayoutManager : public QObject {
    Q_OBJECT

public:
    enum class Profile {
        LegacyTxt,
        JsonV2
    };

    /**
     * @brief 布局参数结构
     */
    struct LayoutParams {
        int margin = 12;           // 边距
        int topRowHeight = 120;    // 顶部区域高度
        int bottomMinHeight = 200; // 底部最小高度
    };

    explicit EditorLayoutManager(QObject* parent = nullptr);
    ~EditorLayoutManager() override;

    /**
     * @brief 初始化布局管理器
     * @param canvasRoot 画布根控件
     * @param backgroundWidget 占满编辑画布的协议自有背景部件
     * @param params 布局参数
     */
    void initialize(QWidget* canvasRoot, QWidget* backgroundWidget,
                    const LayoutParams& params,
                    Profile profile = Profile::LegacyTxt);

    /**
     * @brief 执行布局重排
     */
    void relayout();

    /**
     * @brief 获取布局参数
     */
    const LayoutParams& params() const { return params_; }

    /**
     * @brief 设置布局参数
     */
    void setParams(const LayoutParams& params);

    // ========== 控件访问器 ==========
    QWidget* canvasRoot() const { return canvasRoot_; }
    QWidget* backgroundWidget() const { return backgroundWidget_; }

    // 左上工具栏控件（文字 action，暂不加图标）
    QFrame* topLeftFrame() const { return topLeftFrame_; }
    QToolBar* topLeftToolBar() const { return topLeftToolBar_; }
    /** 退出编辑：暂无业务需求，保留 action 但隐藏；恢复只需 setVisible(true)。 */
    QAction* exitEditAction() const { return exitEditAction_; }
    QAction* importPcdAction() const { return importPcdAction_; }
    QAction* exportPcdImageAction() const { return exportPcdImageAction_; }
    QAction* importMapAction() const { return importMapAction_; }

    // 工具栏控件
    QFrame* toolStationFrame() const { return toolStationFrame_; }
    QFrame* toolRouteFrame() const { return toolRouteFrame_; }
    QFrame* toolCurvePathFrame() const { return toolCurvePathFrame_; }
    /** JSON 编辑页专用：站点对齐浮动按钮；TXT 页不创建（nullptr）。 */
    QFrame* toolAlignFrame() const { return toolAlignFrame_; }
    QToolButton* toolStationBtn() const { return toolStationBtn_; }
    QToolButton* toolRouteBtn() const { return toolRouteBtn_; }
    QToolButton* toolCurvePathBtn() const { return toolCurvePathBtn_; }
    QToolButton* toolAlignBtn() const { return toolAlignBtn_; }

    // 画布控件对应的 action（嵌入页把它们接管到顶部工具菜单栏）
    QAction* addStationAction() const { return addStationAction_; }
    QAction* addRouteAction() const { return addRouteAction_; }
    QAction* addCurvePathAction() const { return addCurvePathAction_; }
    /** JSON 编辑页专用：对齐站点 action；TXT 页不创建（nullptr）。 */
    QAction* addAlignStationsAction() const { return addAlignStationsAction_; }
    QAction* floorAction() const { return floorAction_; }
    QMenu* floorMenu() const { return floorMenu_; }

    // 顶部中央控件
    QFrame* topCenterFrame() const { return topCenterFrame_; }
    QLabel* titleLabel() const { return titleLabel_; }
    QFrame* orientationFrame() const { return orientationFrame_; }

    // 楼层视角选择器
    QFrame* floatFloorFrame() const { return floatFloorFrame_; }
    QComboBox* floorCombo() const { return floorCombo_; }
    VehicleModelSelector* modelCombo() const { return modelCombo_; }
    QPushButton* adjustModelBtn() const { return adjustModelBtn_; }
    QComboBox* viewCombo() const { return viewCombo_; }

    // 日志记录面板
    QFrame* floatLogFrame() const { return floatLogFrame_; }
    EditorLogWidget* logWidget() const { return logWidget_; }

    /**
     * @brief 把日志控件从画布浮层交给嵌入方。
     *
     * 从 floatLogFrame_ 的布局中移除日志控件、隐藏该浮层，并让 relayout()
     * 不再管理日志。返回的控件不转移所有权：调用方把它加入自己的布局后，
     * Qt 父子关系随之转移。工具的日志记录仍通过 logWidget() 访问同一个控件。
     * 未调用时保持原浮层行为（独立工具）。
     */
    EditorLogWidget* detachLogWidget();

    // 曲线路径面板
    /** JSON 页面可将自己的独立属性面板放到与 TXT 曲线面板相同的位置。 */
    void setSidePanel(QWidget* panel);

    /**
     * @brief 显示/隐藏左上浮层面板。
     *
     * 嵌入方（ant_ui 页头工具栏）接管 action 时隐藏左上面板，避免同一功能出现两个入口；
     * 隐藏后「添加站点」等左侧按钮自动贴到画布顶部。
     */
    void setTopLeftPanelVisible(bool visible);

    /**
     * @brief 显示/隐藏画布左侧工具浮动按钮。
     *
     * JSON 页包含 添加站点/添加路径/添加曲线路径/对齐站点；TXT 页没有对齐站点。
     * 嵌入方把这些入口接管为顶部菜单栏/左侧栏 action 后隐藏，避免重复入口。
     */
    void setCanvasToolButtonsVisible(bool visible);

    /**
     * @brief 显示/隐藏右上角「楼层/模型/视角」选择浮层。
     *
     * 嵌入方把楼层接管为顶部菜单栏 action、并隐藏模型与视角控件后调用。
     * 独立运行时操作日志面板仍在右上角，宽度沿用隐藏前的选择器宽度；
     * 嵌入页调用 detachLogWidget() 后日志不再由本类定位。
     */
    void setFloorViewControlsVisible(bool visible);

    /** @brief 显示/隐藏右下角「车体实时信息」按钮。 */
    void setVehicleInfoButtonVisible(bool visible);

    /** @brief 楼层下拉框被程序化重建后，刷新楼层 action 的菜单与文字。 */
    void refreshFloorAction();

    // 右下角按钮
    QPushButton* vehicleInfoBtn() const { return vehicleInfoBtn_; }

signals:
    void exitEditClicked();
    void importPcdClicked();
    void importMapClicked();
    void exportPcdImageClicked();
    void toolStationToggled(bool on);
    void toolRouteClicked();
    void toolRouteToggled(bool on);
    void toolCurvePathClicked();
    /** JSON 编辑页专用：画布「对齐站点」按钮 / action 被触发。 */
    void toolAlignStationsClicked();
    void floorSelectionChanged(int index);
    /** 车体显示模型文件变化；空字符串表示不显示模型。 */
    void vehicleModelChanged(const QString& path);
    /** 车体模型位置/旋转/缩放调整变化。 */
    void vehicleModelTransformChanged(const forklift_nav::VehicleModelTransform& transform);
    void viewChanged(int index);
    void vehicleInfoClicked();

private:
    void createTopLeftControls();
    void createToolBarControls();
    void createToolActions();
    void createTopCenterControls();
    void createFloorViewControls();
    void createLogControls();
    void createBottomControls();
    void rebuildFloorMenu();

    static QString panelStyle();
    static QString buttonStyle();
    static QString toolButtonStyle();
    static QString orientationFrameStyle();

    // 曲线路径控件创建
    void createCurvePathControls();
    /** JSON 编辑页专用：对齐站点浮动按钮（TXT 页不创建）。 */
    void createAlignControls();

    LayoutParams params_;
    Profile profile_ = Profile::LegacyTxt;
    QWidget* canvasRoot_ = nullptr;
    QWidget* backgroundWidget_ = nullptr;
    /** 左上浮层面板是否显示；嵌入方接管 action 后置 false。 */
    bool topLeftPanelVisible_ = true;

    // 左上工具栏（文字 action）
    QFrame* topLeftFrame_ = nullptr;
    QToolBar* topLeftToolBar_ = nullptr;
    QAction* exitEditAction_ = nullptr;
    QAction* importPcdAction_ = nullptr;
    QAction* exportPcdImageAction_ = nullptr;
    QAction* importMapAction_ = nullptr;

    // 工具栏
    QFrame* toolStationFrame_ = nullptr;
    QFrame* toolRouteFrame_ = nullptr;
    QFrame* toolCurvePathFrame_ = nullptr;
    /** JSON 编辑页专用；TXT 页保持 nullptr。 */
    QFrame* toolAlignFrame_ = nullptr;
    QToolButton* toolStationBtn_ = nullptr;
    QToolButton* toolRouteBtn_ = nullptr;
    QToolButton* toolCurvePathBtn_ = nullptr;
    QToolButton* toolAlignBtn_ = nullptr;
    QAction* addStationAction_ = nullptr;
    QAction* addRouteAction_ = nullptr;
    QAction* addCurvePathAction_ = nullptr;
    /** JSON 编辑页专用；TXT 页保持 nullptr。 */
    QAction* addAlignStationsAction_ = nullptr;
    QAction* floorAction_ = nullptr;
    QMenu* floorMenu_ = nullptr;
    /** 画布左侧工具按钮是否显示；嵌入页接管后置 false。 */
    bool canvasToolButtonsVisible_ = true;    /** 右上角楼层/模型/视角浮层是否显示；嵌入页接管后置 false。 */
    bool floorViewControlsVisible_ = true;
    /** 选择器隐藏后日志浮层沿用的宽度（隐藏前记录；仅独立运行时使用）。 */
    int hiddenFloorViewLogWidth_ = 420;

    // 顶部中央
    QFrame* topCenterFrame_ = nullptr;
    QLabel* titleLabel_ = nullptr;
    QFrame* orientationFrame_ = nullptr;

    // 楼层视角选择器
    QFrame* floatFloorFrame_ = nullptr;
    QLabel* floorTitleLabel_ = nullptr;
    QComboBox* floorCombo_ = nullptr;
    QLabel* modelTitleLabel_ = nullptr;
    VehicleModelSelector* modelCombo_ = nullptr;
    QPushButton* adjustModelBtn_ = nullptr;
    QLabel* viewTitleLabel_ = nullptr;
    QComboBox* viewCombo_ = nullptr;

    // 日志记录面板（默认放在楼层视角选择器下方；可被嵌入页接管）
    QFrame* floatLogFrame_ = nullptr;
    EditorLogWidget* logWidget_ = nullptr;
    /** true 表示日志控件已交给嵌入方，relayout() 不再定位浮层。 */
    bool logWidgetDetached_ = false;

    QWidget* sidePanel_ = nullptr;

    // 右下角
    QPushButton* vehicleInfoBtn_ = nullptr;
};

} // namespace forklift_nav

#endif // EDITOR_LAYOUT_MANAGER_H

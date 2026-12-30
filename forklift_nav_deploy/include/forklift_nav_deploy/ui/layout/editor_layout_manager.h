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

namespace forklift_nav {

struct VehicleModelTransform;

class EditorLogWidget;
class VehicleModelSelector;

/**
 * @brief 编辑器UI布局管理器
 *
 * 封装编辑器模式下的所有UI控件创建和布局管理：
 * - 左侧工具栏（退出编辑、导入点云/地图、添加站点/路径）
 * - 顶部中央（标题、方向指示器）
 * - 右上角（楼层和视角选择器）
 * - 右下角（车体实时信息按钮）
 * - 日志记录面板（楼层视角选择器下方，左右对称）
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

    // 顶部左侧控件
    QFrame* topLeftFrame() const { return topLeftFrame_; }
    QPushButton* exitEditBtn() const { return exitEditBtn_; }
    QPushButton* importPcdBtn() const { return importPcdBtn_; }
    QPushButton* importMapBtn() const { return importMapBtn_; }
    QPushButton* exportPcdImageBtn() const { return exportPcdImageBtn_; }

    // 工具栏控件
    QFrame* toolStationFrame() const { return toolStationFrame_; }
    QFrame* toolRouteFrame() const { return toolRouteFrame_; }
    QFrame* toolCurvePathFrame() const { return toolCurvePathFrame_; }
    QFrame* toolAlignFrame() const { return toolAlignFrame_; }
    QFrame* toolZoneStationFrame() const { return toolZoneStationFrame_; }
    QToolButton* toolStationBtn() const { return toolStationBtn_; }
    QToolButton* toolRouteBtn() const { return toolRouteBtn_; }
    QToolButton* toolCurvePathBtn() const { return toolCurvePathBtn_; }
    QToolButton* toolAlignBtn() const { return toolAlignBtn_; }
    QToolButton* toolZoneStationBtn() const { return toolZoneStationBtn_; }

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

    // 曲线路径面板
    /** JSON 页面可将自己的独立属性面板放到与 TXT 曲线面板相同的位置。 */
    void setSidePanel(QWidget* panel);

    // 右下角按钮
    QPushButton* vehicleInfoBtn() const { return vehicleInfoBtn_; }
    QPushButton* initPoseBtn() const { return initPoseBtn_; }

signals:
    void exitEditClicked();
    void importPcdClicked();
    void importMapClicked();
    void exportPcdImageClicked();
    void toolStationToggled(bool on);
    void toolRouteClicked();
    void toolRouteToggled(bool on);
    void toolCurvePathClicked();
    void toolAlignClicked();
    void toolZoneStationClicked();
    void floorSelectionChanged(int index);
    /** 车体显示模型文件变化；空字符串表示不显示模型。 */
    void vehicleModelChanged(const QString& path);
    /** 车体模型位置/旋转/缩放调整变化。 */
    void vehicleModelTransformChanged(const forklift_nav::VehicleModelTransform& transform);
    void viewChanged(int index);
    void vehicleInfoClicked();
    void initPoseClicked();

private:
    void createTopLeftControls();
    void createToolBarControls();
    void createTopCenterControls();
    void createFloorViewControls();
    void createLogControls();
    void createBottomControls();

    static QString panelStyle();
    static QString buttonStyle();
    static QString toolButtonStyle();
    static QString orientationFrameStyle();

    // 曲线路径控件创建
    void createCurvePathControls();
    // 站点对齐控件创建（仅 JSON 页面）
    void createAlignControls();
    // 区域站点入口（仅 JSON 页面）
    void createZoneStationControls();

    LayoutParams params_;
    Profile profile_ = Profile::LegacyTxt;
    QWidget* canvasRoot_ = nullptr;
    QWidget* backgroundWidget_ = nullptr;

    // 顶部左侧
    QFrame* topLeftFrame_ = nullptr;
    QPushButton* exitEditBtn_ = nullptr;
    QPushButton* importPcdBtn_ = nullptr;
    QPushButton* importMapBtn_ = nullptr;
    QPushButton* exportPcdImageBtn_ = nullptr;

    // 工具栏
    QFrame* toolStationFrame_ = nullptr;
    QFrame* toolRouteFrame_ = nullptr;
    QFrame* toolCurvePathFrame_ = nullptr;
    QFrame* toolAlignFrame_ = nullptr;
    QFrame* toolZoneStationFrame_ = nullptr;
    QToolButton* toolStationBtn_ = nullptr;
    QToolButton* toolRouteBtn_ = nullptr;
    QToolButton* toolCurvePathBtn_ = nullptr;
    QToolButton* toolAlignBtn_ = nullptr;
    QToolButton* toolZoneStationBtn_ = nullptr;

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

    // 日志记录面板（放在楼层视角选择器下方，左右对称）
    QFrame* floatLogFrame_ = nullptr;
    EditorLogWidget* logWidget_ = nullptr;

    QWidget* sidePanel_ = nullptr;

    // 右下角
    QPushButton* vehicleInfoBtn_ = nullptr;
    QPushButton* initPoseBtn_ = nullptr;
};

} // namespace forklift_nav

#endif // EDITOR_LAYOUT_MANAGER_H

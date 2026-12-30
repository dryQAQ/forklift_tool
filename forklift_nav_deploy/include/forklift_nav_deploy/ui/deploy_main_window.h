/**
 * @file deploy_main_window.h
 * @brief 部署主界面：整窗为 RViz，控件仅浮层叠加（仅显示，不可编辑）
 */
#ifndef FORKLIFT_NAV_DEPLOY_DEPLOY_MAIN_WINDOW_H
#define FORKLIFT_NAV_DEPLOY_DEPLOY_MAIN_WINDOW_H

#include <QMainWindow>
#include <QResizeEvent>
#include "forklift_nav_deploy/ui/render_snapshot.h"

class QComboBox;
class QCloseEvent;
class QFrame;
class QLabel;
class QPushButton;
class QStackedWidget;
class QWidget;

namespace forklift_nav {

class EditorProtocolHost;
class VehicleModelSelector;
class RvizEmbedWidget;
class VehicleErrorMonitor;
class VehicleErrorWidget;
class NdtInitPoseWriter;

class DeployMainWindow : public QMainWindow {
  Q_OBJECT

public:
  explicit DeployMainWindow(const QString& mapDir = QString(), QWidget* parent = nullptr);
  ~DeployMainWindow() override;

protected:
  void resizeEvent(QResizeEvent* event) override;
  void closeEvent(QCloseEvent* event) override;

private slots:
  void showDeployView();
  void onMapEditClicked();
  void onEditorPageShown();  // 切换到编辑模式后：设置 render_panel_ 焦点
  void onVehicleParamsClicked();
  void onVehicleTaskClicked();
  void onVehicleConfigClicked();
  void onVehicleInfoClicked();
  void onInitPoseClicked();  // 打开“初始化位置”对话框
  void onFloorChanged(int index);
  void onViewChanged(int index);  // 视角切换

private:
  void setupUi();
  void layoutOverlays();
  void showDeployOverlays();   // 显示主界面浮层控件
  void hideDeployOverlays();   // 隐藏主界面浮层控件
  void refreshDeployMapMarkers();  // 刷新主界面地图标记
  void updateFloorCombo();         // 更新楼层选择器

  // 延迟创建/释放编辑器页面
  void createEditorPageIfNeeded();   // 延迟创建编辑器页面
  void releaseEditorPage();          // 释放编辑器页面资源

  // 主界面 rviz 延迟加载（按需创建/释放）
  void createDeployRvizIfNeeded();    // 延迟创建主界面 rviz
  void releaseDeployRviz();           // 释放主界面 rviz 资源

  QString mapDir_;

  QStackedWidget* stack_;
  QWidget* deployPage_;
  EditorProtocolHost* editorPage_;  // 延迟创建，内部持有 TXT/JSON 两个独立编辑会话

  QWidget* canvasRoot_;
  RvizEmbedWidget* rvizWidget_;

  QFrame* topBarFrame_;
  QPushButton* mapEditBtn_;
  QPushButton* vehicleParamsBtn_;
  QPushButton* vehicleTaskBtn_;
  QPushButton* vehicleConfigBtn_;

  QFrame* floatFloorFrame_;
  QLabel* floorTitleLabel_;
  QComboBox* floorCombo_;
  QLabel* viewTitleLabel_;    // 视角标题
  QComboBox* viewCombo_;      // 视角切换下拉框
  QLabel* modelTitleLabel_;                  // 模型标题
  VehicleModelSelector* vehicleModelSelector_;  // 车体显示模型选择
  QPushButton* adjustModelBtn_;              // 调整模型位置

  QPushButton* vehicleInfoBtn_;
  QPushButton* initPoseBtn_;  // 初始化位置：把车辆当前位姿写入 NDT 初始定位文件
  VehicleErrorMonitor* vehicleErrorMonitor_;
  QString stateConstraintsPath_;
  VehicleErrorWidget* vehicleErrorWidget_;
  NdtInitPoseWriter* ndtInitPoseWriter_;
  RenderSnapshot renderSnapshot_;
  bool hasRenderSnapshot_ = false;
};

}  // namespace forklift_nav

#endif

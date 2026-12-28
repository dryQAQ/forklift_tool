/**
 * @file map_view_window.h
 * @brief 地图视图窗口：把 GlMapView 接到工具的地图数据上
 *
 * 这是 W1 的可运行验证入口，也是后续 W4「交互等价」的宿主：
 *   - 打开地图目录（JSON v2 六个文件）
 *   - 楼层切换、视角切换、适应视图
 *   - 用工具自己的 Marker 生成器驱动渲染
 *
 * 工具源码未参与编译时（-DANT_UI_WITH_TOOL=OFF），退化为提示页。
 */
#ifndef ANT_UI_VIEW_MAP_VIEW_WINDOW_H
#define ANT_UI_VIEW_MAP_VIEW_WINDOW_H

#include <QString>

#include "ant_ui/ui/ant_dialog.h"

class QComboBox;
class QLabel;
class QPushButton;

namespace ant_ui
{
namespace view
{

class GlMapView;

class MapViewWindow : public ui::AntDialog
{
  Q_OBJECT

public:
  explicit MapViewWindow(QWidget* parent = nullptr);
  ~MapViewWindow() override;

  /** @brief 打开地图目录并渲染；供外部（菜单、测试）调用。 */
  bool openDirectory(const QString& directory, QString* error = nullptr);

  /** @brief 最近一次加载的节点数与生成的 Marker 数（用于冒烟测试与状态显示）。 */
  int renderedNodeCount() const;
  int renderedMarkerCount() const;
  /** @brief 已加载的点云点数（0 表示没有点云）。 */
  int renderedPointCount() const;

private:
  void setupUi();
  void chooseDirectory();
  void reloadMarkers();
  void updateFloors();
  void fitToMap();
  void loadSiblingPointCloud(const QString& directory);

  GlMapView* view_{nullptr};
  QComboBox* floorCombo_{nullptr};
  QComboBox* viewCombo_{nullptr};
  QPushButton* openButton_{nullptr};
  QPushButton* fitButton_{nullptr};
  QLabel* statusLabel_{nullptr};

  // 工具类型只在实现文件里出现，避免头文件污染
  struct DocumentState;
  DocumentState* document_{nullptr};
  int currentFloor_{1};
};

}  // namespace view
}  // namespace ant_ui

#endif  // ANT_UI_VIEW_MAP_VIEW_WINDOW_H

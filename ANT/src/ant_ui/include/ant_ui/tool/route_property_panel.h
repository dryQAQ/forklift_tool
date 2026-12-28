/**
 * @file route_property_panel.h
 * @brief 部署工具右侧「路线」属性页
 *
 * 按当前画布选区展示站点关联路线；没有站点选区时展示全部路线。列表支持
 * 范围（关联/全部）与关键字筛选；「楼层」筛选行已按 UI 要求隐藏（控件与代码
 * 保留、始终为「全部楼层」，不参与用户过滤）。选中一条路线后，用单一文本视图
 * 显示该路线已设置的属性（空值/未设置字段不显示，每行之间空出 0.3 倍行距）；
 * 路线属性只读，修改仍走
 * 「修改路线属性」对话框。
 *
 * 页面本身不复制任何地图编辑逻辑：路线数据/操作全部通过
 * `forklift_nav::JsonEditorWidget` 的宿主桥接接口完成。
 */
#ifndef ANT_UI_TOOL_ROUTE_PROPERTY_PANEL_H
#define ANT_UI_TOOL_ROUTE_PROPERTY_PANEL_H

#include <QString>
#include <QVector>
#include <QWidget>

#include "forklift_nav_deploy/ui/json_editor_widget.h"

class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QPushButton;

namespace ant_ui
{
namespace tool
{

class RoutePropertyPanel : public QWidget
{
  Q_OBJECT

public:
  explicit RoutePropertyPanel(forklift_nav::JsonEditorWidget* editor,
                              QWidget* parent = nullptr);

  QSize sizeHint() const override;
  /** @brief 重新应用当前 display.theme_station_route_* 配色（设置保存后立即生效）。 */
  void refreshTheme();

public slots:
  /** @brief 按当前选区/文档重新加载范围、筛选项、列表与详情。 */
  void refresh();
  /** @brief 有站点选区时默认切到「选中站点关联」，无选区时只能看全部。 */
  void refreshScopeForSelection();

private:
  void buildUi();
  /** @brief 以基础样式表 + 当前主题派生样式重新设置本页样式。 */
  void applyThemeStyle();
  /** @brief 按当前范围收集可见路线（不做楼层/关键字过滤）。 */
  QVector<forklift_nav::JsonEditorWidget::RouteInfo> scopedRoutes() const;
  /**
   * @brief 重建楼层筛选项，尽量保留当前选择。
   *
   * 楼层筛选行已隐藏：控件仍维护选项，但默认停在「全部楼层」、
   * 不参与用户过滤；保留实现便于以后恢复入口。
   */
  void rebuildFloorFilter(
      const QVector<forklift_nav::JsonEditorWidget::RouteInfo>& routes);
  /** @brief 按楼层/关键字过滤并重填列表，尽量保留当前路线。 */
  void rebuildRouteList(
      const QVector<forklift_nav::JsonEditorWidget::RouteInfo>& routes);
  void updateDetails();
  void updateButtons();
  void clearDetails();
  void setDetailValue(QLabel* label, const QString& text);
  const forklift_nav::JsonEditorWidget::RouteInfo* currentRouteInfo() const;

  forklift_nav::JsonEditorWidget* editor_{nullptr};
  QString baseStyleSheet_;

  QComboBox* scopeCombo_{nullptr};
  /** 楼层筛选控件：已隐藏、不加入表单布局；保留供恢复入口使用。 */
  QComboBox* floorCombo_{nullptr};
  QLineEdit* searchEdit_{nullptr};
  QLabel* stateLabel_{nullptr};
  QLabel* listCountLabel_{nullptr};
  QListWidget* list_{nullptr};

  // 隐藏的「路线信息」摘要字段（控件与刷新逻辑保留，便于以后恢复入口）。
  QLabel* idValue_{nullptr};
  QLabel* fromValue_{nullptr};
  QLabel* toValue_{nullptr};
  QLabel* nameValue_{nullptr};
  QLabel* speedValue_{nullptr};
  QLabel* floorValue_{nullptr};
  QLabel* lengthValue_{nullptr};
  /** 路线属性只读文本视图：展示选中路线已设置的字段，未设置的不输出。 */
  QLabel* propertyTextLabel_{nullptr};

  QPushButton* modifyBtn_{nullptr};
  QPushButton* curveBtn_{nullptr};
  QPushButton* deleteBtn_{nullptr};

  /** 当前列表里实际显示的路线（已应用范围+楼层+关键字过滤）。 */
  QVector<forklift_nav::JsonEditorWidget::RouteInfo> visibleRoutes_;
  QString currentRouteKey_;
};

} // namespace tool
} // namespace ant_ui

#endif // ANT_UI_TOOL_ROUTE_PROPERTY_PANEL_H

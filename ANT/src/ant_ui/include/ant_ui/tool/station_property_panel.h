/**
 * @file station_property_panel.h
 * @brief 部署工具右侧「站点」属性页
 *
 * 显示当前选中站点的 ID / 名称 / 位姿 / 四元数 / 楼层以及已配置属性，默认只读
 * 展示；「只读」状态行右侧的「修改」按钮可进入编辑（同一位置换成保存/取消）。
 * 下方提供「站点操作」与「属性操作」，全部复用工具右键菜单/对话框。
 */
#ifndef ANT_UI_TOOL_STATION_PROPERTY_PANEL_H
#define ANT_UI_TOOL_STATION_PROPERTY_PANEL_H

#include <QString>
#include <QVector>
#include <QWidget>

class QAbstractSpinBox;
class QDoubleSpinBox;
class QGridLayout;
class QJsonObject;
class QLabel;
class QLineEdit;
class QMenu;
class QPushButton;
class QResizeEvent;
class QSpinBox;
class QToolButton;
class QVBoxLayout;

namespace forklift_nav
{
class JsonEditorWidget;
}

namespace ant_ui
{
namespace tool
{

class StationPropertyPanel : public QWidget
{
  Q_OBJECT

public:
  explicit StationPropertyPanel(forklift_nav::JsonEditorWidget* editor,
                                QWidget* parent = nullptr);

  QSize sizeHint() const override;
  /** @brief 重新应用当前 display.theme_station_route_* 配色（设置保存后立即生效）。 */
  void refreshTheme();

  /**
   * @brief 把编辑态草稿写回内存地图（「保存」按钮与页面 Ctrl+S 共用）。
   *
   * 数字框都关了键盘跟踪，且本页按钮一律不抢焦点：用户只输入、不回车时，改动
   * 还停在输入框文字里，value() 仍是旧值。这里先把文字解析进控件，再与文档
   * 比较后写回，避免「保存」把楼层之类改回原值。
   * @return 没有草稿或写回成功返回 true；写回失败返回 false（已弹提示）。
   */
  bool commitPendingEdit();

signals:
  /** @brief 在站点页按 Ctrl+S：请求宿主走页面统一的保存链路。 */
  void saveRequested();
  /** @brief 需要向用户给出一条非阻塞的简短操作提示（底部状态条）。 */
  void noticeRequested(const QString& text);

public slots:
  /** @brief 按当前选区/工作区重新刷新（选区、文档、换图时调用）。 */
  void refresh();

protected:
  /** @brief 面板宽度变化时重新计算操作按钮列数，窄屏改单列避免横向被裁切。 */
  void resizeEvent(QResizeEvent* event) override;

private:
  enum class Mode
  {
    Empty,   // 未打开地图 / 未选中 / 站点已不存在
    Locked,  // 单选，只读
    Editing, // 单选，编辑中
    Multi    // 多选
  };

  void buildUi();
  /** @brief 以基础样式表 + 当前主题派生样式重新设置本页样式。 */
  void applyThemeStyle();
  void loadRecord(const QJsonObject& record);
  QJsonObject buildRecord() const;
  /** @brief 把输入框里的文字解析进数字框（键盘跟踪关闭时必须显式提交）。 */
  void commitFieldText();
  void clearFields();
  void setMode(Mode mode);
  void setFieldsEditable(bool editable);
  void setFieldsEnabled(bool enabled);
  void setStatus(const QString& text, const QString& color);
  void beginEdit();
  void finishEdit();
  void cancelEdit();
  void refreshOperationButtons();
  void refreshAttributeList();
  /** @brief 按当前可用宽度在单列/两列之间重排操作按钮。 */
  void updateResponsiveGrids();

  forklift_nav::JsonEditorWidget* editor_{nullptr};
  Mode mode_{Mode::Empty};
  QString currentStationId_;
  QString baseStyleSheet_;

  QLineEdit* idEdit_{nullptr};
  QLineEdit* nameEdit_{nullptr};
  QDoubleSpinBox* xSpin_{nullptr};
  QDoubleSpinBox* ySpin_{nullptr};
  QDoubleSpinBox* zSpin_{nullptr};
  QDoubleSpinBox* qxSpin_{nullptr};
  QDoubleSpinBox* qySpin_{nullptr};
  QDoubleSpinBox* qzSpin_{nullptr};
  QDoubleSpinBox* qwSpin_{nullptr};
  QSpinBox* floorSpin_{nullptr};

  QLabel* statusLabel_{nullptr};
  QPushButton* editBtn_{nullptr};
  QPushButton* saveBtn_{nullptr};
  QPushButton* cancelBtn_{nullptr};
  QPushButton* deleteBtn_{nullptr};
  QPushButton* modifyStationBtn_{nullptr};
  QPushButton* deletePathsBtn_{nullptr};
  QPushButton* modifyPathsBtn_{nullptr};
  QPushButton* floorBtn_{nullptr};
  QPushButton* straightPathBtn_{nullptr};
  QPushButton* curvePathBtn_{nullptr};
  QPushButton* alignPrePointBtn_{nullptr};
  QToolButton* regionBtn_{nullptr};
  QMenu* regionMenu_{nullptr};
  QVector<QPushButton*> addAttributeButtons_;
  QVector<QWidget*> operationGridButtons_;
  QGridLayout* operationGrid_{nullptr};
  QGridLayout* attributeGrid_{nullptr};
  int operationGridColumns_{0};
  int attributeGridColumns_{0};
  QVBoxLayout* attributeListLayout_{nullptr};
};

} // namespace tool
} // namespace ant_ui

#endif // ANT_UI_TOOL_STATION_PROPERTY_PANEL_H

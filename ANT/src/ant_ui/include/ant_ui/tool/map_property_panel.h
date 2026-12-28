/**
 * @file map_property_panel.h
 * @brief 部署工具右侧「属性」栏
 */
#ifndef ANT_UI_TOOL_MAP_PROPERTY_PANEL_H
#define ANT_UI_TOOL_MAP_PROPERTY_PANEL_H

#include <QMap>
#include <QPointF>
#include <QString>
#include <QWidget>

class QGridLayout;
class QHBoxLayout;
class QLabel;
class QPushButton;
class QVBoxLayout;

namespace ant_ui
{
namespace tool
{

struct MapProperties;

/**
 * @brief 「点云坐标系」分区的只读内容。
 *
 * 背景：JSON v2 多楼层地图的各楼层使用各自独立的坐标帧，导入点云沿用 PCD
 * 原始坐标。这个分区曾把"点云范围 / 本层地图范围 / 相距多少米 / 更像哪一层"
 * 常驻显示，避免"明明同一层却不在同一点"只能靠猜；当前按需求隐藏，数据仍持续
 * 刷新并供操作日志使用，恢复显示只需去掉 `map_property_panel.cpp` 中的 `hide()`。
 */
struct PointCloudFrameDisplay
{
  QString imported;  ///< "F10 · 152371 点 · X … / Y …"、"本层无（已导入：F1）"、"无"
  QString external;  ///< "无" / "N 点 · X … / Y …"
  QString floor;     ///< "F10 · X … / Y …"、"本层无站点"
  QString transform; ///< "未平移（原始坐标）" / "已平移 dx … / dy …，旋转 …（仅显示）"
  QString verdict;   ///< "与本层地图坐标系一致"、"相距约 172.3 m；更像 F1（相距 0.0 m）"…
  bool warning{false};
};

/**
 * @brief 只读属性栏：地图元信息、包围盒、图元数量、光标坐标。
 *
 * 不提供编辑框，全部 `Qt::NoFocus`，避免从画布点过来后抢走工具的快捷键。
 * 滚动区下方是常驻区：上方可放动作按钮（部署工具页的车体实时信息），
 * 下方放操作日志。
 */
class MapPropertyPanel : public QWidget
{
  Q_OBJECT

public:
  explicit MapPropertyPanel(QWidget* parent = nullptr);

  /** @brief 显示/隐藏面板自身的「属性」标题条（嵌入标签页时隐藏，避免与页签重复）。 */
  void setTitleVisible(bool visible);

  /** @brief 刷新地图信息；光标读数保持不变。 */
  void setProperties(const MapProperties& properties);

  /** @brief 刷新光标世界坐标；valid=false 显示占位符。 */
  void setCursorPosition(const QPointF& world, bool valid);

  /** @brief 刷新「点云坐标系」分区；warning=true 时判定文字用警示色。 */
  void setPointCloudFrame(const PointCloudFrameDisplay& display);

  /**
   * @brief 在属性统计滚动区下方放置常驻控件（例如操作日志）。
   *
   * 控件高度由自身的 sizeHint/最大高度决定；属性统计区保持独立滚动。
   * 宿主只负责布局，不接管业务逻辑。
   */
  void setBottomWidget(QWidget* widget);

  /**
   * @brief 在底部常驻区顶部（操作日志上方）添加一个动作按钮。
   *
   * 按钮与属性页其余控件一致：不抢画布快捷键，水平铺满。
   * 宿主只创建控件并负责布局，点击行为由调用方连接；按钮归面板所有。
   */
  QPushButton* addBottomButton(const QString& text, const QString& objectName);

  QSize sizeHint() const override;

private:
  QLabel* addValueRow(QWidget* parent, QGridLayout* grid, int row, const QString& key,
                      const QString& label);
  void setValue(const QString& key, const QString& text);

  QMap<QString, QLabel*> values_;
  QLabel* title_{nullptr};
  QWidget* bottomHost_{nullptr};
  QVBoxLayout* bottomLayout_{nullptr};
  QWidget* bottomActionBar_{nullptr};
  QHBoxLayout* bottomActionLayout_{nullptr};
};

}  // namespace tool
}  // namespace ant_ui

#endif  // ANT_UI_TOOL_MAP_PROPERTY_PANEL_H

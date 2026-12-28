/**
 * @file zone_station_dialog.h
 * @brief 区域站点窗口（Ant 风格非模态窗口：按区域聚合 / 搜索 / 筛选 / 点击高亮）。
 *
 * 交互参考 QtAntWidgets 的 AntScrollArea、AntBaseListView：
 *   - 搜索框为本地 AntInput，筛选下拉为本地 AntComboBox；
 *   - 下方是三列区域列表（区域名称 / 区域类型 / 子类型），同一区域的多个
 *     站点合并为一行；搜索仍可命中隐藏的站点 ID/名称，但只显示区域名称；
 *   - 不再提供高亮开关：点击区域行即把该区域全部站点去重后交给宿主闪烁，
 *     点击另一区域切换，关闭窗口停止。
 *
 * 窗口本身不碰画布/地图；只通过 highlightChanged(enabled, stationIds) 把
 * 「当前切片」交给宿主。关闭窗口时发出 enabled=false，宿主停止闪烁并清层。
 */
#ifndef ANT_UI_UI_ZONE_STATION_DIALOG_H
#define ANT_UI_UI_ZONE_STATION_DIALOG_H

#include <QString>
#include <QStringList>
#include <QVector>

#include "ant_ui/ui/ant_dialog.h"

class QHideEvent;
class QLabel;
class QListView;
class QShowEvent;
class QStandardItemModel;

namespace ant_ui
{
namespace ui
{

class AntButton;
class AntComboBox;
class AntInput;

/** @brief 区域站点窗口的一行数据（来源为地图 zones[].members[].nodes）。 */
struct ZoneStationEntry
{
  QString zoneId;
  QString zoneName;
  QString zoneType;
  QStringList subTypes;
  QString nodeId;
  QString nodeName;
  int floor = 1;
};

class ZoneStationDialog final : public AntDialog
{
  Q_OBJECT

public:
  explicit ZoneStationDialog(QWidget* parent = nullptr);
  ~ZoneStationDialog() override;

  /**
   * @brief 替换全部站点数据（当前楼层）。
   *
   * 数据按区域合并成行；保留当前搜索/筛选条件。选中区域仍在列表中则保留并
   * 更新站点集合，否则清除选中并停止高亮。
   */
  void setStations(const QVector<ZoneStationEntry>& stations, int floor);

  /**
   * @brief 以程序方式设置搜索词与筛选值（等价于在控件中输入/选择）。
   *
   * @param text      搜索词；空 = 不按关键字过滤。
   * @param zoneType  区域类型代码（如 "STORAGE"）；空 = 全部类型。
   * @param subType   子类型代码（如 "PUBLIC_RESTRICTED"）；空 = 全部子类型。
   */
  void applyFilter(const QString& text, const QString& zoneType = QString(),
                   const QString& subType = QString());
  /** @brief 清空搜索词并把两个筛选下拉恢复为「全部」。 */
  void resetFilters();
  /** @brief 选中一个区域（空串表示取消高亮）；触发 highlightChanged。 */
  void selectZone(const QString& zoneId);
  /** @brief 当前选中的区域 ID；未选中返回空。 */
  QString selectedZoneId() const { return selectedZoneId_; }

  int totalCount() const { return groups_.size(); }
  int visibleCount() const { return visibleGroups_.size(); }
  /**
   * @brief 当前选中区域去重后的站点 ID（未选中时返回空）。
   *
   * 同一站点属于多个区域时，列表按区域成行，但画布高亮只按节点去重。
   */
  QStringList highlightedStationIds() const;
  /**
   * @brief 第 row 行的三列文本：{区域名称, 区域类型, 子类型}。
   *
   * 越界返回空列表。列文本与界面显示一致，便于测试与宿主查询。
   */
  QStringList rowValues(int row) const;

  /** @brief 区域类型/子类型代码 → 中文标签；未知代码原样返回。 */
  static QString zoneTypeLabel(const QString& type);
  static QString zoneSubTypeLabel(const QString& subType);
  /** @brief 窗口筛选下拉使用的类型/子类型代码顺序（与地图 schema 一致）。 */
  static QStringList zoneTypeCodes();
  static QStringList zoneSubTypeCodes();
  /** @brief 子类型筛选下拉中除「全部」外的代码（GENERIC 表示按区域类型筛选通用区域）。 */
  static QStringList zoneSubTypeFilterCodes();

signals:
  /**
   * @brief 当前应闪烁的站点集合变化（点击区域、搜索、筛选、数据或窗口可见性变化）。
   *
   * enabled=false 时 stationIds 必为空，宿主应停止定时器并清空 Highlight 层。
   */
  void highlightChanged(bool enabled, const QStringList& stationIds);

protected:
  void showEvent(QShowEvent* event) override;
  void hideEvent(QHideEvent* event) override;

private:
  struct ZoneGroup
  {
    QString zoneId;
    QString zoneName;
    QString zoneType;
    QStringList subTypes;
    QVector<ZoneStationEntry> members;
  };

  void buildUi();
  void rebuildRows();
  void updateSummaryAndHint();
  void emitHighlightState();
  bool groupMatches(const ZoneGroup& group, const QString& needle,
                  const QString& zoneType, const QString& subType) const;
  QString zoneDisplayName(const ZoneStationEntry& entry) const;
  bool hasActiveFilter() const;

  QVector<ZoneStationEntry> stations_;
  QVector<ZoneGroup> groups_;
  QVector<ZoneGroup> visibleGroups_;
  QString selectedZoneId_;

  AntInput* search_{nullptr};
  AntComboBox* zoneTypeFilter_{nullptr};
  AntComboBox* subTypeFilter_{nullptr};
  AntButton* resetButton_{nullptr};
  AntButton* closeButton_{nullptr};
  QListView* listView_{nullptr};
  QStandardItemModel* model_{nullptr};
  QLabel* emptyLabel_{nullptr};
  QLabel* countLabel_{nullptr};
  QLabel* hintLabel_{nullptr};
};

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_ZONE_STATION_DIALOG_H

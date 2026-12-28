// ============================================================================
// 区域站点窗口独立冒烟：不依赖 GTest / CMake。
//
// 用法：
//   qmake zone_station_dialog_smoke.pro CONFIG+=release && mingw32-make
//   set QT_QPA_PLATFORM=offscreen && release\zone_station_dialog_smoke.exe
//   （可选）zone_station_dialog_smoke.exe 区域站点窗口.png
//
// 覆盖：按区域合并的三列列表、隐藏站点名称但可搜索站点、全部子类型筛选、
// 点击区域行高亮、搜索/关闭清空高亮、无开关控件、重新打开复位。
// ============================================================================
#include "ant_ui/ui/ant_combo_box.h"
#include "ant_ui/ui/ant_input.h"
#include "ant_ui/ui/ant_toggle_button.h"
#include "ant_ui/ui/zone_station_dialog.h"

#include <QApplication>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QStandardItemModel>
#include <QTimer>
#include <QToolButton>

#include <cstdio>

namespace
{

int g_failures = 0;

void expect(bool ok, const QString& what)
{
  if (!ok)
  {
    ++g_failures;
    std::printf("FAIL %s\n", what.toUtf8().constData());
  }
}

void expectEq(const QString& actual, const QString& expected, const QString& what)
{
  expect(actual == expected, QStringLiteral("%1（实际：%2，期望：%3）").arg(what, actual, expected));
}

void expectCount(int actual, int expected, const QString& what)
{
  expect(actual == expected,
         QStringLiteral("%1（实际：%2，期望：%3）")
             .arg(what, QString::number(actual), QString::number(expected)));
}

QVector<ant_ui::ui::ZoneStationEntry> sampleStations()
{
  using ant_ui::ui::ZoneStationEntry;
  QVector<ZoneStationEntry> rows;
  const auto add = [&rows](const QString& zoneId, const QString& zoneName, const QString& zoneType,
                           const QStringList& subTypes, const QString& nodeId,
                           const QString& nodeName) {
    ZoneStationEntry entry;
    entry.zoneId = zoneId;
    entry.zoneName = zoneName;
    entry.zoneType = zoneType;
    entry.subTypes = subTypes;
    entry.nodeId = nodeId;
    entry.nodeName = nodeName;
    entry.floor = 1;
    rows.append(entry);
  };
  add(QStringLiteral("ZONE_ENTRY"), QStringLiteral("入库区"), QStringLiteral("ENTRY"),
      {QStringLiteral("WORKSPACE")}, QStringLiteral("N_ENTRY"), QStringLiteral("入库点"));
  add(QStringLiteral("ZONE_STORAGE"), QStringLiteral("存储区"), QStringLiteral("STORAGE"),
      {QStringLiteral("ROUTE")}, QStringLiteral("N001"), QStringLiteral("A区货架1"));
  add(QStringLiteral("ZONE_STORAGE"), QStringLiteral("存储区"), QStringLiteral("STORAGE"),
      {QStringLiteral("ROUTE")}, QStringLiteral("N002"), QStringLiteral("A区货架2"));
  add(QStringLiteral("ZONE_PARKING"), QStringLiteral("停车区"), QStringLiteral("PARKING"),
      {QStringLiteral("WORKSPACE")}, QStringLiteral("N_PARK"), QString());
  add(QStringLiteral("ZONE_PUBLIC"), QStringLiteral("公共管制区"), QStringLiteral("GENERIC"),
      {QStringLiteral("PUBLIC_RESTRICTED")}, QStringLiteral("N100"), QStringLiteral("公共站点"));
  add(QStringLiteral("ZONE_MIXED"), QStringLiteral("混合区域"), QStringLiteral("GENERIC"),
      {QStringLiteral("ROUTE"), QStringLiteral("ZONE_RESTRICTED")}, QStringLiteral("N001"),
      QStringLiteral("A区货架1"));
  add(QStringLiteral("ZONE_DANGER"), QStringLiteral("危险区域"), QStringLiteral("RESTRICTED"),
      {QStringLiteral("DANGER"), QStringLiteral("RESTRICTED")}, QStringLiteral("N200"),
      QStringLiteral("危险站点"));
  add(QStringLiteral("ZONE_STAGING"), QStringLiteral("暂存区"), QStringLiteral("WORKSPACE"),
      {QStringLiteral("STAGING")}, QStringLiteral("N_STAGE"), QStringLiteral("暂存站点"));
  add(QStringLiteral("ZONE_AVOID"), QStringLiteral("避让区"), QStringLiteral("GENERIC"),
      {QStringLiteral("DEADLOCK_AVOID")}, QStringLiteral("N_AVOID"), QStringLiteral("避让站点"));
  return rows;
}

}  // namespace

int main(int argc, char** argv)
{
  QApplication app(argc, argv);

  using ant_ui::ui::AntComboBox;
  using ant_ui::ui::AntInput;
  using ant_ui::ui::AntToggleButton;
  using ant_ui::ui::ZoneStationDialog;

  ZoneStationDialog dialog;
  const QVector<ant_ui::ui::ZoneStationEntry> rows = sampleStations();
  dialog.setStations(rows, 1);
  dialog.show();
  QApplication::processEvents();

  // ---- 1. 窗口骨架与非模态属性 ----
  expectEq(dialog.objectName(), QStringLiteral("zoneStationDialog"), QStringLiteral("窗口 objectName"));
  expect(!dialog.isModal(), QStringLiteral("区域站点窗口应为非模态，不能挡住画布"));
  expect(!dialog.isOverlayMode(), QStringLiteral("区域站点窗口不应启用遮罩"));
  auto* search = dialog.findChild<AntInput*>(QStringLiteral("zoneStationSearchInput"));
  auto* typeFilter = dialog.findChild<AntComboBox*>(QStringLiteral("zoneStationTypeFilter"));
  auto* subTypeFilter = dialog.findChild<AntComboBox*>(QStringLiteral("zoneStationSubTypeFilter"));
  auto* list = dialog.findChild<QListView*>(QStringLiteral("zoneStationList"));
  auto* emptyLabel = dialog.findChild<QLabel*>(QStringLiteral("zoneStationEmptyLabel"));
  auto* countLabel = dialog.findChild<QLabel*>(QStringLiteral("zoneStationCountLabel"));
  auto* hintLabel = dialog.findChild<QLabel*>(QStringLiteral("zoneStationHintLabel"));
  expect(search != nullptr && typeFilter != nullptr && subTypeFilter != nullptr && list != nullptr &&
             emptyLabel != nullptr && countLabel != nullptr && hintLabel != nullptr,
         QStringLiteral("缺少搜索/筛选/列表/空态/计数/提示控件"));
  expect(dialog.findChild<AntToggleButton*>(QStringLiteral("zoneHighlightToggle")) == nullptr,
         QStringLiteral("区域站点窗口不应再有高亮显示开关"));
  expect(dialog.findChild<QWidget*>(QStringLiteral("zoneStationHeader")) != nullptr,
         QStringLiteral("缺少三列表头"));
  if (search == nullptr || typeFilter == nullptr || subTypeFilter == nullptr || list == nullptr ||
      countLabel == nullptr || emptyLabel == nullptr || hintLabel == nullptr)
  {
    std::printf("zone_station_dialog_smoke: %d 项失败（控件缺失）\n", g_failures);
    return 1;
  }
  expect(search->searchButton() != nullptr, QStringLiteral("搜索框应内嵌放大镜按钮"));
  expectCount(typeFilter->count(), ZoneStationDialog::zoneTypeCodes().size() + 1,
              QStringLiteral("区域类型筛选应有「全部」+ 所有类型"));
  expectCount(subTypeFilter->count(), ZoneStationDialog::zoneSubTypeFilterCodes().size() + 1,
              QStringLiteral("子类型筛选应有「全部」+ 通用区域及全部子类型"));
  expectCount(subTypeFilter->findData(QStringLiteral("GENERIC")), 1,
              QStringLiteral("子类型筛选项 1 为通用区域"));
  for (const QString& code : ZoneStationDialog::zoneSubTypeCodes())
  {
    expect(subTypeFilter->findData(code) > 0,
           QStringLiteral("子类型筛选应包含 %1").arg(code));
  }
  expectEq(ZoneStationDialog::zoneSubTypeLabel(QStringLiteral("STAGING")),
           QStringLiteral("暂存区"), QStringLiteral("暂存区标签"));
  expectEq(ZoneStationDialog::zoneSubTypeLabel(QStringLiteral("DEADLOCK_AVOID")),
           QStringLiteral("避让区"), QStringLiteral("避让区标签"));
  expectCount(typeFilter->currentIndex(), 0, QStringLiteral("类型筛选默认全部"));
  expectCount(subTypeFilter->currentIndex(), 0, QStringLiteral("子类型筛选默认全部"));

  // ---- 2. 初始：按区域合并为 8 行；站点名称不可见但可搜索 ----
  expectCount(dialog.totalCount(), 8, QStringLiteral("初始区域总数（按区域合并）"));
  expectCount(dialog.visibleCount(), 8, QStringLiteral("初始显示区域数"));
  auto* model = list->model();
  expect(model != nullptr, QStringLiteral("列表应有模型"));
  if (model != nullptr)
  {
    expectCount(model->columnCount(), 3, QStringLiteral("列表模型应为三列"));
    expectCount(model->rowCount(), 8, QStringLiteral("列表模型初始行数"));
    expect((model->data(model->index(0, 0), Qt::TextAlignmentRole).toInt() &
            Qt::AlignHorizontal_Mask) == int(Qt::AlignHCenter),
           QStringLiteral("单元格文字应居中"));
  }
  expectEq(dialog.rowValues(0).value(0), QStringLiteral("入库区"), QStringLiteral("首行区域名称"));
  expectEq(dialog.rowValues(0).value(1), QStringLiteral("入口区"), QStringLiteral("首行区域类型"));
  expectEq(dialog.rowValues(0).value(2), QStringLiteral("工作区域"), QStringLiteral("首行子类型"));
  expectEq(dialog.rowValues(1).value(0), QStringLiteral("存储区"), QStringLiteral("同区域多站点合并为一行"));
  expect(dialog.rowValues(1).value(1) != QStringLiteral("A区货架1") &&
             dialog.rowValues(1).value(2) != QStringLiteral("A区货架1"),
         QStringLiteral("站点名称不再出现在列文本中"));
  expect(dialog.rowValues(-1).isEmpty() && dialog.rowValues(999).isEmpty(),
         QStringLiteral("越界行应返回空"));
  expect(dialog.highlightedStationIds().isEmpty(), QStringLiteral("打开窗口后未点击区域前不高亮"));
  expect(hintLabel->text().contains(QStringLiteral("点击区域名称")),
         QStringLiteral("未选中时应提示点击区域名称高亮"));
  expect(countLabel->text().contains(QStringLiteral("8 个区域")),
         QStringLiteral("计数按区域"));

  // ---- 3. 搜索与筛选 ----
  search->setText(QStringLiteral("A区"));
  // “A区货架”是隐藏的站点名称：存储区、混合区域各有一行区域结果。
  expectCount(dialog.visibleCount(), 2, QStringLiteral("搜索隐藏的站点名称只显示区域行"));
  for (int row = 0; row < dialog.visibleCount(); ++row)
  {
    expect(dialog.rowValues(row).value(0).contains(QStringLiteral("区")),
           QStringLiteral("搜索结果显示的是区域名称"));
  }
  dialog.applyFilter(QStringLiteral("STORAGE"));
  expectCount(dialog.visibleCount(), 1, QStringLiteral("按区域类型代码搜索"));
  expectEq(dialog.rowValues(0).value(0), QStringLiteral("存储区"), QStringLiteral("类型代码搜索命中区域"));
  dialog.applyFilter(QStringLiteral("危险站点"));
  expectCount(dialog.visibleCount(), 1, QStringLiteral("按隐藏站点名称搜索命中区域"));
  expectEq(dialog.rowValues(0).value(0), QStringLiteral("危险区域"), QStringLiteral("站点名搜索显示区域名"));
  dialog.applyFilter(QString());
  subTypeFilter->setCurrentIndex(subTypeFilter->findData(QStringLiteral("GENERIC")));
  QApplication::processEvents();
  expectCount(dialog.visibleCount(), 3, QStringLiteral("通用区域筛选 = zone.type GENERIC"));
  subTypeFilter->setCurrentIndex(subTypeFilter->findData(QStringLiteral("ZONE_RESTRICTED")));
  QApplication::processEvents();
  expectCount(dialog.visibleCount(), 1, QStringLiteral("关联区域筛选 = ZONE_RESTRICTED 子类型"));
  expectEq(dialog.rowValues(0).value(0), QStringLiteral("混合区域"), QStringLiteral("关联区域命中混合区域"));
  subTypeFilter->setCurrentIndex(subTypeFilter->findData(QStringLiteral("STAGING")));
  QApplication::processEvents();
  expectCount(dialog.visibleCount(), 1, QStringLiteral("暂存区子类型筛选"));
  expectEq(dialog.rowValues(0).value(2), QStringLiteral("暂存区"), QStringLiteral("暂存区标签显示"));
  subTypeFilter->setCurrentIndex(subTypeFilter->findData(QStringLiteral("DEADLOCK_AVOID")));
  QApplication::processEvents();
  expectCount(dialog.visibleCount(), 1, QStringLiteral("避让区子类型筛选"));
  expectEq(dialog.rowValues(0).value(2), QStringLiteral("避让区"), QStringLiteral("避让区标签显示"));
  subTypeFilter->setCurrentIndex(subTypeFilter->findData(QStringLiteral("WORKSPACE")));
  QApplication::processEvents();
  expectCount(dialog.visibleCount(), 2, QStringLiteral("工作区域子类型过滤非 GENERIC 区域"));
  subTypeFilter->setCurrentIndex(subTypeFilter->findData(QStringLiteral("ZONE_RESTRICTED")));
  QApplication::processEvents();
  typeFilter->setCurrentIndex(typeFilter->findData(QStringLiteral("GENERIC")));
  QApplication::processEvents();
  expectCount(dialog.visibleCount(), 1, QStringLiteral("区域类型 + 子类型组合筛选"));
  dialog.applyFilter(QStringLiteral("zzz-no-such"));
  expectCount(dialog.visibleCount(), 0, QStringLiteral("无匹配显示区域数"));
  expect(!list->isVisible(), QStringLiteral("无匹配时应隐藏列表"));
  expect(emptyLabel->isVisible(), QStringLiteral("无匹配时应显示空态文案"));
  expectEq(emptyLabel->text(),
           QStringLiteral("未找到匹配的区域\n请调整搜索关键字或筛选条件"),
           QStringLiteral("无匹配空态文案"));
  expect(dialog.highlightedStationIds().isEmpty(), QStringLiteral("无匹配不高亮"));
  dialog.resetFilters();

  // ---- 4. 点击区域行高亮该区域全部站点（不再使用开关）----
  QStringList lastIds;
  bool lastEnabled = false;
  int signalCount = 0;
  QObject::connect(&dialog, &ZoneStationDialog::highlightChanged, &dialog,
                   [&](bool enabled, const QStringList& ids) {
                     lastEnabled = enabled;
                     lastIds = ids;
                     ++signalCount;
                   });
  dialog.selectZone(QStringLiteral("ZONE_STORAGE"));
  QApplication::processEvents();
  expect(signalCount > 0 && lastEnabled, QStringLiteral("点击区域行应发高亮状态"));
  expect(lastIds.size() == 2 && lastIds.contains(QStringLiteral("N001")) &&
             lastIds.contains(QStringLiteral("N002")),
         QStringLiteral("点击存储区高亮该区域两个站点"));
  expect(dialog.selectedZoneId() == QStringLiteral("ZONE_STORAGE"),
         QStringLiteral("当前选中区域为存储区"));
  expect(hintLabel->text().contains(QStringLiteral("存储区")),
         QStringLiteral("提示显示当前高亮区域"));
  search->setText(QStringLiteral("危险"));
  QApplication::processEvents();
  expect(!lastEnabled && lastIds.isEmpty(),
         QStringLiteral("筛选隐藏当前选中区域后应停止高亮"));
  expect(dialog.selectedZoneId().isEmpty(), QStringLiteral("过滤后清除选中区域"));
  dialog.resetFilters();
  dialog.selectZone(QStringLiteral("ZONE_MIXED"));
  expect(lastEnabled && lastIds.size() == 1 && lastIds.first() == QStringLiteral("N001"),
         QStringLiteral("selectZone 选择混合区域高亮 N001（跨区域站点高亮不重复）"));
  dialog.selectZone(QStringLiteral("ZONE_STORAGE"));
  expect(lastIds.size() == 2, QStringLiteral("切换区域后高亮集合随之切换"));

  // ---- 5. 关闭停闪；重新打开复位搜索/筛选/选中 ----
  dialog.hide();
  QApplication::processEvents();
  expect(!lastEnabled && lastIds.isEmpty(), QStringLiteral("窗口隐藏应发停止高亮"));
  // 关闭后通过按钮/窗口重新显示，仍应恢复默认且没有选中区域。
  dialog.show();
  QApplication::processEvents();
  expect(dialog.selectedZoneId().isEmpty(), QStringLiteral("重新打开无选中区域"));
  expectCount(dialog.visibleCount(), 8, QStringLiteral("重新打开恢复全部区域"));
  expect(!lastEnabled && lastIds.isEmpty(), QStringLiteral("重新打开不默认高亮"));

  // ---- 6. 可选截图 ----
  if (argc > 1)
  {
    dialog.resetFilters();
    dialog.show();
    QApplication::processEvents();
    const QString path = QString::fromLocal8Bit(argv[1]);
    expect(dialog.grab().save(path), QStringLiteral("截图保存失败：%1").arg(path));
  }

  if (g_failures > 0)
  {
    std::printf("zone_station_dialog_smoke: %d 项失败\n", g_failures);
    return 1;
  }
  std::printf("zone_station_dialog_smoke: OK\n");
  return 0;
}

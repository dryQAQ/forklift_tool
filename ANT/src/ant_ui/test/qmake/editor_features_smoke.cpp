// 使用临时配置和地图，覆盖菜单、工具栏、批量路径编辑和区域创建。
#include "ant_ui/main_window.h"
#include "ant_ui/storage/config_store.h"
#include "ant_ui/ui/about_dialog.h"
#include "ant_ui/ui/vehicle_connection_prompt.h"
#include "forklift_nav_deploy/json/json_map_service.h"
#include "forklift_nav_deploy/json/json_map_workspace.h"
#include "forklift_nav_deploy/ui/json_editor_widget.h"

#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMouseEvent>
#include <QPushButton>
#include <QScrollBar>
#include <QSettings>
#include <QTemporaryDir>
#include <QTextBrowser>
#include <QTimer>
#include <QToolBar>
#include <cstdio>
#include <cstdlib>

namespace
{
using namespace forklift_nav::jsonv2;

void check(bool ok, const char* what)
{
  if (!ok)
  {
    std::fprintf(stderr, "FAIL %s\n", what);
    std::exit(1);
  }
}

void savePreview(QWidget* widget, const QString& name)
{
  const QString path = qEnvironmentVariable("ANT_EDITOR_SCREENSHOTS");
  if (!path.isEmpty())
    check(widget->grab().save(QDir(path).filePath(name + ".png")), "save preview");
}

template <typename T>
T* child(QObject* parent, const char* name)
{
  auto* result = parent->findChild<T*>(QString::fromLatin1(name));
  check(result != nullptr, name);
  return result;
}

QDialog* modal()
{
  auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
  check(dialog != nullptr, "expected modal dialog");
  return dialog;
}

void checkVersionHelp(QMenuBar* menu, QAction* action, const QString& content)
{
  check(action->isEnabled() && action->isVisible(), "help action available");
  bool opened = false;
  QTimer::singleShot(250, [&]() {
    auto* dialog = modal();
    check(child<QLabel>(dialog, "antDialogTitle")->text() == QStringLiteral("版本帮助"), "help title");
    auto* text = child<QTextBrowser>(dialog, "aboutHistoryBrowser");
    check(text->isReadOnly() && text->toPlainText().contains(content), "read-only help");
    check(text->verticalScrollBar()->value() == text->verticalScrollBar()->minimum(),
          "history starts at the latest entry");
    savePreview(child<QWidget>(dialog, "antDialogCard"), action->objectName());
    check(child<QLabel>(dialog, "aboutVersionBadge")->text() == ant_ui::ui::applicationVersion(),
          "version matches ANT");
    opened = true;
    child<QPushButton>(dialog, "aboutCloseButton")->click();
  });
  const QPoint pos = menu->actionGeometry(action).center();
  check(menu->actionAt(pos) == action, "version help is clickable");
  QMouseEvent press(QEvent::MouseButtonPress, pos, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
  QApplication::sendEvent(menu, &press);
  QMouseEvent release(QEvent::MouseButtonRelease, pos, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
  QApplication::sendEvent(menu, &release);
  check(opened && QApplication::activeModalWidget() == nullptr, "return from help");
}

void applyChange(QDialog* dialog)
{
  bool saved = false;
  QTimer::singleShot(0, [&]() {
    auto* result = modal();
    check(result->windowTitle() == QStringLiteral("路径属性已应用"), "successful patch");
    saved = true;
    result->accept();
  });
  child<QPushButton>(dialog, "batchEdgeApply")->click();
  check(saved, "apply callback ran");
}

void exercisePaths(forklift_nav::JsonEditorWidget* editor, const JsonMapDocument& map)
{
  bool opened = false;
  QTimer::singleShot(0, [&]() {
    auto* dialog = modal();
    auto* filter = child<QComboBox>(dialog, "batchEdgeDirectionFilter");
    auto* list = child<QListWidget>(dialog, "batchEdgeList");
    auto verify = [&](const QString& direction, const QVector<int>& rows) {
      filter->setCurrentText(direction);
      check(filter->currentText() == direction && list->count() == rows.size(), "direction count");
      for (int i = 0; i < rows.size(); ++i)
      {
        check(list->item(i)->isSelected(), "visible rows selected");
        check(list->item(i)->data(Qt::UserRole).toString() == edgeIdKey(map.edges.at(rows.at(i)).id),
              "direction membership and order");
      }
    };
    check(filter->currentText() == QStringLiteral("全部方向"), "default direction");
    verify(QStringLiteral("全部方向"), {0, 1, 2, 3, 4, 6});
    verify(QStringLiteral("右侧"), {0, 2, 6});
    verify(QStringLiteral("左侧"), {1, 2});
    savePreview(dialog, QStringLiteral("leftPaths"));
    list->item(1)->setSelected(false);
    child<QComboBox>(dialog, "batchOperation_name")->setCurrentIndex(1);
    child<QLineEdit>(dialog, "batchEdgeName")->setText(QStringLiteral("仅反向"));
    applyChange(dialog);
    check(list->selectedItems().size() == 1 && list->item(0)->isSelected(), "manual selection");
    verify(QStringLiteral("全部方向"), {0, 1, 2, 3, 4, 6});
    verify(QStringLiteral("右侧"), {0, 2, 6});
    list->setCurrentRow(1, QItemSelectionModel::ClearAndSelect);
    check(list->selectedItems().size() == 1 && list->item(1)->isSelected(), "only BOTH selected");
    child<QComboBox>(dialog, "batchOperation_direction")->setCurrentIndex(1);
    child<QComboBox>(dialog, "batchEdgeDirection")->setCurrentIndex(0);
    applyChange(dialog);
    check(list->count() == 3 && list->selectedItems().size() == 1, "split keeps active filter");
    filter->setCurrentText(QStringLiteral("左侧"));
    check(list->count() == 2 && list->selectedItems().size() == 2, "new reverse visible");
    filter->setCurrentIndex(0);
    check(list->count() == 7, "all directions after split");
    opened = true;
    dialog->reject();
  });
  editor->showModifyStationPathsMenu(QPoint(40, 40));
  check(opened, "batch dialog opened");
}

void checkEmptyFilter(forklift_nav::JsonEditorWidget* editor)
{
  bool opened = false;
  QTimer::singleShot(0, [&]() {
    auto* dialog = modal();
    auto* filter = child<QComboBox>(dialog, "batchEdgeDirectionFilter");
    auto* list = child<QListWidget>(dialog, "batchEdgeList");
    auto* apply = child<QPushButton>(dialog, "batchEdgeApply");
    filter->setCurrentText(QStringLiteral("左侧"));
    check(list->count() == 0 && !apply->isEnabled(), "no matching paths");
    filter->setCurrentText(QStringLiteral("右侧"));
    check(list->count() == 1 && list->item(0)->isSelected() && apply->isEnabled(),
          "recover from empty selection");
    opened = true;
    dialog->reject();
  });
  editor->showModifyStationPathsMenu(QPoint(40, 40));
  check(opened, "single candidate dialog opened");
}

void createZone(forklift_nav::JsonEditorWidget* editor, const QString& type,
                const QString& subType, const QString& label)
{
  QMenu menu;
  editor->populateStationRegionMenu(&menu);
  QAction* create = menu.actions().last();
  check(create->text().contains(QStringLiteral("新建关联区域")), "create zone menu");
  QTimer::singleShot(0, [&]() {
    auto* dialog = modal();
    const auto fields = dialog->findChildren<QComboBox*>();
    check(fields.size() == 2, "zone type fields");
    auto* types = fields.at(0);
    auto* subTypes = fields.at(1);
    types->setCurrentIndex(types->findData(type));
    subTypes->setCurrentIndex(subTypes->findData(subType));
    check(subTypes->currentText() == label, "zone subtype label");
    check(subTypes->findData(type == "GENERIC" ? "STAGING" : "DEADLOCK_AVOID") < 0,
          "other zone type options cleared");
    dialog->findChild<QLineEdit*>()->setText(label);
    dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
  });
  create->trigger();
}
}  // namespace

int main(int argc, char** argv)
{
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);
  QTemporaryDir temp;
  check(temp.isValid(), "temporary directory");
  QSettings::setDefaultFormat(QSettings::IniFormat);
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temp.path());
  app.setOrganizationName(QStringLiteral("ANT tests"));
  app.setApplicationName(QStringLiteral("EditorFeatures"));
  ant_ui::view::ConfigStore::install(temp.path());
  QTimer::singleShot(15000, []() { check(false, "unexpected modal window or timeout"); });
  ant_ui::MainWindow window;
  if (auto* prompt = window.findChild<ant_ui::ui::VehicleConnectionPrompt*>()) prompt->stop();
  auto* menu = child<QMenuBar>(&window, "mainMenuBar");
  auto* version = child<QAction>(menu, "versionHelpAction");
  check(menu->actions().contains(version) && !version->menu() &&
            version->text() == QStringLiteral("版本帮助"), "direct version help action");
  check(!window.findChild<QMenu*>("helpMenu") && !window.findChild<QAction*>("usageHelpAction") &&
            !window.findChild<QAction*>("aboutAction"), "no legacy help menu or options");
  auto* bar = child<QToolBar>(&window, "deployToolActionBar");
  check(bar->actions().contains(child<QAction>(&window, "saveMapAction")), "save remains in toolbar");
  for (auto* action : bar->actions())
    check(action->text() != version->text(), "no second version help in toolbar");
  // 先让 Qt 完成菜单布局，再按实际位置点击，无需依赖截图触发布局。
  window.show();
  QApplication::processEvents();
  savePreview(menu, QStringLiteral("mainMenuBar"));
  checkVersionHelp(menu, version, QStringLiteral("暂存区"));

  JsonMapWorkspace workspace;
  workspace.newDocument();
  JsonMapService service(&workspace);
  QStringList ids;
  check(service.addNodes(1, {{0, 0}, {2, 0}, {4, 0}, {0, 2}, {0.01, 3}, {6, 0}}, {}, &ids),
        "add stations");
  check(service.createEdge(ids[0], ids[1], "ONE", false) &&
            service.createEdge(ids[1], ids[0], "ONE", false) &&
            service.createEdge(ids[1], ids[2], "BOTH", false) &&
            service.createEdge(ids[0], ids[3], "ONE", false) &&
            service.createEdge(ids[0], ids[4], "ONE", false) &&
            service.createEdge(ids[2], ids[5], "ONE", false) &&
            service.createEdge(ids[3], ids[2], "ONE", false), "create mixed paths");
  const QString path = temp.filePath(QStringLiteral("map"));
  check(workspace.saveAs(path), "save fixture");
  forklift_nav::JsonEditorWidget* editor = window.findChild<forklift_nav::JsonEditorWidget*>();
  check(editor && editor->loadDirectory(path), "load fixture");
  // 仅选择一条纵向路径时，右侧应以它为参照，不能按屏幕 X 坐标归类。
  editor->selectNodes({ids[0], ids[3]});
  checkEmptyFilter(editor);
  const auto selected = ids.mid(0, 5);
  editor->selectNodes(selected);
  exercisePaths(editor, service.document());
  checkVersionHelp(menu, version, QStringLiteral("双向路径"));
  check(editor->isDirty() && editor->selectedNodeIds() == selected, "help preserves edits and selection");
  createZone(editor, "GENERIC", "DEADLOCK_AVOID", QStringLiteral("避让区"));
  createZone(editor, "WORKSPACE", "WORKSPACE", QStringLiteral("工作区域"));
  createZone(editor, "WORKSPACE", "STAGING", QStringLiteral("暂存区"));
  const QString output = temp.filePath(QStringLiteral("saved"));
  check(editor->saveSessionToDirectory(output) && editor->loadDirectory(output), "save and reload");
  check(editor->zoneStationRows(1).size() == 3 * selected.size(), "zone members after reload");
  JsonMapWorkspace result;
  check(result.loadDirectory(output) && result.document().edges.size() == 8, "one extra split edge");
  check(result.document().zones.size() == 3, "three zones persisted");
  const auto& zones = result.document().zones;
  check(zones[0].type == "GENERIC" && zones[0].subTypes == QStringList{"DEADLOCK_AVOID"} &&
            zones[1].type == "WORKSPACE" && zones[1].subTypes == QStringList{"WORKSPACE"} &&
            zones[2].type == "WORKSPACE" && zones[2].subTypes == QStringList{"STAGING"},
        "UI-created zone types saved and loaded");
  for (const auto& edge : result.document().edges)
  {
    const bool reverse = edge.from == ids[1] && edge.to == ids[0];
    check((edge.name == QStringLiteral("仅反向")) == reverse, "only selected edge renamed");
    check(edge.direction == "ONE", "split persisted");
  }
  std::puts("editor_features_smoke: OK");
  return 0;
}

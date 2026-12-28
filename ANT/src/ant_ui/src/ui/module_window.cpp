#include "ant_ui/ui/module_window.h"

#include <QDockWidget>
#include <QTabWidget>

namespace ant_ui
{
namespace ui
{

ModuleWindow::ModuleWindow(QWidget* parent)
  : QMainWindow(parent)
{
  setDockOptions(QMainWindow::AnimatedDocks | QMainWindow::AllowNestedDocks |
                 QMainWindow::AllowTabbedDocks | QMainWindow::GroupedDragging);
  setTabPosition(Qt::AllDockWidgetAreas, QTabWidget::North);
}

QDockWidget* ModuleWindow::addModuleDock(const QString& title, const QString& objectName,
                                         QWidget* contents, Qt::DockWidgetArea area)
{
  QDockWidget* dock = new QDockWidget(title, this);
  dock->setObjectName(objectName);
  dock->setAllowedAreas(Qt::AllDockWidgetAreas);
  dock->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable |
                    QDockWidget::DockWidgetClosable);
  dock->setWidget(contents);
  addDockWidget(area, dock);
  docks_.append(dock);
  return dock;
}

void ModuleWindow::saveDefaultLayout()
{
  defaultLayout_ = saveState();
}

void ModuleWindow::restoreDefaultLayout()
{
  if (!defaultLayout_.isEmpty())
  {
    restoreState(defaultLayout_);
  }
}

}  // namespace ui
}  // namespace ant_ui

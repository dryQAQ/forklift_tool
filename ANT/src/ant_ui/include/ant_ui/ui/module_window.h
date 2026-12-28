/**
 * @file module_window.h
 * @brief 每个模块标签页独立的 QMainWindow，管理自己的 Dock 布局。
 */
#ifndef ANT_UI_UI_MODULE_WINDOW_H
#define ANT_UI_UI_MODULE_WINDOW_H

#include <QByteArray>
#include <QList>
#include <QMainWindow>
#include <QString>

class QDockWidget;

namespace ant_ui
{
namespace ui
{

class ModuleWindow : public QMainWindow
{
  Q_OBJECT

public:
  explicit ModuleWindow(QWidget* parent = nullptr);

  QDockWidget* addModuleDock(const QString& title, const QString& objectName,
                             QWidget* contents, Qt::DockWidgetArea area);

  void saveDefaultLayout();
  void restoreDefaultLayout();

  const QList<QDockWidget*>& moduleDocks() const { return docks_; }

private:
  QList<QDockWidget*> docks_;
  QByteArray defaultLayout_;
};

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_MODULE_WINDOW_H

/**
 * @file deployment_page.h
 * @brief 部署工具页：启动/嵌入叉车编辑器，并展示协议接收到的实时数据与日志。
 */
#ifndef ANT_UI_UI_DEPLOYMENT_PAGE_H
#define ANT_UI_UI_DEPLOYMENT_PAGE_H

#include <QList>
#include <QString>
#include <QStringList>

#include "ant_ui/ui/module_window.h"

class QLabel;
class QPlainTextEdit;
class QPushButton;
class QStackedWidget;
class QTableWidget;

namespace ant_ui
{
namespace launcher
{
class WindowEmbedder;
}
namespace ui
{

class DeploymentPage final : public ModuleWindow
{
  Q_OBJECT

public:
  explicit DeploymentPage(const QString& listenText, QWidget* parent = nullptr);

  launcher::WindowEmbedder* embedder() const { return embedder_; }

  void appendCommLog(const QString& channel, const QString& text);
  void clearCommLog();
  void appendProcessOutput(const QString& text);

  void setListenState(const QString& text, bool listening, int clients);
  void setProcessState(const QString& text, bool running, qint64 pid);
  void setEmbedState(const QString& text);

  /** @brief 在“占位页”和“嵌入页”之间切换。 */
  void setEmbeddedMode(bool embedded);

  void showMessagePanel(const QString& topic, const QString& msgType, const QString& routeText,
                        const QList<QPair<QString, QString>>& fields, const QString& detail);

signals:
  void startRequested();
  void stopRequested();
  void embedToggleRequested(bool embed);
  void listenSettingsRequested();
  /** @brief 用户点击「打开地图视图」（单进程形态下取代原来的启动编辑器）。 */
  void openMapViewRequested();

private:
  void buildCentral();
  void buildDocks();
  QWidget* buildControlBar();
  QWidget* buildResourceDock();
  QWidget* buildLiveDock();
  QWidget* buildCommLogDock();

  QPushButton* startButton_;
  QPushButton* stopButton_;
  QPushButton* embedButton_;
  QPushButton* settingsButton_;
  QLabel* processLabel_;
  QLabel* listenLabel_;
  QLabel* embedLabel_;
  QStackedWidget* stack_;
  launcher::WindowEmbedder* embedder_;

  QLabel* liveTopic_;
  QLabel* liveType_;
  QLabel* liveRoute_;
  QLabel* liveTime_;
  QTableWidget* liveTable_;
  QPlainTextEdit* liveDetail_;

  QPlainTextEdit* commLog_;
  QPlainTextEdit* processLog_;
};

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_DEPLOYMENT_PAGE_H

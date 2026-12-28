/**
 * @file log_server_dialog.h
 * @brief 菜单「日志 → 日志服务器」打开的窗口：日志下载，留存配置由配置控制显示。
 *
 * 留存配置页签是否显示由 ant_ui.json 的 display.log_server.show_retention
 * 控制（默认 false=隐藏；见 log_server_settings.h）。隐藏时不创建
 * LogRetentionDialog、不添加页签、不暴露入口，也不会启动它的定时器或请求。
 * 置 true 并重启程序后，窗口恢复「日志下载」+「留存配置」两个页签。
 * 在「入口」选择中央服务器或车端局域网，填写服务器/车辆 IP 的完整 Base URL
 * （默认端口分别 32180 / 32181）和账号密码即可连接日志下载接口。
 */
#ifndef ANT_UI_UI_LOG_SERVER_DIALOG_H
#define ANT_UI_UI_LOG_SERVER_DIALOG_H

#include <QDialog>

#include "ant_ui/ui/log_server_settings.h"

class QTabWidget;

namespace ant_ui
{
namespace ui
{

class LogDownloadDialog;
class LogRetentionDialog;

class LogServerDialog final : public QDialog
{
public:
  /**
   * @param showRetention 默认从 display.log_server.show_retention 读取；
   *        显式传 true/false 仅供测试/宿主直接控制（不写配置）。
   */
  explicit LogServerDialog(QWidget* parent = nullptr,
                           bool showRetention = resolveLogServerShowRetention(),
                           const QString& connectedVehicleHost = QString());
  ~LogServerDialog() override;

  void showDownloadTab();
  /**
   * @brief 已连接车体时自动填入车体 IP（默认车端入口；不覆盖手工填写的地址）。
   *        主窗口在连上/断开重连或打开窗口时调用。
   */
  void setConnectedVehicleHost(const QString& host);

private:
  QTabWidget* tabs_{nullptr};
  LogDownloadDialog* downloadPage_{nullptr};
  LogRetentionDialog* retentionPage_{nullptr};
};

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_LOG_SERVER_DIALOG_H

/**
 * @file log_service_connection_widget.h
 * @brief 行车日志服务公共「传输线路 + 服务器 IP + 账号 + 登录状态」控件。
 *
 * 下载窗口与留存配置窗口共用：入口模式、完整 Base URL、账号密码都只存在
 * 控件内存里，不写 QSettings、不写日志。密码在登录成功后立即清空。
 * 登录成功的 Cookie 由各窗口自己的协议客户端保存在内存 CookieJar。
 */
#ifndef ANT_UI_UI_LOG_SERVICE_CONNECTION_WIDGET_H
#define ANT_UI_UI_LOG_SERVICE_CONNECTION_WIDGET_H

#include <QUrl>
#include <QWidget>

#include "ant_ui/protocol/log_service_api.h"

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;

namespace ant_ui
{
namespace ui
{

class LogServiceConnectionWidget : public QWidget
{
  Q_OBJECT

public:
  explicit LogServiceConnectionWidget(QWidget* parent = nullptr);

  protocol::LogServiceEntry entry() const;
  QUrl normalizedBaseUrl(QString* error = nullptr) const;
  QString username() const;
  QString password() const;

  void setLoggedIn(bool loggedIn, const QString& name = QString(), bool admin = false);
  bool isLoggedIn() const { return loggedIn_; }
  void setLoginPending(bool pending);
  bool isLoginPending() const { return loginPending_; }

  /** @brief 下载/提交进行中锁住入口、登录与退出，避免换 Cookie/换入口。 */
  void setLocked(bool locked);
  bool isLocked() const { return locked_; }

  void setStatus(const QString& text, bool error = false);
  void setEntry(protocol::LogServiceEntry entry);

  /**
   * @brief 已连接车体时自动填入车体 IP，并默认切到车端入口。
   *
   * 只在 URL 为空或仍是上次自动填入的值时生效，不覆盖用户手工填写的地址；
   * 若用户已明确切到中央服务器（手工改过入口）也不会抢回。
   */
  void applyVehicleHost(const QString& host);
  QString vehicleHostHint() const { return vehicleHostHint_; }

signals:
  void loginRequested(ant_ui::protocol::LogServiceEntry entry, const QUrl& baseUrl,
                      const QString& username, const QString& password);
  void logoutRequested();

private:
  void handleLoginButton();
  void updatePlaceholder();
  void updateEnabledState();

  QComboBox* entryCombo_{nullptr};
  QLineEdit* urlEdit_{nullptr};
  QLineEdit* usernameEdit_{nullptr};
  QLineEdit* passwordEdit_{nullptr};
  QPushButton* loginButton_{nullptr};
  QLabel* statusLabel_{nullptr};
  QLabel* routeHintLabel_{nullptr};

  QString autoFilledUrl_;
  QString vehicleHostHint_;

  bool loggedIn_{false};
  bool loginPending_{false};
  bool locked_{false};
  bool admin_{false};
};

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_LOG_SERVICE_CONNECTION_WIDGET_H

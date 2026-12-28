#include "ant_ui/ui/log_service_connection_widget.h"

#include <QComboBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>

namespace ant_ui
{
namespace ui
{
namespace
{

QWidget* makeField(const QString& caption, QWidget* field, QWidget* parent)
{
  auto* block = new QWidget(parent);
  auto* layout = new QVBoxLayout(block);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(4);
  auto* label = new QLabel(caption, block);
  label->setObjectName(QStringLiteral("logServiceFieldCaption"));
  label->setStyleSheet(QStringLiteral("color:#475467; font-size:12px; font-weight:600;"));
  layout->addWidget(label);
  layout->addWidget(field);
  return block;
}

}  // namespace

LogServiceConnectionWidget::LogServiceConnectionWidget(QWidget* parent) : QWidget(parent)
{
  setObjectName(QStringLiteral("logServiceConnectionWidget"));
  auto* outer = new QVBoxLayout(this);
  outer->setContentsMargins(0, 0, 0, 0);
  auto* group = new QGroupBox(QStringLiteral("连接日志服务器"), this);
  group->setObjectName(QStringLiteral("logServiceConnectionGroup"));
  outer->addWidget(group);

  entryCombo_ = new QComboBox(group);
  entryCombo_->setObjectName(QStringLiteral("logServiceEntryCombo"));
  entryCombo_->addItem(QStringLiteral("中央服务器  ·  默认 :32180"),
                       static_cast<int>(protocol::LogServiceEntry::Central));
  entryCombo_->addItem(QStringLiteral("车端局域网  ·  本车 :32181"),
                       static_cast<int>(protocol::LogServiceEntry::VehicleLan));
  entryCombo_->addItem(QStringLiteral("网线传输  ·  车端直连 :32181（推荐大文件）"),
                       static_cast<int>(protocol::LogServiceEntry::VehicleLanWired));
  entryCombo_->setMinimumWidth(320);
  entryCombo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);

  urlEdit_ = new QLineEdit(group);
  urlEdit_->setObjectName(QStringLiteral("logServiceBaseUrlEdit"));
  urlEdit_->setClearButtonEnabled(true);
  urlEdit_->setMinimumWidth(300);

  usernameEdit_ = new QLineEdit(group);
  usernameEdit_->setObjectName(QStringLiteral("logServiceUsernameEdit"));
  usernameEdit_->setPlaceholderText(QStringLiteral("输入登录账号（不会保存）"));
  usernameEdit_->setClearButtonEnabled(true);

  passwordEdit_ = new QLineEdit(group);
  passwordEdit_->setObjectName(QStringLiteral("logServicePasswordEdit"));
  passwordEdit_->setEchoMode(QLineEdit::Password);
  passwordEdit_->setPlaceholderText(QStringLiteral("仅用于本次登录，不会保存"));

  loginButton_ = new QPushButton(QStringLiteral("登录"), group);
  loginButton_->setObjectName(QStringLiteral("logServiceLoginButton"));
  loginButton_->setProperty("primary", true);
  loginButton_->setDefault(false);
  loginButton_->setAutoDefault(false);
  loginButton_->setMinimumWidth(116);
  loginButton_->setMinimumHeight(34);
  loginButton_->setCursor(Qt::PointingHandCursor);

  auto* grid = new QGridLayout(group);
  grid->setContentsMargins(16, 16, 16, 12);
  grid->setHorizontalSpacing(12);
  grid->setVerticalSpacing(10);
  grid->addWidget(makeField(QStringLiteral("传输线路 / 入口"), entryCombo_, group), 0, 0);
  grid->addWidget(makeField(QStringLiteral("服务器 IP / Base URL"), urlEdit_, group), 0, 1);
  grid->addWidget(loginButton_, 0, 2, Qt::AlignBottom);
  grid->addWidget(makeField(QStringLiteral("账号"), usernameEdit_, group), 1, 0);
  grid->addWidget(makeField(QStringLiteral("密码"), passwordEdit_, group), 1, 1);

  statusLabel_ = new QLabel(QStringLiteral("未登录"), group);
  statusLabel_->setObjectName(QStringLiteral("logServiceSessionLabel"));
  statusLabel_->setWordWrap(true);
  statusLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  statusLabel_->setMinimumHeight(22);
  grid->addWidget(statusLabel_, 2, 0, 1, 3);

  routeHintLabel_ = new QLabel(group);
  routeHintLabel_->setObjectName(QStringLiteral("logServiceRouteHint"));
  routeHintLabel_->setWordWrap(true);
  routeHintLabel_->setStyleSheet(QStringLiteral("color:#667085; font-size:12px;"));
  grid->addWidget(routeHintLabel_, 3, 0, 1, 3);

  grid->setColumnMinimumWidth(0, 320);
  grid->setColumnStretch(1, 1);

  connect(loginButton_, &QPushButton::clicked, this,
          &LogServiceConnectionWidget::handleLoginButton);
  connect(entryCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
    // 用户切回中央服务器时，不再把之后的自动填 IP 当作“仍跟随车体连接”。
    if (entry() == protocol::LogServiceEntry::Central)
    {
      autoFilledUrl_.clear();
    }
    updatePlaceholder();
  });
  connect(urlEdit_, &QLineEdit::textEdited, this, [this](const QString& text) {
    if (text.trimmed() != autoFilledUrl_)
    {
      autoFilledUrl_.clear();
    }
  });
  connect(passwordEdit_, &QLineEdit::returnPressed, this,
          &LogServiceConnectionWidget::handleLoginButton);
  connect(usernameEdit_, &QLineEdit::returnPressed, passwordEdit_,
          qOverload<>(&QWidget::setFocus));
  updatePlaceholder();
  updateEnabledState();
}

protocol::LogServiceEntry LogServiceConnectionWidget::entry() const
{
  const int value = entryCombo_->currentData().toInt();
  if (value == static_cast<int>(protocol::LogServiceEntry::VehicleLan))
  {
    return protocol::LogServiceEntry::VehicleLan;
  }
  if (value == static_cast<int>(protocol::LogServiceEntry::VehicleLanWired))
  {
    return protocol::LogServiceEntry::VehicleLanWired;
  }
  return protocol::LogServiceEntry::Central;
}

void LogServiceConnectionWidget::setEntry(protocol::LogServiceEntry entry)
{
  if (loggedIn_ || loginPending_ || locked_)
  {
    return;
  }
  const int index = entryCombo_->findData(static_cast<int>(entry));
  if (index >= 0)
  {
    entryCombo_->setCurrentIndex(index);
  }
}

QUrl LogServiceConnectionWidget::normalizedBaseUrl(QString* error) const
{
  QUrl url;
  QString localError;
  if (!protocol::normalizeLogServiceBaseUrl(urlEdit_->text(), entry(), &url, &localError))
  {
    if (error != nullptr)
    {
      *error = localError;
    }
    return QUrl();
  }
  if (error != nullptr)
  {
    error->clear();
  }
  return url;
}

QString LogServiceConnectionWidget::username() const
{
  return usernameEdit_->text().trimmed();
}

QString LogServiceConnectionWidget::password() const
{
  return passwordEdit_->text();
}

void LogServiceConnectionWidget::setLoggedIn(bool loggedIn, const QString& name, bool admin)
{
  loggedIn_ = loggedIn;
  admin_ = admin;
  if (loggedIn)
  {
    passwordEdit_->clear();
    const QString displayName = name.trimmed().isEmpty() ? QStringLiteral("（未命名账号）") : name;
    statusLabel_->setText(QStringLiteral("已登录：%1 · %2")
                              .arg(displayName, admin ? QStringLiteral("管理员")
                                                      : QStringLiteral("普通账号")));
    statusLabel_->setStyleSheet(QStringLiteral("color:#067647; font-weight:600;"));
  }
  updateEnabledState();
}

void LogServiceConnectionWidget::setLoginPending(bool pending)
{
  loginPending_ = pending;
  if (pending)
  {
    setStatus(QStringLiteral("正在登录…"), false);
  }
  updateEnabledState();
}

void LogServiceConnectionWidget::setLocked(bool locked)
{
  locked_ = locked;
  updateEnabledState();
}

void LogServiceConnectionWidget::setStatus(const QString& text, bool error)
{
  statusLabel_->setText(text);
  statusLabel_->setStyleSheet(error ? QStringLiteral("color:#b42318; font-weight:600;")
                                    : QStringLiteral("color:#475467;"));
}

void LogServiceConnectionWidget::applyVehicleHost(const QString& host)
{
  QString normalized = host.trimmed();
  if (normalized.isEmpty())
  {
    return;
  }
  // 裸露的 IPv6 写成 [addr] 才是合法的 URL/Base URL 主机部分。
  if (normalized.contains(QLatin1Char(':')) && !normalized.startsWith(QLatin1Char('[')))
  {
    normalized = QLatin1Char('[') + normalized + QLatin1Char(']');
  }
  vehicleHostHint_ = normalized;
  if (loggedIn_ || loginPending_ || locked_)
  {
    return;
  }
  const QString current = urlEdit_->text().trimmed();
  const bool autoEligible =
      current.isEmpty() || (!autoFilledUrl_.isEmpty() && current == autoFilledUrl_);
  if (!autoEligible)
  {
    return;
  }
  if (entry() == protocol::LogServiceEntry::Central)
  {
    const QSignalBlocker blocker(entryCombo_);
    const int index = entryCombo_->findData(
        static_cast<int>(protocol::LogServiceEntry::VehicleLan));
    if (index >= 0)
    {
      entryCombo_->setCurrentIndex(index);
    }
    updatePlaceholder();
  }
  urlEdit_->setText(normalized);
  autoFilledUrl_ = normalized;
  urlEdit_->setToolTip(QStringLiteral("已从车体连接自动填入车体 IP：%1（端口按所选线路自动补全）")
                           .arg(normalized));
}

void LogServiceConnectionWidget::updatePlaceholder()
{
  switch (entry())
  {
    case protocol::LogServiceEntry::Central:
      urlEdit_->setPlaceholderText(
          QStringLiteral("填服务器 IP（自动补 :32180），或完整 http(s):// 代理入口"));
      routeHintLabel_->setText(
          QStringLiteral("中央服务器：按账号权限选择车辆，适合已接入中央日志服务的现场。"));
      break;
    case protocol::LogServiceEntry::VehicleLan:
      urlEdit_->setPlaceholderText(
          QStringLiteral("填车辆 IP（自动补 :32181），或完整 http(s):// 入口"));
      routeHintLabel_->setText(
          QStringLiteral("车端局域网：直连目标车辆，只能操作本车（车端日志服务默认 :32181）。"));
      break;
    case protocol::LogServiceEntry::VehicleLanWired:
      urlEdit_->setPlaceholderText(
          QStringLiteral("填网线网段内的车辆 IP（自动补 :32181），或完整 http://IP:32181"));
      routeHintLabel_->setText(
          QStringLiteral("网线传输：使用车端同一日志接口（:32181），推荐约 30 GB 大文件。"
                         "请填有线网卡同网段内的车体 IP；连接车体后会自动填入车体 IP，也可手动修改。"));
      break;
  }
}

void LogServiceConnectionWidget::updateEnabledState()
{
  const bool editable = !loggedIn_ && !loginPending_ && !locked_;
  entryCombo_->setEnabled(editable);
  urlEdit_->setEnabled(editable);
  usernameEdit_->setEnabled(editable);
  passwordEdit_->setEnabled(editable);
  loginButton_->setEnabled(!locked_ && !loginPending_);
  loginButton_->setText(loginPending_ ? QStringLiteral("正在登录…")
                                      : (loggedIn_ ? QStringLiteral("退出登录")
                                                   : QStringLiteral("登录")));
}

void LogServiceConnectionWidget::handleLoginButton()
{
  if (loginPending_ || locked_)
  {
    return;
  }
  if (loggedIn_)
  {
    emit logoutRequested();
    return;
  }
  QString error;
  const QUrl url = normalizedBaseUrl(&error);
  if (url.isEmpty())
  {
    setStatus(error, true);
    urlEdit_->setFocus();
    return;
  }
  if (username().isEmpty())
  {
    setStatus(QStringLiteral("请输入登录账号"), true);
    usernameEdit_->setFocus();
    return;
  }
  if (password().isEmpty())
  {
    setStatus(QStringLiteral("请输入登录密码"), true);
    passwordEdit_->setFocus();
    return;
  }
  setStatus(QStringLiteral("正在登录…"), false);
  emit loginRequested(entry(), url, username(), password());
}

}  // namespace ui
}  // namespace ant_ui

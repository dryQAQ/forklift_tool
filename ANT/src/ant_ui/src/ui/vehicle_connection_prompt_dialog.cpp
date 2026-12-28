#include "ant_ui/ui/vehicle_connection_prompt_dialog.h"

#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

namespace ant_ui
{
namespace ui
{
namespace
{

/** @brief 端口默认值与可选范围（与设置窗口「车体网关」一致，避开保留端口）。 */
constexpr int kDefaultPort = 9100;
constexpr int kMinPort = 1024;
constexpr int kMaxPort = 65535;

}  // namespace

VehicleConnectionPromptDialog::VehicleConnectionPromptDialog(QWidget* parent)
  : AntDialog(parent)
{
  setObjectName(QStringLiteral("vehicleConnectionPromptDialog"));
  setDialogTitle(QStringLiteral("未连接车体"));
  setMinimumCardSize(QSize(460, 260));
  setResizable(false);
  setCloseOnMaskClick(false);
  buildUi();
  updateConnectEnabled();
}

VehicleConnectionPromptDialog::~VehicleConnectionPromptDialog() = default;

void VehicleConnectionPromptDialog::buildUi()
{
  QWidget* const body = bodyWidget();
  QVBoxLayout* const layout = contentLayout();
  layout->setContentsMargins(20, 14, 20, 14);
  layout->setSpacing(10);

  messageLabel_ = new QLabel(
      QStringLiteral("提示：未连接车体，请连接车体使用本工具。"), body);
  messageLabel_->setObjectName(QStringLiteral("vehiclePromptMessage"));
  messageLabel_->setWordWrap(true);
  layout->addWidget(messageLabel_);

  auto* form = new QFormLayout();
  form->setContentsMargins(0, 0, 0, 0);
  form->setHorizontalSpacing(12);
  form->setVerticalSpacing(8);
  form->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);

  // 允许主机名：不做 IP 校验，只要求非空（局域网里也常用车体主机名）。
  hostEdit_ = new QLineEdit(body);
  hostEdit_->setObjectName(QStringLiteral("vehiclePromptHost"));
  hostEdit_->setPlaceholderText(QStringLiteral("192.168.1.100"));
  hostEdit_->setClearButtonEnabled(true);
  hostEdit_->setMinimumWidth(240);
  form->addRow(QStringLiteral("IP / 主机"), hostEdit_);

  portSpin_ = new QSpinBox(body);
  portSpin_->setObjectName(QStringLiteral("vehiclePromptPort"));
  portSpin_->setRange(kMinPort, kMaxPort);
  portSpin_->setValue(kDefaultPort);
  portSpin_->setMinimumWidth(120);
  form->addRow(QStringLiteral("端口"), portSpin_);
  layout->addLayout(form);

  statusLabel_ = new QLabel(body);
  statusLabel_->setObjectName(QStringLiteral("vehiclePromptStatus"));
  statusLabel_->setWordWrap(true);
  statusLabel_->setVisible(false);
  // 与 init_vehicle_pose_dialog / vehicle_file_browser_dialog 的状态行同色。
  statusLabel_->setStyleSheet(QStringLiteral("color: #555555;"));
  layout->addWidget(statusLabel_);

  QHBoxLayout* const buttons = actionLayout();
  buttons->addStretch(1);
  connectButton_ = addActionButton(QStringLiteral("连接车体"),
                                   QStringLiteral("vehiclePromptConnect"),
                                   ActionRole::Primary);
  offlineButton_ = addActionButton(QStringLiteral("我已知晓，开启离线连接"),
                                   QStringLiteral("vehiclePromptOffline"));
  closeButton_ = addActionButton(QStringLiteral("关闭弹窗"),
                                 QStringLiteral("vehiclePromptClose"));
  // 不设默认按钮：host 行内回车只走 returnPressed，不会再触发一次底部按钮。
  for (QPushButton* button : {connectButton_, offlineButton_, closeButton_})
  {
    button->setAutoDefault(false);
    button->setDefault(false);
  }

  connect(hostEdit_, &QLineEdit::textChanged, this,
          &VehicleConnectionPromptDialog::updateConnectEnabled);
  connect(hostEdit_, &QLineEdit::returnPressed, this,
          &VehicleConnectionPromptDialog::requestConnect);
  connect(connectButton_, &QPushButton::clicked, this,
          &VehicleConnectionPromptDialog::requestConnect);
  connect(offlineButton_, &QPushButton::clicked, this, [this]() {
    emit offlineModeRequested();
    accept();
  });
  connect(closeButton_, &QPushButton::clicked, this, &QDialog::reject);
}

void VehicleConnectionPromptDialog::updateConnectEnabled()
{
  if (connectButton_ == nullptr)
  {
    return;
  }
  // 地址为空或正在连接时不允许再发请求，避免空地址/重复连接。
  connectButton_->setEnabled(!busy_ && !host().isEmpty());
}

void VehicleConnectionPromptDialog::refreshStatusText()
{
  if (statusLabel_ == nullptr)
  {
    return;
  }
  const QString text = busy_ ? QStringLiteral("正在连接车体…") : statusText_;
  statusLabel_->setText(text);
  statusLabel_->setVisible(!text.isEmpty());
}

void VehicleConnectionPromptDialog::requestConnect()
{
  if (busy_)
  {
    return;
  }
  const QString trimmed = host();
  if (trimmed.isEmpty())
  {
    return;
  }
  // 只发意图：连接成功/失败由调用方处理，弹窗保持打开等结果。
  emit connectRequested(trimmed, port());
}

void VehicleConnectionPromptDialog::setEndpoint(const QString& host, int port)
{
  if (hostEdit_ != nullptr)
  {
    hostEdit_->setText(host.trimmed());
  }
  if (portSpin_ != nullptr)
  {
    // 越界值由 QSpinBox 自动夹到 1024~65535。
    portSpin_->setValue(port);
  }
  updateConnectEnabled();
}

QString VehicleConnectionPromptDialog::host() const
{
  return hostEdit_ != nullptr ? hostEdit_->text().trimmed() : QString();
}

int VehicleConnectionPromptDialog::port() const
{
  return portSpin_ != nullptr ? portSpin_->value() : kDefaultPort;
}

void VehicleConnectionPromptDialog::setStatusText(const QString& text)
{
  statusText_ = text;
  refreshStatusText();
}

void VehicleConnectionPromptDialog::setBusy(bool busy)
{
  busy_ = busy;
  updateConnectEnabled();
  refreshStatusText();
}

}  // namespace ui
}  // namespace ant_ui

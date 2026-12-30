#include "forklift_nav_deploy/ui/vehicle_error_widget.h"

#include "forklift_nav_deploy/ui/dialog_presenter.h"
#include "forklift_nav_deploy/ui/vehicle_error_monitor.h"

#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

namespace forklift_nav {
namespace {

struct LevelPresentation { QString text; QString background; QString border; };

LevelPresentation presentation(VehicleErrorLevel level) {
  switch (level) {
    case VehicleErrorLevel::Normal: return {QStringLiteral("NORMAL"), QStringLiteral("#246B45"), QStringLiteral("#4CAF79")};
    case VehicleErrorLevel::Warning: return {QStringLiteral("WARNING"), QStringLiteral("#80651A"), QStringLiteral("#D4A72C")};
    case VehicleErrorLevel::Error: return {QStringLiteral("ERROR"), QStringLiteral("#8A2D2D"), QStringLiteral("#E05A5A")};
    case VehicleErrorLevel::Unknown: return {QStringLiteral("UNKNOWN"), QStringLiteral("#75501E"), QStringLiteral("#D18B31")};
    case VehicleErrorLevel::Disconnected: default: return {QStringLiteral("未连接"), QStringLiteral("#4B4B4B"), QStringLiteral("#7A7A7A")};
  }
}

class VehicleErrorDialog : public QDialog {
public:
  explicit VehicleErrorDialog(VehicleErrorMonitor* monitor, QWidget* parent)
      : QDialog(parent), monitor_(monitor) {
    setWindowTitle(QStringLiteral("车体实时信息"));
    setMinimumWidth(520);
    auto* title = new QLabel(QStringLiteral("声光控制实时状态"), this);
    title->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: bold;"));
    connectionLabel_ = new QLabel(this);
    codeLabel_ = new QLabel(this);
    levelLabel_ = new QLabel(this);
    nameLabel_ = new QLabel(this);
    descriptionLabel_ = new QLabel(this);
    descriptionLabel_->setWordWrap(true);
    sourceLabel_ = new QLabel(this);
    configLabel_ = new QLabel(this);
    configLabel_->setWordWrap(true);
    receivedLabel_ = new QLabel(this);
    auto* form = new QFormLayout();
    form->setLabelAlignment(Qt::AlignRight | Qt::AlignTop);
    form->addRow(QStringLiteral("连接状态："), connectionLabel_);
    form->addRow(QStringLiteral("当前 code："), codeLabel_);
    form->addRow(QStringLiteral("报警等级："), levelLabel_);
    form->addRow(QStringLiteral("状态名称："), nameLabel_);
    form->addRow(QStringLiteral("错误信息："), descriptionLabel_);
    form->addRow(QStringLiteral("配置来源："), sourceLabel_);
    form->addRow(QStringLiteral("配置文件："), configLabel_);
    form->addRow(QStringLiteral("接收时间："), receivedLabel_);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    buttons->button(QDialogButtonBox::Close)->setText(QStringLiteral("关闭"));
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(18, 16, 18, 14);
    layout->setSpacing(12);
    layout->addWidget(title);
    layout->addLayout(form);
    layout->addWidget(buttons);
    if (monitor_) connect(monitor_, &VehicleErrorMonitor::stateChanged, this, [this]() { refresh(); });
    refresh();
  }

private:
  void refresh() {
    if (!monitor_) return;
    const VehicleErrorState& state = monitor_->state();
    const LevelPresentation style = presentation(state.level);
    connectionLabel_->setText(state.connected ? QStringLiteral("已连接") : QStringLiteral("未连接"));
    connectionLabel_->setStyleSheet(QStringLiteral("font-weight: bold; color: %1;").arg(style.border));
    codeLabel_->setText(state.code.isEmpty() ? QStringLiteral("-") : state.code);
    levelLabel_->setText(style.text);
    levelLabel_->setStyleSheet(QStringLiteral("font-weight: bold; color: %1;").arg(style.border));
    nameLabel_->setText(state.name);
    descriptionLabel_->setText(state.description.isEmpty() ? QStringLiteral("-") : state.description);
    sourceLabel_->setText(state.source.isEmpty() ? QStringLiteral("-") : state.source);
    QString config = monitor_->configPath().isEmpty() ? QStringLiteral("未配置") : monitor_->configPath();
    if (!monitor_->configError().isEmpty()) config += QStringLiteral("\n%1").arg(monitor_->configError());
    if (!monitor_->timingWarning().isEmpty()) config += QStringLiteral("\n%1").arg(monitor_->timingWarning());
    configLabel_->setText(config);
    receivedLabel_->setText(state.receivedAt.isValid()
        ? state.receivedAt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz"))
        : QStringLiteral("尚未收到数据"));
  }

  VehicleErrorMonitor* monitor_;
  QLabel* connectionLabel_;
  QLabel* codeLabel_;
  QLabel* levelLabel_;
  QLabel* nameLabel_;
  QLabel* descriptionLabel_;
  QLabel* sourceLabel_;
  QLabel* configLabel_;
  QLabel* receivedLabel_;
};

}  // namespace

VehicleErrorWidget::VehicleErrorWidget(VehicleErrorMonitor* monitor, QWidget* parent)
    : QFrame(parent), monitor_(monitor), levelLabel_(new QLabel(this)),
      messageLabel_(new QLabel(this)), codeLabel_(new QLabel(this)) {
  setObjectName(QStringLiteral("vehicleErrorStatus"));
  setFixedHeight(48);
  setMinimumWidth(180);
  levelLabel_->setAlignment(Qt::AlignCenter);
  levelLabel_->setFixedWidth(76);
  messageLabel_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
  messageLabel_->setTextFormat(Qt::PlainText);
  codeLabel_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
  codeLabel_->setMinimumWidth(76);
  auto* layout = new QHBoxLayout(this);
  layout->setContentsMargins(8, 6, 10, 6);
  layout->setSpacing(9);
  layout->addWidget(levelLabel_);
  layout->addWidget(messageLabel_, 1);
  layout->addWidget(codeLabel_);
  if (monitor_) connect(monitor_, &VehicleErrorMonitor::stateChanged, this, &VehicleErrorWidget::refresh);
  refresh();
}

void VehicleErrorWidget::showDetailsDialog(QWidget* parent) {
  VehicleErrorDialog dialog(monitor_, parent ? parent : window());
  DialogPresenter::exec(&dialog, parent ? parent : window());
}

void VehicleErrorWidget::refresh() {
  if (!monitor_) return;
  const VehicleErrorState& state = monitor_->state();
  const LevelPresentation style = presentation(state.level);
  setStyleSheet(QStringLiteral(
      "QFrame#vehicleErrorStatus { background: rgba(38, 38, 38, 0.95); border: 1px solid %1; border-radius: 4px; }"
      "QLabel { color: #F2F2F2; border: none; background: transparent; font-size: 12px; }").arg(style.border));
  levelLabel_->setText(style.text);
  levelLabel_->setStyleSheet(QStringLiteral("background: %1; color: white; font-weight: bold; padding: 4px; border-radius: 2px;").arg(style.background));
  messageLabel_->setText(state.description.isEmpty() ? state.name : state.description);
  messageLabel_->setToolTip(state.name);
  codeLabel_->setText(state.code);
  setToolTip(state.description);
}

}  // namespace forklift_nav

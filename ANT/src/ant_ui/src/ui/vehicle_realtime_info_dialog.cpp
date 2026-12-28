#include "ant_ui/ui/vehicle_realtime_info_dialog.h"

#include <QFormLayout>
#include <QHideEvent>
#include <QLabel>
#include <QPushButton>
#include <QShowEvent>
#include <QSizePolicy>
#include <QTimer>
#include <QVBoxLayout>

namespace ant_ui
{
namespace ui
{
namespace
{

constexpr int kRefreshIntervalMs = 200;

struct LevelPresentation
{
  QString text;
  QString color;
};

LevelPresentation levelPresentation(forklift_nav::VehicleErrorLevel level)
{
  using forklift_nav::VehicleErrorLevel;
  switch (level)
  {
    case VehicleErrorLevel::Normal:
      return {QStringLiteral("NORMAL"), QStringLiteral("#2e7d32")};
    case VehicleErrorLevel::Warning:
      return {QStringLiteral("WARNING"), QStringLiteral("#9a6700")};
    case VehicleErrorLevel::Error:
      return {QStringLiteral("ERROR"), QStringLiteral("#c62828")};
    case VehicleErrorLevel::Unknown:
      return {QStringLiteral("UNKNOWN"), QStringLiteral("#b35c00")};
    case VehicleErrorLevel::Disconnected:
    default:
      return {QStringLiteral("未连接"), QStringLiteral("#6b7280")};
  }
}

QLabel* makeValueLabel(const QString& objectName, QWidget* parent)
{
  auto* label = new QLabel(parent);
  label->setObjectName(objectName);
  label->setTextFormat(Qt::PlainText);
  label->setWordWrap(true);
  label->setTextInteractionFlags(Qt::TextSelectableByMouse);
  label->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
  label->setMinimumWidth(320);
  return label;
}

}  // namespace

VehicleRealtimeInfoDialog::VehicleRealtimeInfoDialog(SnapshotProvider provider,
                                                     QWidget* parent)
  : AntDialog(parent)
  , provider_(std::move(provider))
{
  setObjectName(QStringLiteral("vehicleRealtimeInfoDialog"));
  setDialogTitle(QStringLiteral("车体实时信息"));
  setCardSize(QSize(620, 500));
  setMinimumCardSize(QSize(520, 400));
  setResizable(true);
  setStyleSheet(QStringLiteral(
      "QWidget#antDialogBody QLabel { color:#203040; background:transparent; }"
      "QLabel#vehicleRealtimeHeading { font-size:17px; font-weight:600; }"
      "QLabel#vehicleRealtimeConfigLabel, QLabel#vehicleRealtimeDescriptionLabel {"
      "  color:#35475a; }"));

  buildUi();

  refreshTimer_ = new QTimer(this);
  refreshTimer_->setObjectName(QStringLiteral("vehicleRealtimeRefreshTimer"));
  refreshTimer_->setInterval(kRefreshIntervalMs);
  connect(refreshTimer_, &QTimer::timeout, this, &VehicleRealtimeInfoDialog::refreshNow);
  refreshNow();
}

VehicleRealtimeInfoDialog::~VehicleRealtimeInfoDialog() = default;

void VehicleRealtimeInfoDialog::buildUi()
{
  auto* content = new QWidget(bodyWidget());
  auto* layout = new QVBoxLayout(content);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(14);

  headingLabel_ = new QLabel(QStringLiteral("声光控制实时状态"), content);
  headingLabel_->setObjectName(QStringLiteral("vehicleRealtimeHeading"));
  layout->addWidget(headingLabel_);

  auto* form = new QFormLayout();
  form->setContentsMargins(0, 0, 0, 0);
  form->setHorizontalSpacing(14);
  form->setVerticalSpacing(10);
  form->setLabelAlignment(Qt::AlignLeft | Qt::AlignTop);
  form->setFormAlignment(Qt::AlignLeft | Qt::AlignTop);
  form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

  connectionLabel_ = makeValueLabel(QStringLiteral("vehicleRealtimeConnectionLabel"), content);
  codeLabel_ = makeValueLabel(QStringLiteral("vehicleRealtimeCodeLabel"), content);
  levelLabel_ = makeValueLabel(QStringLiteral("vehicleRealtimeLevelLabel"), content);
  nameLabel_ = makeValueLabel(QStringLiteral("vehicleRealtimeNameLabel"), content);
  descriptionLabel_ =
      makeValueLabel(QStringLiteral("vehicleRealtimeDescriptionLabel"), content);
  sourceLabel_ = makeValueLabel(QStringLiteral("vehicleRealtimeSourceLabel"), content);
  configLabel_ =
      makeValueLabel(QStringLiteral("vehicleRealtimeConfigLabel"), content);
  receivedLabel_ =
      makeValueLabel(QStringLiteral("vehicleRealtimeReceivedLabel"), content);

  form->addRow(QStringLiteral("连接状态："), connectionLabel_);
  form->addRow(QStringLiteral("当前 code："), codeLabel_);
  form->addRow(QStringLiteral("报警等级："), levelLabel_);
  form->addRow(QStringLiteral("状态名称："), nameLabel_);
  form->addRow(QStringLiteral("错误信息："), descriptionLabel_);
  form->addRow(QStringLiteral("配置来源："), sourceLabel_);
  form->addRow(QStringLiteral("配置文件："), configLabel_);
  form->addRow(QStringLiteral("接收时间："), receivedLabel_);
  layout->addLayout(form);
  layout->addStretch(1);
  contentLayout()->addWidget(content, 1);

  // 与参考图一致：关闭按钮靠右下，而不是铺满整行。
  actionLayout()->addStretch(1);
  QPushButton* closeButton =
      addActionButton(QStringLiteral("关闭"), QStringLiteral("vehicleRealtimeCloseButton"),
                      ActionRole::Secondary);
  connect(closeButton, &QPushButton::clicked, this, &QDialog::reject);
}

void VehicleRealtimeInfoDialog::showEvent(QShowEvent* event)
{
  AntDialog::showEvent(event);
  refreshTimer_->start();
  refreshNow();
}

void VehicleRealtimeInfoDialog::hideEvent(QHideEvent* event)
{
  refreshTimer_->stop();
  AntDialog::hideEvent(event);
}

void VehicleRealtimeInfoDialog::refreshNow()
{
  const VehicleRealtimeInfoSnapshot snapshot =
      provider_ ? provider_() : VehicleRealtimeInfoSnapshot();
  const forklift_nav::VehicleErrorState& state = snapshot.state;
  const bool loading = snapshot.loadingConfig && state.connected;
  const LevelPresentation presentation = levelPresentation(state.level);

  connectionLabel_->setText(state.connected ? QStringLiteral("已连接")
                                            : QStringLiteral("未连接"));
  // 已连接时沿用报警等级颜色（与车体工具的实时状态条一致）：ERROR 红、正常绿。
  const QString connectionColor =
      !state.connected ? QStringLiteral("#6b7280")
                       : loading ? QStringLiteral("#2e7d32")
                                 : presentation.color;
  connectionLabel_->setStyleSheet(
      QStringLiteral("font-weight:600; color:%1;").arg(connectionColor));

  codeLabel_->setText(state.code.isEmpty() ? QStringLiteral("—") : state.code);
  levelLabel_->setText(loading ? QStringLiteral("—") : presentation.text);
  levelLabel_->setStyleSheet(loading
                                 ? QStringLiteral("font-weight:600; color:#6b7280;")
                                 : QStringLiteral("font-weight:600; color:%1;")
                                       .arg(presentation.color));
  nameLabel_->setText(loading ? QStringLiteral("正在读取配置…")
                              : (state.name.isEmpty() ? QStringLiteral("—") : state.name));
  descriptionLabel_->setText(
      loading ? QStringLiteral("正在读取车体声光配置…")
              : (state.description.isEmpty() ? QStringLiteral("—") : state.description));
  sourceLabel_->setText(loading ? QStringLiteral("—")
                                : (state.source.isEmpty() ? QStringLiteral("—")
                                                          : state.source));
  configLabel_->setText(snapshot.configPath.isEmpty() ? QStringLiteral("未配置")
                                                      : snapshot.configPath);
  receivedLabel_->setText(state.receivedAt.isValid()
                              ? state.receivedAt.toString(
                                    QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz"))
                              : QStringLiteral("尚未收到数据"));
}

}  // namespace ui
}  // namespace ant_ui

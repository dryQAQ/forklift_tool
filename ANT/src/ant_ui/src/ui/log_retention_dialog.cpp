#include "ant_ui/ui/log_retention_dialog.h"

#include "ant_ui/ui/log_service_connection_widget.h"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTableWidget>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include <cmath>

namespace ant_ui
{
namespace ui
{
namespace
{

constexpr qint64 kBytesPerGiB = 1073741824LL;
constexpr int kRetentionPollMs = 2000;
constexpr int kRetentionBackgroundMs = 5000;

const QStringList& retentionModuleNames()
{
  static const QStringList names{QStringLiteral("perception"), QStringLiteral("planning"),
                                 QStringLiteral("localization"), QStringLiteral("control"),
                                 QStringLiteral("peripheral"), QStringLiteral("system")};
  return names;
}

QString moduleDisplayName(const QString& name)
{
  if (name == QStringLiteral("perception"))
  {
    return QStringLiteral("perception（感知）");
  }
  if (name == QStringLiteral("planning"))
  {
    return QStringLiteral("planning（规划）");
  }
  if (name == QStringLiteral("localization"))
  {
    return QStringLiteral("localization（定位）");
  }
  if (name == QStringLiteral("control"))
  {
    return QStringLiteral("control（控制）");
  }
  if (name == QStringLiteral("peripheral"))
  {
    return QStringLiteral("peripheral（外设）");
  }
  if (name == QStringLiteral("system"))
  {
    return QStringLiteral("system（系统）");
  }
  return name;
}

QString numberText(double value)
{
  return QString::number(value, 'g', 12);
}

QString revisionText(const QString& revision)
{
  return revision.isEmpty() ? QStringLiteral("（空串，初始版本）") : revision;
}

QString localTimeText(qint64 seconds)
{
  if (seconds < 0)
  {
    return QStringLiteral("—");
  }
  return QDateTime::fromSecsSinceEpoch(seconds, Qt::UTC)
      .toLocalTime()
      .toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
}

bool numberValue(const QJsonValue& value, double* out)
{
  if (!value.isDouble())
  {
    return false;
  }
  const double number = value.toDouble();
  if (!std::isfinite(number))
  {
    return false;
  }
  if (out != nullptr)
  {
    *out = number;
  }
  return true;
}

bool integerValue(const QJsonValue& value, qint64* out)
{
  double number = 0.0;
  if (!numberValue(value, &number) || std::floor(number) != number)
  {
    return false;
  }
  if (number < -9007199254740992.0 || number > 9007199254740992.0)
  {
    return false;
  }
  if (out != nullptr)
  {
    *out = static_cast<qint64>(number);
  }
  return true;
}

QDoubleSpinBox* makeDoubleSpin(QWidget* parent, double minimum, double maximum, int decimals,
                               double step, const QString& suffix, const QString& objectName)
{
  auto* spin = new QDoubleSpinBox(parent);
  spin->setObjectName(objectName);
  spin->setDecimals(decimals);
  spin->setRange(minimum, maximum);
  spin->setSingleStep(step);
  spin->setSuffix(suffix);
  spin->setKeyboardTracking(false);
  spin->setAccelerated(true);
  spin->setMinimumWidth(150);
  return spin;
}

}  // namespace

LogRetentionDialog::LogRetentionDialog(QWidget* parent) : QWidget(parent)
{
  setObjectName(QStringLiteral("logRetentionDialog"));
  setWindowTitle(QStringLiteral("日志留存配置"));
  setMinimumSize(960, 720);
  resize(1160, 950);
  client_ = new protocol::LogServiceClient(this);
  pollTimer_ = new QTimer(this);
  pollTimer_->setSingleShot(true);
  clockTimer_ = new QTimer(this);
  clockTimer_->setInterval(1000);
  backgroundTimer_ = new QTimer(this);
  backgroundTimer_->setInterval(kRetentionBackgroundMs);
  buildUi();
  wireSignals();
  connect(pollTimer_, &QTimer::timeout, this, &LogRetentionDialog::pollRetention);
  connect(clockTimer_, &QTimer::timeout, this, &LogRetentionDialog::refreshPresentation);
  connect(backgroundTimer_, &QTimer::timeout, this, [this]() {
    if (!loggedIn_ || !hasSnapshot_ || busy() || backgroundLoading_ ||
        connection_->entry() != protocol::LogServiceEntry::Central)
    {
      return;
    }
    requestSnapshot(true);
  });
  clockTimer_->start();
  backgroundTimer_->start();
  clearEditorForNoSnapshot();
  refreshPresentation();
}

LogRetentionDialog::~LogRetentionDialog()
{
  if (pollTimer_ != nullptr)
  {
    pollTimer_->stop();
  }
  if (clockTimer_ != nullptr)
  {
    clockTimer_->stop();
  }
  if (backgroundTimer_ != nullptr)
  {
    backgroundTimer_->stop();
  }
  polling_ = false;
  submitting_ = false;
  loadingSnapshot_ = false;
  backgroundLoading_ = false;
  ++pollToken_;
  ++pollSequence_;
  ++snapshotRequest_;
  if (client_ != nullptr)
  {
    client_->abortAll();
  }
}

void LogRetentionDialog::applyConnectedVehicleHost(const QString& host)
{
  if (connection_ != nullptr)
  {
    connection_->applyVehicleHost(host);
  }
}

void LogRetentionDialog::buildUi()
{
  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(14, 14, 14, 14);
  root->setSpacing(10);

  connection_ = new LogServiceConnectionWidget(this);
  root->addWidget(connection_);

  auto* scroll = new QScrollArea(this);
  scroll->setObjectName(QStringLiteral("logRetentionScrollArea"));
  scroll->setWidgetResizable(true);
  scroll->setFrameShape(QFrame::NoFrame);
  auto* content = new QWidget(scroll);
  auto* contentLayout = new QVBoxLayout(content);
  contentLayout->setContentsMargins(0, 0, 4, 0);
  contentLayout->setSpacing(10);
  scroll->setWidget(content);
  root->addWidget(scroll, 1);

  auto* stateGroup = new QGroupBox(QStringLiteral("当前留存策略（只读；提交前按最新 GET 校验）"), content);
  stateGroup->setObjectName(QStringLiteral("logRetentionStateGroup"));
  auto* stateLayout = new QVBoxLayout(stateGroup);
  stateLayout->setContentsMargins(12, 10, 12, 10);
  stateLayout->setSpacing(6);
  stateSummaryLabel_ = new QLabel(stateGroup);
  stateSummaryLabel_->setObjectName(QStringLiteral("logRetentionStateSummary"));
  stateSummaryLabel_->setWordWrap(true);
  stateSummaryLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  stateSummaryLabel_->setStyleSheet(QStringLiteral("color:#344054;"));
  stateLayout->addWidget(stateSummaryLabel_);
  readinessLabel_ = new QLabel(stateGroup);
  readinessLabel_->setObjectName(QStringLiteral("logRetentionReadinessLabel"));
  readinessLabel_->setWordWrap(true);
  readinessLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  readinessLabel_->setStyleSheet(QStringLiteral("color:#475467;"));
  stateLayout->addWidget(readinessLabel_);
  contentLayout->addWidget(stateGroup);

  editorGroup_ = new QGroupBox(QStringLiteral("修改留存策略（写车端日志磁盘）"), content);
  editorGroup_->setObjectName(QStringLiteral("logRetentionEditorGroup"));
  auto* editorLayout = new QVBoxLayout(editorGroup_);
  editorLayout->setContentsMargins(12, 10, 12, 10);
  editorLayout->setSpacing(10);

  auto* warning = new QLabel(
      QStringLiteral("警告：策略作用于车端日志磁盘。缩短天数、调低容量或提高最低可用空间都可能清理旧日志；"
                     "请先下载仍需保留的数据。已下载或已直存到服务器的文件单独管理。"),
      editorGroup_);
  warning->setObjectName(QStringLiteral("logRetentionWarningLabel"));
  warning->setWordWrap(true);
  warning->setStyleSheet(QStringLiteral("color:#b54708; font-weight:600;"));
  editorLayout->addWidget(warning);

  auto* globalForm = new QFormLayout();
  globalForm->setLabelAlignment(Qt::AlignLeft);
  globalForm->setFormAlignment(Qt::AlignLeft | Qt::AlignTop);
  globalForm->setHorizontalSpacing(10);
  globalForm->setVerticalSpacing(6);
  daysSpin_ = makeDoubleSpin(editorGroup_, 0.0, 365.0, 6, 0.5, QStringLiteral(" 天"),
                             QStringLiteral("logRetentionDaysSpin"));
  daysSpin_->setToolTip(QStringLiteral("0 表示关闭按天数清理；允许小数；范围 0–365。"));
  globalForm->addRow(QStringLiteral("整车保留天数（0–365，0=关闭按天数清理）："), daysSpin_);

  auto* bytesRow = new QHBoxLayout();
  bytesRow->setContentsMargins(0, 0, 0, 0);
  maxBytesSpin_ = makeDoubleSpin(editorGroup_, 0.0,
                                  static_cast<double>(protocol::kLogRetentionMaxBytes), 0,
                                  static_cast<double>(kBytesPerGiB), QStringLiteral(" 字节"),
                                  QStringLiteral("logRetentionMaxBytesSpin"));
  maxBytesSpin_->setToolTip(QStringLiteral("0–53687091200 字节的整数。设为 0 时实际自动按 50 GiB 执行。"));
  maxBytesSpin_->setMinimumWidth(190);
  bytesRow->addWidget(maxBytesSpin_);
  maxBytesHintLabel_ = new QLabel(editorGroup_);
  maxBytesHintLabel_->setObjectName(QStringLiteral("logRetentionMaxBytesHint"));
  maxBytesHintLabel_->setStyleSheet(QStringLiteral("color:#475467;"));
  bytesRow->addWidget(maxBytesHintLabel_, 1);
  globalForm->addRow(QStringLiteral("整车容量上限（max_bytes，整数）："), bytesRow);
  editorLayout->addLayout(globalForm);

  auto* moduleGroup = new QGroupBox(
      QStringLiteral("模块单独上限 module_retention（整表替换；勾选启用，未勾选=不限制该模块）"), editorGroup_);
  moduleGroup->setObjectName(QStringLiteral("logRetentionModuleGroup"));
  auto* moduleLayout = new QVBoxLayout(moduleGroup);
  moduleLayout->setContentsMargins(10, 8, 10, 8);
  moduleLayout->setSpacing(4);
  auto* moduleNote = new QLabel(
      QStringLiteral("设为 0 关闭该项单独限制。模块超限先清理该模块旧数据，整车超限可能清理整包。"
                     "只改一个模块也会提交整张表；全部取消勾选会提交 {} 清空模块单独上限。"
                     "接口不支持逐话题天数或容量。"),
      moduleGroup);
  moduleNote->setWordWrap(true);
  moduleNote->setStyleSheet(QStringLiteral("color:#475467;"));
  moduleLayout->addWidget(moduleNote);
  moduleTable_ = new QTableWidget(retentionModuleNames().size(), 4, moduleGroup);
  moduleTable_->setObjectName(QStringLiteral("logRetentionModuleTable"));
  moduleTable_->setHorizontalHeaderLabels(QStringList{
      QStringLiteral("模块"), QStringLiteral("单独限制"), QStringLiteral("天数（0–365）"),
      QStringLiteral("容量 max_bytes（0–53687091200 字节）")});
  moduleTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  moduleTable_->setSelectionMode(QAbstractItemView::NoSelection);
  moduleTable_->verticalHeader()->setVisible(false);
  moduleTable_->setAlternatingRowColors(true);
  moduleTable_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
  moduleTable_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
  moduleTable_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
  moduleTable_->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
  moduleTable_->setMinimumHeight(210);
  for (int row = 0; row < retentionModuleNames().size(); ++row)
  {
    const QString name = retentionModuleNames().at(row);
    auto* nameItem = new QTableWidgetItem(moduleDisplayName(name));
    nameItem->setData(Qt::UserRole, name);
    nameItem->setFlags(Qt::ItemIsEnabled);
    moduleTable_->setItem(row, 0, nameItem);
    auto* checkItem = new QTableWidgetItem(QStringLiteral("启用"));
    checkItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
    checkItem->setCheckState(Qt::Unchecked);
    moduleTable_->setItem(row, 1, checkItem);
    auto* daysSpin = makeDoubleSpin(moduleTable_, 0.0, 365.0, 6, 0.5, QStringLiteral(" 天"),
                                    QStringLiteral("logRetentionModuleDays_%1").arg(name));
    auto* bytesSpin = makeDoubleSpin(moduleTable_, 0.0,
                                     static_cast<double>(protocol::kLogRetentionMaxBytes), 0,
                                     static_cast<double>(kBytesPerGiB), QStringLiteral(" 字节"),
                                     QStringLiteral("logRetentionModuleBytes_%1").arg(name));
    moduleDaysSpins_.append(daysSpin);
    moduleBytesSpins_.append(bytesSpin);
    moduleTable_->setCellWidget(row, 2, daysSpin);
    moduleTable_->setCellWidget(row, 3, bytesSpin);
    updateModuleRowEnabled(row);
  }
  moduleLayout->addWidget(moduleTable_);
  editorLayout->addWidget(moduleGroup);

  auto* protectionForm = new QFormLayout();
  protectionForm->setHorizontalSpacing(10);
  protectionSpin_ = makeDoubleSpin(editorGroup_, 0.0,
                                   static_cast<double>(protocol::kLogRetentionMaxBytes), 0,
                                   static_cast<double>(kBytesPerGiB), QStringLiteral(" 字节"),
                                   QStringLiteral("logRetentionProtectionMinFreeSpin"));
  protectionSpin_->setMinimumWidth(190);
  protectionForm->addRow(QStringLiteral("磁盘最低可用空间 protection_min_free_bytes："),
                         protectionSpin_);
  protectionHintLabel_ = new QLabel(editorGroup_);
  protectionHintLabel_->setObjectName(QStringLiteral("logRetentionProtectionHint"));
  protectionHintLabel_->setWordWrap(true);
  protectionHintLabel_->setStyleSheet(QStringLiteral("color:#475467;"));
  protectionForm->addRow(QString(), protectionHintLabel_);
  editorLayout->addLayout(protectionForm);

  recordingGroup_ = new QGroupBox(
      QStringLiteral("录制话题与空闲策略（可选；先核对 state.recording_topics）"), editorGroup_);
  recordingGroup_->setObjectName(QStringLiteral("logRetentionRecordingGroup"));
  auto* recordingLayout = new QVBoxLayout(recordingGroup_);
  recordingLayout->setContentsMargins(10, 8, 10, 8);
  recordingLayout->setSpacing(5);
  auto* topicColumns = new QGridLayout();
  topicColumns->setHorizontalSpacing(12);
  topicColumns->addWidget(new QLabel(QStringLiteral("全局停用 disabled_topics（每行一个绝对话题名）："),
                                     recordingGroup_),
                          0, 0);
  topicColumns->addWidget(new QLabel(QStringLiteral("空闲额外保留 idle_topics（每行一个绝对话题名）："),
                                     recordingGroup_),
                          0, 1);
  disabledTopicsEdit_ = new QPlainTextEdit(recordingGroup_);
  disabledTopicsEdit_->setObjectName(QStringLiteral("logRetentionDisabledTopicsEdit"));
  disabledTopicsEdit_->setPlaceholderText(QStringLiteral("例如 /chassis/debug_topic\n每行一个"));
  disabledTopicsEdit_->setMinimumHeight(64);
  disabledTopicsEdit_->setMaximumHeight(110);
  idleTopicsEdit_ = new QPlainTextEdit(recordingGroup_);
  idleTopicsEdit_->setObjectName(QStringLiteral("logRetentionIdleTopicsEdit"));
  idleTopicsEdit_->setPlaceholderText(QStringLiteral("例如 /mqtt/status\n每行一个"));
  idleTopicsEdit_->setMinimumHeight(64);
  idleTopicsEdit_->setMaximumHeight(110);
  topicColumns->addWidget(disabledTopicsEdit_, 1, 0);
  topicColumns->addWidget(idleTopicsEdit_, 1, 1);
  topicColumns->setColumnStretch(0, 1);
  topicColumns->setColumnStretch(1, 1);
  recordingLayout->addLayout(topicColumns);
  auto* idleRow = new QHBoxLayout();
  idleEnabledCheck_ = new QCheckBox(QStringLiteral("启用空闲录制范围（idle_enabled）"), recordingGroup_);
  idleEnabledCheck_->setObjectName(QStringLiteral("logRetentionIdleEnabledCheck"));
  idleRow->addWidget(idleEnabledCheck_);
  idleRow->addWidget(new QLabel(QStringLiteral("任务结束后继续全量录制："), recordingGroup_));
  idleGraceSpin_ = makeDoubleSpin(recordingGroup_, 0.0, 120.0, 6, 1.0, QStringLiteral(" 分钟"),
                                  QStringLiteral("logRetentionIdleGraceSpin"));
  idleGraceSpin_->setMinimumWidth(130);
  idleRow->addWidget(idleGraceSpin_);
  idleRow->addWidget(new QLabel(QStringLiteral("空闲车速阈值："), recordingGroup_));
  idleSpeedSpin_ = makeDoubleSpin(recordingGroup_, 0.0, 0.5, 6, 0.01, QStringLiteral(" m/s"),
                                  QStringLiteral("logRetentionIdleSpeedSpin"));
  idleSpeedSpin_->setMinimumWidth(130);
  idleRow->addWidget(idleSpeedSpin_);
  idleRow->addStretch(1);
  recordingLayout->addLayout(idleRow);
  recordingHintLabel_ = new QLabel(recordingGroup_);
  recordingHintLabel_->setObjectName(QStringLiteral("logRetentionRecordingHint"));
  recordingHintLabel_->setWordWrap(true);
  recordingHintLabel_->setStyleSheet(QStringLiteral("color:#475467;"));
  recordingLayout->addWidget(recordingHintLabel_);
  editorLayout->addWidget(recordingGroup_);

  cpuGroup_ = new QGroupBox(
      QStringLiteral("CPU 上限 cpu_limit_percent（可选；受 state.cpu 能力约束）"), editorGroup_);
  cpuGroup_->setObjectName(QStringLiteral("logRetentionCpuGroup"));
  auto* cpuLayout = new QVBoxLayout(cpuGroup_);
  cpuLayout->setContentsMargins(10, 8, 10, 8);
  cpuLayout->setSpacing(4);
  cpuStatusLabel_ = new QLabel(QStringLiteral("尚未读取 state.cpu。"), cpuGroup_);
  cpuStatusLabel_->setObjectName(QStringLiteral("logRetentionCpuStatusLabel"));
  cpuStatusLabel_->setWordWrap(true);
  cpuStatusLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  cpuLayout->addWidget(cpuStatusLabel_);
  auto* cpuRow = new QHBoxLayout();
  cpuChangeCheck_ = new QCheckBox(QStringLiteral("修改 CPU 上限（仅勾选时提交 cpu_limit_percent）"),
                                  cpuGroup_);
  cpuChangeCheck_->setObjectName(QStringLiteral("logRetentionCpuChangeCheck"));
  cpuRow->addWidget(cpuChangeCheck_);
  cpuPercentSpin_ = new QSpinBox(cpuGroup_);
  cpuPercentSpin_->setObjectName(QStringLiteral("logRetentionCpuPercentSpin"));
  cpuPercentSpin_->setRange(0, 100);
  cpuPercentSpin_->setSuffix(QStringLiteral(" %"));
  cpuPercentSpin_->setMinimumWidth(110);
  cpuPercentSpin_->setEnabled(false);
  cpuRow->addWidget(cpuPercentSpin_);
  cpuRow->addStretch(1);
  cpuLayout->addLayout(cpuRow);
  cpuHintLabel_ = new QLabel(
      QStringLiteral("0 表示长期关闭日志 CPU 限额；启用时传 2 至 state.cpu.maximum 的整数，"
                     "100 表示一个逻辑核。保留原上限时省略该参数；修改前确认 writable=true、busy=false，"
                     "应用后还要核对 state.cpu.actual。"),
      cpuGroup_);
  cpuHintLabel_->setObjectName(QStringLiteral("logRetentionCpuHint"));
  cpuHintLabel_->setWordWrap(true);
  cpuHintLabel_->setStyleSheet(QStringLiteral("color:#475467;"));
  cpuLayout->addWidget(cpuHintLabel_);
  editorLayout->addWidget(cpuGroup_);

  contentLayout->addWidget(editorGroup_);
  formMessageLabel_ = new QLabel(content);
  formMessageLabel_->setObjectName(QStringLiteral("logRetentionFormMessage"));
  formMessageLabel_->setWordWrap(true);
  formMessageLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  formMessageLabel_->setMinimumHeight(22);
  contentLayout->addWidget(formMessageLabel_);
  contentLayout->addStretch(1);

  auto* vehicleRow = new QHBoxLayout();
  vehicleRow->addWidget(new QLabel(QStringLiteral("车辆（来自 /api/devices）："), this));
  deviceCombo_ = new QComboBox(this);
  deviceCombo_->setObjectName(QStringLiteral("logRetentionDeviceCombo"));
  deviceCombo_->setMinimumWidth(340);
  deviceCombo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  vehicleRow->addWidget(deviceCombo_, 1);
  refreshDevicesButton_ = new QPushButton(QStringLiteral("刷新车辆"), this);
  refreshDevicesButton_->setObjectName(QStringLiteral("logRetentionRefreshDevicesButton"));
  vehicleRow->addWidget(refreshDevicesButton_);
  refreshSnapshotButton_ = new QPushButton(QStringLiteral("读取当前策略"), this);
  refreshSnapshotButton_->setObjectName(QStringLiteral("logRetentionRefreshButton"));
  vehicleRow->addWidget(refreshSnapshotButton_);
  root->addLayout(vehicleRow);

  auto* buttonsRow = new QHBoxLayout();
  auto* logServiceNote = new QLabel(
      QStringLiteral("留存配置需要管理员账号（登录响应 admin:true）。Cookie 仅保存在内存，会话有效期以内有效；"
                     "切换入口需重新登录。"),
      this);
  logServiceNote->setWordWrap(true);
  logServiceNote->setStyleSheet(QStringLiteral("color:#475467;"));
  buttonsRow->addWidget(logServiceNote, 1);
  submitButton_ = new QPushButton(QStringLiteral("提交修改"), this);
  submitButton_->setObjectName(QStringLiteral("logRetentionSubmitButton"));
  buttonsRow->addWidget(submitButton_);
  root->addLayout(buttonsRow);
}

void LogRetentionDialog::wireSignals()
{
  connect(connection_, &LogServiceConnectionWidget::loginRequested, this,
          &LogRetentionDialog::onLoginRequested);
  connect(connection_, &LogServiceConnectionWidget::logoutRequested, this,
          &LogRetentionDialog::onLogoutRequested);
  connect(deviceCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
    if (!loggedIn_ || busy())
    {
      return;
    }
    ++snapshotRequest_;
    backgroundLoading_ = false;
    hasSnapshot_ = false;
    snapshot_ = protocol::LogRetentionSnapshot();
    snapshotDeviceId_.clear();
    pollDeviceId_.clear();
    targetRevision_.clear();
    clearEditorForNoSnapshot();
    setFormMessage(QStringLiteral("正在读取所选车辆的留存策略…"), false);
    requestSnapshot(false);
  });
  connect(refreshDevicesButton_, &QPushButton::clicked, this, [this]() {
    if (loggedIn_ && !busy())
    {
      fetchDevices();
    }
  });
  connect(refreshSnapshotButton_, &QPushButton::clicked, this, [this]() {
    if (loggedIn_ && !busy())
    {
      requestSnapshot(false);
    }
  });
  connect(submitButton_, &QPushButton::clicked, this, &LogRetentionDialog::submitModification);
  connect(maxBytesSpin_, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
          [this](double) { updateMaxBytesHint(); });
  connect(moduleTable_, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* item) {
    if (populatingEditor_ || item == nullptr || item->column() != 1)
    {
      return;
    }
    updateModuleRowEnabled(item->row());
    refreshPresentation();
  });
  connect(cpuChangeCheck_, &QCheckBox::toggled, this, [this](bool) { refreshPresentation(); });
}

bool LogRetentionDialog::busy() const
{
  return loggingIn_ || devicesLoading_ || loadingSnapshot_ || submitting_ || polling_;
}

void LogRetentionDialog::setFormMessage(const QString& text, bool error)
{
  formMessageLabel_->setText(text);
  formMessageLabel_->setStyleSheet(error ? QStringLiteral("color:#b42318;")
                                         : QStringLiteral("color:#344054;"));
}

void LogRetentionDialog::updateMaxBytesHint()
{
  const qint64 value = static_cast<qint64>(std::llround(maxBytesSpin_->value()));
  if (value == 0)
  {
    maxBytesHintLabel_->setText(QStringLiteral("0：实际自动按 50 GiB（53687091200 字节）执行"));
  }
  else
  {
    maxBytesHintLabel_->setText(QStringLiteral("≈ %1 GiB（1 GiB = 1073741824 字节）")
                                    .arg(QString::number(static_cast<double>(value) / kBytesPerGiB,
                                                         'f', 2)));
  }
}

void LogRetentionDialog::updateModuleRowEnabled(int row)
{
  if (row < 0 || row >= moduleDaysSpins_.size())
  {
    return;
  }
  const QTableWidgetItem* item = moduleTable_->item(row, 1);
  const bool checked = item != nullptr && item->checkState() == Qt::Checked;
  moduleDaysSpins_.at(row)->setEnabled(checked);
  moduleBytesSpins_.at(row)->setEnabled(checked);
}

QStringList LogRetentionDialog::topicListFromEdit(const QPlainTextEdit* edit) const
{
  QStringList result;
  if (edit == nullptr)
  {
    return result;
  }
  static const QRegularExpression separators(QStringLiteral("[\\n,;]+"));
  const QStringList parts = edit->toPlainText().split(separators);
  for (const QString& part : parts)
  {
    const QString topic = part.trimmed();
    if (!topic.isEmpty())
    {
      result.append(topic);
    }
  }
  return result;
}

protocol::LogRetentionRecordingSettings LogRetentionDialog::recordingSettingsFromUi() const
{
  protocol::LogRetentionRecordingSettings settings;
  settings.supported = recordingUiAvailable_;
  settings.complete = recordingUiAvailable_;
  settings.disabledTopics = topicListFromEdit(disabledTopicsEdit_);
  settings.idleEnabled = idleEnabledCheck_->isChecked();
  settings.idleGraceMinutes = idleGraceSpin_->value();
  settings.idleSpeedThresholdMps = idleSpeedSpin_->value();
  settings.idleTopics = topicListFromEdit(idleTopicsEdit_);
  return settings;
}

void LogRetentionDialog::clearEditorForNoSnapshot()
{
  populatingEditor_ = true;
  {
    const QSignalBlocker b1(daysSpin_);
    const QSignalBlocker b2(maxBytesSpin_);
    const QSignalBlocker b3(protectionSpin_);
    const QSignalBlocker b4(idleEnabledCheck_);
    const QSignalBlocker b5(idleGraceSpin_);
    const QSignalBlocker b6(idleSpeedSpin_);
    const QSignalBlocker b7(cpuChangeCheck_);
    const QSignalBlocker b8(cpuPercentSpin_);
    const QSignalBlocker b9(moduleTable_);
    daysSpin_->setValue(0.0);
    maxBytesSpin_->setValue(0.0);
    updateMaxBytesHint();
    for (int row = 0; row < retentionModuleNames().size(); ++row)
    {
      moduleTable_->item(row, 1)->setCheckState(Qt::Unchecked);
      moduleDaysSpins_.at(row)->setValue(0.0);
      moduleBytesSpins_.at(row)->setValue(0.0);
      updateModuleRowEnabled(row);
    }
    protectionAvailable_ = false;
    protectionBaseline_ = 0;
    protectionSpin_->setValue(0.0);
    protectionSpin_->setEnabled(false);
    protectionHintLabel_->setText(
        QStringLiteral("读取到含 protection_min_free_bytes 的 state.applied 后才能修改该字段。"));
    recordingUiAvailable_ = false;
    recordingBaseline_ = protocol::LogRetentionRecordingSettings();
    disabledTopicsEdit_->clear();
    idleTopicsEdit_->clear();
    idleEnabledCheck_->setChecked(false);
    idleGraceSpin_->setValue(0.0);
    idleSpeedSpin_->setValue(0.0);
    recordingGroup_->setEnabled(false);
    recordingHintLabel_->setText(
        QStringLiteral("尚未读取 state.recording_topics；当前禁用录制话题可选字段。"));
    cpuBaseline_ = protocol::LogRetentionCpuSettings();
    cpuStatusLabel_->setText(QStringLiteral("尚未读取 state.cpu。"));
    cpuChangeCheck_->setChecked(false);
    cpuPercentSpin_->setRange(0, 0);
    cpuPercentSpin_->setValue(0);
    cpuPercentSpin_->setEnabled(false);
  }
  populatingEditor_ = false;
}

void LogRetentionDialog::populateEditor(const protocol::LogRetentionSnapshot& snapshot)
{
  populatingEditor_ = true;
  {
    const QSignalBlocker b1(daysSpin_);
    const QSignalBlocker b2(maxBytesSpin_);
    const QSignalBlocker b3(protectionSpin_);
    const QSignalBlocker b4(idleEnabledCheck_);
    const QSignalBlocker b5(idleGraceSpin_);
    const QSignalBlocker b6(idleSpeedSpin_);
    const QSignalBlocker b7(cpuChangeCheck_);
    const QSignalBlocker b8(cpuPercentSpin_);
    const QSignalBlocker b9(moduleTable_);

    const double days = snapshot.configured.valid ? snapshot.configured.days : 0.0;
    const qint64 maxBytes = snapshot.configured.valid ? snapshot.configured.maxBytes : 0;
    daysSpin_->setValue(qBound(0.0, days, 365.0));
    maxBytesSpin_->setValue(static_cast<double>(qBound<qint64>(0, maxBytes,
                                                                protocol::kLogRetentionMaxBytes)));
    updateMaxBytesHint();

    const QJsonObject moduleMap = protocol::logRetentionModuleRetention(snapshot);
    for (int row = 0; row < retentionModuleNames().size(); ++row)
    {
      const QString name = retentionModuleNames().at(row);
      bool checked = false;
      double moduleDays = daysSpin_->value();
      qint64 moduleBytes = static_cast<qint64>(std::llround(maxBytesSpin_->value()));
      const QJsonValue entryValue = moduleMap.value(name);
      if (entryValue.isObject())
      {
        const QJsonObject entry = entryValue.toObject();
        double parsedDays = 0.0;
        qint64 parsedBytes = -1;
        if (numberValue(entry.value(QStringLiteral("days")), &parsedDays) &&
            parsedDays >= 0.0 && parsedDays <= protocol::kLogRetentionMaxDays &&
            integerValue(entry.value(QStringLiteral("max_bytes")), &parsedBytes) &&
            parsedBytes >= 0 && parsedBytes <= protocol::kLogRetentionMaxBytes)
        {
          checked = true;
          moduleDays = parsedDays;
          moduleBytes = parsedBytes;
        }
      }
      moduleTable_->item(row, 1)->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
      moduleDaysSpins_.at(row)->setValue(qBound(0.0, moduleDays, 365.0));
      moduleBytesSpins_.at(row)->setValue(
          static_cast<double>(qBound<qint64>(0, moduleBytes, protocol::kLogRetentionMaxBytes)));
      updateModuleRowEnabled(row);
    }

    protectionAvailable_ = protocol::logRetentionHasProtectionField(snapshot, &protectionBaseline_);
    protectionSpin_->setValue(protectionAvailable_ ? static_cast<double>(protectionBaseline_) : 0.0);
    protectionSpin_->setEnabled(protectionAvailable_);
    protectionHintLabel_->setText(
        protectionAvailable_
            ? QStringLiteral("state.applied 已包含该字段。范围 0–53687091200 的整数，0 表示关闭。"
                             "仅当修改为不同值时提交；未修改会保留原值。")
            : QStringLiteral("state.applied 未包含 protection_min_free_bytes，当前不能提交该字段。"));

    const protocol::LogRetentionRecordingSettings recording =
        protocol::logRetentionRecordingSettings(snapshot);
    const bool recordingValuesValid =
        std::isfinite(recording.idleGraceMinutes) && recording.idleGraceMinutes >= 0.0 &&
        recording.idleGraceMinutes <= 120.0 && std::isfinite(recording.idleSpeedThresholdMps) &&
        recording.idleSpeedThresholdMps >= 0.0 && recording.idleSpeedThresholdMps <= 0.5;
    recordingUiAvailable_ = recording.supported && recording.complete && recordingValuesValid;
    if (recordingUiAvailable_)
    {
      disabledTopicsEdit_->setPlainText(recording.disabledTopics.join(QLatin1Char('\n')));
      idleTopicsEdit_->setPlainText(recording.idleTopics.join(QLatin1Char('\n')));
      idleEnabledCheck_->setChecked(recording.idleEnabled);
      idleGraceSpin_->setValue(recording.idleGraceMinutes);
      idleSpeedSpin_->setValue(recording.idleSpeedThresholdMps);
    }
    else
    {
      disabledTopicsEdit_->clear();
      idleTopicsEdit_->clear();
      idleEnabledCheck_->setChecked(false);
      idleGraceSpin_->setValue(0.0);
      idleSpeedSpin_->setValue(0.0);
    }
    if (!recording.supported)
    {
      recordingHintLabel_->setText(
          QStringLiteral("state.recording_topics 未返回或不支持，已禁用录制话题可选字段。"));
    }
    else if (!recording.complete)
    {
      recordingHintLabel_->setText(
          QStringLiteral("state.recording_topics 已声明能力，但当前状态未返回完整的录制字段，"
                         "已禁用以免覆盖未知值。"));
    }
    else if (!recordingValuesValid)
    {
      recordingHintLabel_->setText(QStringLiteral("当前录制策略数值超出可编辑范围，已禁用该组。"));
    }
    else
    {
      recordingHintLabel_->setText(
          QStringLiteral("每行一个绝对话题名（以 / 开头），每列最多 256 个不重复话题、每个最多 256 字符；"
                         "idle_topics 不得与 disabled_topics 重复。idle_ 四字段必须一起提交；"
                         "列表均为整体替换。仅在修改本组时提交全部这些字段。"));
    }
    recordingGroup_->setEnabled(recordingUiAvailable_);
    recordingBaseline_ = recordingUiAvailable_ ? recordingSettingsFromUi()
                                                : protocol::LogRetentionRecordingSettings();

    cpuBaseline_ = protocol::logRetentionCpuSettings(snapshot);
    if (!cpuBaseline_.present)
    {
      cpuStatusLabel_->setText(QStringLiteral("当前状态没有返回 state.cpu，不能修改 CPU 上限。"));
    }
    else
    {
      QString text = QStringLiteral("state.cpu：maximum=%1，writable=%2，busy=%3，actual=%4")
                         .arg(cpuBaseline_.maximum)
                         .arg(cpuBaseline_.writable ? QStringLiteral("true") : QStringLiteral("false"))
                         .arg(cpuBaseline_.busy ? QStringLiteral("true") : QStringLiteral("false"))
                         .arg(cpuBaseline_.hasActual ? QString::number(cpuBaseline_.actual)
                                                     : QStringLiteral("未返回"));
      if (!cpuBaseline_.writable)
      {
        text += QStringLiteral("。当前不可写，已禁用修改。");
      }
      else if (cpuBaseline_.busy)
      {
        text += QStringLiteral("。CPU 设置正忙，已禁用修改。");
      }
      else if (cpuBaseline_.maximum < 2)
      {
        text += QStringLiteral("。maximum 小于 2，只能保持/设为 0 关闭。");
      }
      cpuStatusLabel_->setText(text);
    }
    const int maximum = cpuBaseline_.maximum > 2147483647
                            ? 2147483647
                            : static_cast<int>(qMax<qint64>(0, cpuBaseline_.maximum));
    cpuChangeCheck_->setChecked(false);
    cpuPercentSpin_->setRange(0, maximum);
    const int currentCpu = cpuBaseline_.hasActual
                               ? static_cast<int>(qBound<qint64>(0, cpuBaseline_.actual, maximum))
                               : 0;
    cpuPercentSpin_->setValue(currentCpu);
    cpuChangeCheck_->setEnabled(cpuBaseline_.canModify);
    cpuPercentSpin_->setEnabled(false);
  }
  populatingEditor_ = false;
  refreshPresentation();
}

void LogRetentionDialog::loadSnapshotIntoEditor(const protocol::LogRetentionSnapshot& snapshot)
{
  snapshot_ = snapshot;
  hasSnapshot_ = true;
  populateEditor(snapshot_);
  refreshPresentation();
}

void LogRetentionDialog::updateStateSummary()
{
  if (!hasSnapshot_)
  {
    stateSummaryLabel_->setText(
        QStringLiteral("尚未读取当前策略。请先以管理员账号登录，再选择车辆并读取 "
                       "GET /api/admin/retention?device=…。"));
    return;
  }
  const qint64 nowSec = QDateTime::currentSecsSinceEpoch();
  const protocol::LogRetentionSnapshot& s = snapshot_;
  QStringList lines;
  lines << QStringLiteral("车辆：%1    available=%2").arg(snapshotDeviceId_,
                                                         s.available ? QStringLiteral("true")
                                                                     : QStringLiteral("false"));
  lines << QStringLiteral("configured：days=%1，max_bytes=%2，revision=%3")
               .arg(s.configured.valid ? numberText(s.configured.days) : QStringLiteral("—"))
               .arg(s.configured.valid ? QString::number(s.configured.maxBytes) : QStringLiteral("—"))
               .arg(s.configured.valid ? revisionText(s.configured.revision) : QStringLiteral("—"));
  lines << QStringLiteral("applied：   days=%1，max_bytes=%2，revision=%3")
               .arg(s.applied.valid ? numberText(s.applied.days) : QStringLiteral("—"))
               .arg(s.applied.valid ? QString::number(s.applied.maxBytes) : QStringLiteral("—"))
               .arg(s.applied.valid ? revisionText(s.applied.revision) : QStringLiteral("—"));
  lines << QStringLiteral("configured 与 applied：%1")
               .arg(s.configured.valid && s.applied.valid && s.configured.raw == s.applied.raw
                        ? QStringLiteral("相同")
                        : QStringLiteral("不一致"));
  QString report = QStringLiteral("最近上报：%1").arg(s.hasReportTime
                                                         ? localTimeText(s.reportTime)
                                                         : QStringLiteral("未返回"));
  if (s.hasReportTime)
  {
    report += QStringLiteral("（距今 %1 秒").arg(nowSec - s.reportTime);
    if (connection_->entry() == protocol::LogServiceEntry::Central)
    {
      report += QStringLiteral("；中央入口提交要求不足 30 秒");
    }
    report += QStringLiteral("）");
  }
  lines << report;
  if (s.pendingPresent)
  {
    QString pending = QStringLiteral("pending：base=%1，policy.revision=%2，expires=%3，result=%4")
                          .arg(s.pendingBase.isEmpty() ? QStringLiteral("（空串）") : s.pendingBase,
                               s.pendingPolicyRevision.isEmpty()
                                   ? QStringLiteral("—")
                                   : s.pendingPolicyRevision)
                          .arg(s.hasPendingExpires ? localTimeText(s.pendingExpires)
                                                   : QStringLiteral("—"),
                               s.pendingResult.isEmpty() ? QStringLiteral("—") : s.pendingResult);
    if (!s.pendingError.isEmpty())
    {
      pending += QStringLiteral("，error=%1").arg(s.pendingError);
    }
    lines << pending;
  }
  else
  {
    lines << QStringLiteral("pending：null");
  }
  const protocol::LogRetentionCpuSettings cpu = protocol::logRetentionCpuSettings(s);
  lines << (cpu.present
                ? QStringLiteral("state.cpu：maximum=%1，writable=%2，busy=%3，actual=%4")
                      .arg(cpu.maximum)
                      .arg(cpu.writable ? QStringLiteral("true") : QStringLiteral("false"))
                      .arg(cpu.busy ? QStringLiteral("true") : QStringLiteral("false"))
                      .arg(cpu.hasActual ? QString::number(cpu.actual) : QStringLiteral("未返回"))
                : QStringLiteral("state.cpu：未返回"));
  const protocol::LogRetentionRecordingSettings rec = protocol::logRetentionRecordingSettings(s);
  lines << QStringLiteral("state.recording_topics：%1%2")
               .arg(rec.supported ? QStringLiteral("已声明能力") : QStringLiteral("未返回/不支持"),
                    rec.complete ? (rec.idleEnabled ? QStringLiteral("，空闲范围已启用")
                                                   : QStringLiteral("，空闲范围未启用"))
                                 : QString());
  if (protocol::logRetentionHasProtectionField(s))
  {
    lines << QStringLiteral("state.applied 含 protection_min_free_bytes：是");
  }
  else
  {
    lines << QStringLiteral("state.applied 含 protection_min_free_bytes：否");
  }
  stateSummaryLabel_->setText(lines.join(QLatin1Char('\n')));
}

void LogRetentionDialog::refreshPresentation()
{
  const bool isBusy = busy();
  connection_->setLocked(isBusy);
  const bool logged = loggedIn_;
  deviceCombo_->setEnabled(logged && !isBusy);
  refreshDevicesButton_->setEnabled(logged && !isBusy);
  refreshSnapshotButton_->setEnabled(logged && !isBusy && deviceCombo_->count() > 0);
  updateStateSummary();

  if (!hasSnapshot_)
  {
    readinessLabel_->setText(
        logged ? QStringLiteral("尚未读取当前策略，读取成功并通过前置条件校验后才能提交。")
               : QStringLiteral("未登录。留存配置要求管理员权限：登录响应 admin 必须为 true。"));
    readinessLabel_->setStyleSheet(QStringLiteral("color:#475467;"));
    submitButton_->setEnabled(false);
    editorGroup_->setEnabled(false);
    return;
  }

  const qint64 nowSec = QDateTime::currentSecsSinceEpoch();
  const protocol::LogRetentionReadiness readiness =
      protocol::evaluateLogRetentionReadiness(snapshot_, connection_->entry(), nowSec);
  if (submitting_)
  {
    readinessLabel_->setText(QStringLiteral("正在提交修改（POST /api/admin/retention）…"));
    readinessLabel_->setStyleSheet(QStringLiteral("color:#475467;"));
  }
  else if (polling_)
  {
    QString blocked;
    const bool confirmed = protocol::logRetentionIsConfirmed(
        snapshot_, targetRevision_, pollCpuWasChanged_, pollCpuTarget_, &blocked);
    if (confirmed)
    {
      readinessLabel_->setText(QStringLiteral("本次目标版本已满足确认条件，正在结束轮询。"));
    }
    else
    {
      readinessLabel_->setText(
          QStringLiteral("已提交，正在轮询确认（每约 2 秒 GET 一次）。\n本次目标 revision：%1\n%2")
              .arg(targetRevision_, blocked));
    }
    readinessLabel_->setStyleSheet(QStringLiteral("color:#b54708;"));
  }
  else if (readiness.ready)
  {
    QString text = QStringLiteral("提交前置条件已满足：available=true、state 存在、pending=null、"
                                  "configured 与 applied 一致");
    text += connection_->entry() == protocol::LogServiceEntry::Central
                ? QStringLiteral("，且最近一次状态上报距今不足 30 秒。")
                : QStringLiteral("。车端入口不要求 30 秒新鲜度。");
    readinessLabel_->setText(text);
    readinessLabel_->setStyleSheet(QStringLiteral("color:#067647;"));
  }
  else
  {
    readinessLabel_->setText(QStringLiteral("暂不能提交，需同时满足以下条件：\n• %1")
                                 .arg(readiness.reasons.join(QStringLiteral("\n• "))));
    readinessLabel_->setStyleSheet(QStringLiteral("color:#b54708;"));
  }

  submitButton_->setEnabled(logged && !isBusy && readiness.ready);
  editorGroup_->setEnabled(logged && hasSnapshot_ && !isBusy);
  protectionSpin_->setEnabled(protectionAvailable_);
  recordingGroup_->setEnabled(recordingUiAvailable_);
  cpuChangeCheck_->setEnabled(cpuBaseline_.canModify);
  cpuPercentSpin_->setEnabled(cpuBaseline_.canModify && cpuChangeCheck_->isChecked());
  for (int row = 0; row < moduleDaysSpins_.size(); ++row)
  {
    updateModuleRowEnabled(row);
  }
}

void LogRetentionDialog::onLoginRequested(protocol::LogServiceEntry entry, const QUrl& baseUrl,
                                          const QString& username, const QString& password)
{
  if (loggingIn_ || busy())
  {
    return;
  }
  ++epoch_;
  const quint64 requestEpoch = epoch_;
  loggingIn_ = true;
  ++devicesRequest_;
  ++snapshotRequest_;
  ++pollToken_;
  ++pollSequence_;
  devicesLoading_ = false;
  loadingSnapshot_ = false;
  backgroundLoading_ = false;
  submitting_ = false;
  polling_ = false;
  pollInFlight_ = false;
  devices_.clear();
  hasSnapshot_ = false;
  snapshot_ = protocol::LogRetentionSnapshot();
  snapshotDeviceId_.clear();
  targetRevision_.clear();
  pollDeviceId_.clear();
  {
    const QSignalBlocker blocker(deviceCombo_);
    deviceCombo_->clear();
  }
  clearEditorForNoSnapshot();
  client_->setBaseUrl(baseUrl);
  client_->clearSession();
  connection_->setLoginPending(true);
  setFormMessage(QStringLiteral("正在以 %1 入口登录（留存配置需要管理员权限）…")
                     .arg(protocol::logServiceEntryName(entry)),
                 false);
  refreshPresentation();
  client_->login(username, password, [this, requestEpoch](
                                         const protocol::LogServiceClient::Response& response) {
    if (requestEpoch != epoch_)
    {
      return;
    }
    onLoginFinished(requestEpoch, response);
  });
}

void LogRetentionDialog::onLoginFinished(quint64 requestEpoch,
                                         const protocol::LogServiceClient::Response& response)
{
  if (requestEpoch != epoch_)
  {
    return;
  }
  loggingIn_ = false;
  connection_->setLoginPending(false);
  if (!response.ok)
  {
    connection_->setLoggedIn(false);
    connection_->setStatus(response.error, true);
    setFormMessage(QStringLiteral("登录失败：%1").arg(response.error), true);
    refreshPresentation();
    return;
  }
  protocol::LogLoginInfo info;
  QString parseError;
  if (!protocol::parseLogLoginResponse(response.document, &info, &parseError))
  {
    ++epoch_;
    client_->clearSession();
    connection_->setLoggedIn(false);
    connection_->setStatus(QStringLiteral("登录响应格式异常：%1").arg(parseError), true);
    setFormMessage(QStringLiteral("登录响应格式异常：%1").arg(parseError), true);
    refreshPresentation();
    return;
  }
  if (!info.admin)
  {
    ++epoch_;
    client_->clearSession();
    connection_->setLoggedIn(true, info.name, info.admin);
    connection_->setLoggedIn(false);
    connection_->setStatus(
        QStringLiteral("权限不足：登录响应的 admin 不是 true。留存配置要求管理员账号。"), true);
    setFormMessage(QStringLiteral("已拒绝登录结果：%1 不是管理员（admin:false），不能读取或修改留存策略。")
                       .arg(info.name.isEmpty() ? QStringLiteral("该账号") : info.name),
                   true);
    refreshPresentation();
    return;
  }
  loggedIn_ = true;
  connection_->setLoggedIn(true, info.name, true);
  fetchDevices();
}

void LogRetentionDialog::onLogoutRequested()
{
  if (busy())
  {
    return;
  }
  ++epoch_;
  ++devicesRequest_;
  ++snapshotRequest_;
  ++pollToken_;
  ++pollSequence_;
  pollTimer_->stop();
  client_->clearSession();
  loggedIn_ = false;
  devicesLoading_ = false;
  loadingSnapshot_ = false;
  backgroundLoading_ = false;
  submitting_ = false;
  polling_ = false;
  pollInFlight_ = false;
  devices_.clear();
  hasSnapshot_ = false;
  snapshot_ = protocol::LogRetentionSnapshot();
  snapshotDeviceId_.clear();
  targetRevision_.clear();
  pollDeviceId_.clear();
  {
    const QSignalBlocker blocker(deviceCombo_);
    deviceCombo_->clear();
  }
  connection_->setLoginPending(false);
  connection_->setLoggedIn(false);
  connection_->setStatus(QStringLiteral("未登录"), false);
  clearEditorForNoSnapshot();
  setFormMessage(QStringLiteral("已退出登录，Cookie 已清除。重新登录后才能读取或提交留存策略。"), false);
  refreshPresentation();
}

void LogRetentionDialog::invalidateSession(const QString& reason)
{
  const QString cleaned =
      reason.trimmed().isEmpty() ? QStringLiteral("登录会话已失效") : reason.trimmed();
  ++epoch_;
  ++devicesRequest_;
  ++snapshotRequest_;
  ++pollToken_;
  ++pollSequence_;
  pollTimer_->stop();
  client_->clearSession();
  loggedIn_ = false;
  loggingIn_ = false;
  devicesLoading_ = false;
  loadingSnapshot_ = false;
  backgroundLoading_ = false;
  submitting_ = false;
  polling_ = false;
  pollInFlight_ = false;
  devices_.clear();
  hasSnapshot_ = false;
  snapshot_ = protocol::LogRetentionSnapshot();
  snapshotDeviceId_.clear();
  targetRevision_.clear();
  pollDeviceId_.clear();
  {
    const QSignalBlocker blocker(deviceCombo_);
    deviceCombo_->clear();
  }
  connection_->setLoginPending(false);
  connection_->setLoggedIn(false);
  connection_->setStatus(QStringLiteral("%1。请重新登录。").arg(cleaned), true);
  clearEditorForNoSnapshot();
  setFormMessage(QStringLiteral("当前会话已结束：%1。未完成的确认轮询已停止，请重新登录并读取最新策略。")
                     .arg(cleaned),
                 true);
  refreshPresentation();
}

void LogRetentionDialog::fetchDevices()
{
  if (!loggedIn_)
  {
    return;
  }
  ++snapshotRequest_;  // 忽略可能还在路上的后台策略刷新
  backgroundLoading_ = false;
  const quint64 request = ++devicesRequest_;
  const quint64 requestEpoch = epoch_;
  devicesLoading_ = true;
  setFormMessage(QStringLiteral("正在获取可访问车辆（GET /api/devices）…"), false);
  refreshPresentation();
  client_->fetchDevices([this, requestEpoch, request](
                            const protocol::LogServiceClient::Response& response) {
    if (requestEpoch != epoch_ || request != devicesRequest_)
    {
      return;
    }
    onDevicesFinished(requestEpoch, request, response);
  });
}

void LogRetentionDialog::onDevicesFinished(quint64 requestEpoch, quint64 request,
                                           const protocol::LogServiceClient::Response& response)
{
  if (requestEpoch != epoch_ || request != devicesRequest_)
  {
    return;
  }
  devicesLoading_ = false;
  if (!response.ok)
  {
    if (response.httpStatus == 401)
    {
      invalidateSession(response.error);
      return;
    }
    setFormMessage(QStringLiteral("读取车辆列表失败：%1").arg(response.error), true);
    refreshPresentation();
    return;
  }
  QVector<protocol::LogDevice> parsed;
  QString parseError;
  if (!protocol::parseLogDevicesResponse(response.document, &parsed, &parseError))
  {
    setFormMessage(QStringLiteral("车辆列表响应格式异常：%1").arg(parseError), true);
    refreshPresentation();
    return;
  }
  devices_ = parsed;
  populateDevices(devices_);
  hasSnapshot_ = false;
  snapshot_ = protocol::LogRetentionSnapshot();
  snapshotDeviceId_.clear();
  clearEditorForNoSnapshot();
  if (devices_.isEmpty())
  {
    setFormMessage(QStringLiteral("该账号没有可访问的车辆（/api/devices 返回空数组）。"), true);
    refreshPresentation();
    return;
  }
  setFormMessage(QStringLiteral("已获取 %1 辆可访问车辆，正在读取所选车辆的留存策略…")
                     .arg(devices_.size()),
                 false);
  requestSnapshot(false);
}

void LogRetentionDialog::populateDevices(const QVector<protocol::LogDevice>& devices)
{
  const QString previous = deviceCombo_->currentData().toString();
  const QSignalBlocker blocker(deviceCombo_);
  deviceCombo_->clear();
  for (const protocol::LogDevice& device : devices)
  {
    const QString label = device.name == device.id
                              ? device.id
                              : QStringLiteral("%1  [%2]").arg(device.name, device.id);
    deviceCombo_->addItem(label, device.id);
    deviceCombo_->setItemData(deviceCombo_->count() - 1,
                              QStringLiteral("GET /api/devices 返回的 id = %1").arg(device.id),
                              Qt::ToolTipRole);
  }
  const int previousIndex = deviceCombo_->findData(previous);
  if (previousIndex >= 0)
  {
    deviceCombo_->setCurrentIndex(previousIndex);
  }
  else if (deviceCombo_->count() > 0)
  {
    deviceCombo_->setCurrentIndex(0);
  }
}

void LogRetentionDialog::requestSnapshot(bool background)
{
  if (!loggedIn_)
  {
    return;
  }
  QString device;
  if (background)
  {
    if (busy() || backgroundLoading_ || !hasSnapshot_)
    {
      return;
    }
    device = snapshotDeviceId_;
  }
  else
  {
    if (busy())
    {
      return;
    }
    device = deviceCombo_->currentData().toString();
  }
  if (device.isEmpty())
  {
    return;
  }
  const quint64 request = ++snapshotRequest_;
  const quint64 requestEpoch = epoch_;
  if (background)
  {
    backgroundLoading_ = true;
  }
  else
  {
    backgroundLoading_ = false;
    loadingSnapshot_ = true;
    setFormMessage(QStringLiteral("正在读取当前留存策略（GET /api/admin/retention?device=…）…"), false);
  }
  refreshPresentation();
  client_->fetchRetention(device, [this, requestEpoch, request, device, background](
                                       const protocol::LogServiceClient::Response& response) {
    if (requestEpoch != epoch_ || request != snapshotRequest_)
    {
      return;
    }
    onSnapshotFinished(requestEpoch, request, device, background, response);
  });
}

void LogRetentionDialog::onSnapshotFinished(quint64 requestEpoch, quint64 request,
                                            const QString& deviceId, bool background,
                                            const protocol::LogServiceClient::Response& response)
{
  if (requestEpoch != epoch_ || request != snapshotRequest_)
  {
    return;
  }
  if (background)
  {
    backgroundLoading_ = false;
  }
  else
  {
    loadingSnapshot_ = false;
  }
  if (!response.ok)
  {
    if (response.httpStatus == 401)
    {
      invalidateSession(response.error);
      return;
    }
    if (!background)
    {
      setFormMessage(QStringLiteral("读取当前策略失败：%1").arg(response.error), true);
    }
    else if (response.httpStatus == 403 || response.httpStatus == 404)
    {
      setFormMessage(QStringLiteral("后台刷新留存状态失败：%1").arg(response.error), true);
    }
    refreshPresentation();
    return;
  }
  protocol::LogRetentionSnapshot parsed;
  QString parseError;
  if (!protocol::parseLogRetentionResponse(response.document, &parsed, &parseError))
  {
    if (!background)
    {
      setFormMessage(QStringLiteral("留存状态响应格式异常：%1").arg(parseError), true);
    }
    refreshPresentation();
    return;
  }
  if (background)
  {
    const bool policyChanged =
        !hasSnapshot_ || deviceId != snapshotDeviceId_ ||
        parsed.configured.raw != snapshot_.configured.raw;
    snapshot_ = parsed;
    if (policyChanged)
    {
      populateEditor(snapshot_);
      setFormMessage(QStringLiteral("后台刷新发现当前策略已变化，已重新载入最新值。"
                                    "请核对后重新编辑需要修改的字段并提交。"),
                     true);
    }
    refreshPresentation();
    return;
  }
  snapshotDeviceId_ = deviceId;
  hasSnapshot_ = true;
  snapshot_ = parsed;
  populateEditor(snapshot_);
  setFormMessage(QStringLiteral("已读取当前策略，并已按最新状态校验可提交条件。"), false);
  refreshPresentation();
}

void LogRetentionDialog::submitModification()
{
  if (!loggedIn_ || !hasSnapshot_ || busy())
  {
    return;
  }
  const protocol::LogServiceEntry entry = connection_->entry();
  const qint64 nowSec = QDateTime::currentSecsSinceEpoch();
  const protocol::LogRetentionReadiness readiness =
      protocol::evaluateLogRetentionReadiness(snapshot_, entry, nowSec);
  if (!readiness.ready)
  {
    setFormMessage(QStringLiteral("无法提交：\n• %1")
                       .arg(readiness.reasons.join(QStringLiteral("\n• "))),
                   true);
    refreshPresentation();
    return;
  }

  protocol::LogRetentionUpdatePlan plan;
  plan.deviceId = snapshotDeviceId_;
  plan.revision = snapshot_.configured.revision;
  plan.days = daysSpin_->value();
  plan.maxBytes = static_cast<qint64>(std::llround(maxBytesSpin_->value()));

  const bool baselineHadModule =
      snapshot_.configured.raw.value(QStringLiteral("module_retention")).isObject();
  QJsonObject moduleMap = protocol::logRetentionModuleRetention(snapshot_);
  bool anyModuleChecked = false;
  for (int row = 0; row < retentionModuleNames().size(); ++row)
  {
    const QString name = retentionModuleNames().at(row);
    const QTableWidgetItem* checkItem = moduleTable_->item(row, 1);
    if (checkItem != nullptr && checkItem->checkState() == Qt::Checked)
    {
      anyModuleChecked = true;
      QJsonObject module;
      module.insert(QStringLiteral("days"), moduleDaysSpins_.at(row)->value());
      module.insert(QStringLiteral("max_bytes"),
                    static_cast<double>(
                        static_cast<qint64>(std::llround(moduleBytesSpins_.at(row)->value()))));
      moduleMap.insert(name, module);
    }
    else
    {
      moduleMap.remove(name);
    }
  }
  plan.includeModuleRetention = baselineHadModule || anyModuleChecked;
  plan.moduleRetention = moduleMap;

  if (protectionAvailable_)
  {
    const qint64 current =
        static_cast<qint64>(std::llround(protectionSpin_->value()));
    if (current != protectionBaseline_)
    {
      plan.includeProtectionMinFreeBytes = true;
      plan.protectionMinFreeBytes = current;
    }
  }

  if (recordingUiAvailable_)
  {
    const protocol::LogRetentionRecordingSettings current = recordingSettingsFromUi();
    const bool changed =
        current.disabledTopics != recordingBaseline_.disabledTopics ||
        current.idleEnabled != recordingBaseline_.idleEnabled ||
        std::fabs(current.idleGraceMinutes - recordingBaseline_.idleGraceMinutes) > 1e-9 ||
        std::fabs(current.idleSpeedThresholdMps - recordingBaseline_.idleSpeedThresholdMps) >
            1e-9 ||
        current.idleTopics != recordingBaseline_.idleTopics;
    if (changed)
    {
      plan.includeRecordingTopics = true;
      plan.disabledTopics = current.disabledTopics;
      plan.idleEnabled = current.idleEnabled;
      plan.idleGraceMinutes = current.idleGraceMinutes;
      plan.idleSpeedThresholdMps = current.idleSpeedThresholdMps;
      plan.idleTopics = current.idleTopics;
    }
  }

  if (cpuChangeCheck_->isChecked())
  {
    plan.includeCpuLimit = true;
    plan.cpuLimitPercent = cpuPercentSpin_->value();
  }

  QStringList errors;
  QJsonObject payload;
  if (!protocol::validateLogRetentionUpdatePlan(plan, snapshot_, entry, nowSec, &errors,
                                                &payload))
  {
    setFormMessage(QStringLiteral("无法提交：\n• %1")
                       .arg(errors.join(QStringLiteral("\n• "))),
                   true);
    refreshPresentation();
    return;
  }

  // 提交开始后丢弃任何在途的后台 GET，避免它回写把刚编辑的值冲掉。
  ++snapshotRequest_;
  backgroundLoading_ = false;
  loadingSnapshot_ = false;
  submitting_ = true;
  const bool cpuWasChanged = plan.includeCpuLimit;
  const qint64 cpuTarget = plan.cpuLimitPercent;
  setFormMessage(QStringLiteral("正在提交修改（POST /api/admin/retention）…"), false);
  refreshPresentation();
  const quint64 requestEpoch = epoch_;
  client_->updateRetention(payload, [this, requestEpoch, cpuWasChanged, cpuTarget](
                                        const protocol::LogServiceClient::Response& response) {
    if (requestEpoch != epoch_)
    {
      return;
    }
    onUpdateFinished(response, cpuWasChanged, cpuTarget);
  });
}

void LogRetentionDialog::onUpdateFinished(const protocol::LogServiceClient::Response& response,
                                          bool cpuWasChanged, qint64 cpuTarget)
{
  if (!submitting_)
  {
    return;
  }
  submitting_ = false;
  if (!response.ok)
  {
    if (response.httpStatus == 401)
    {
      invalidateSession(response.error);
      return;
    }
    if (response.httpStatus == 409)
    {
      setFormMessage(QStringLiteral("提交失败：版本冲突、指令尚未完成或采集器未就绪（HTTP 409）：%1\n"
                                    "将重新读取最新策略。")
                         .arg(response.error),
                     true);
      refreshPresentation();
      requestSnapshot(false);
      return;
    }
    setFormMessage(QStringLiteral("提交失败：%1").arg(response.error), true);
    refreshPresentation();
    return;
  }
  QString target;
  QString parseError;
  if (!protocol::parseLogRetentionUpdateResponse(response.document, connection_->entry(),
                                                 &target, &parseError))
  {
    setFormMessage(QStringLiteral("提交响应格式异常：%1\n本次修改未确认生效，正在重新读取当前策略。")
                       .arg(parseError),
                   true);
    refreshPresentation();
    requestSnapshot(false);
    return;
  }
  polling_ = true;
  pollInFlight_ = false;
  ++pollToken_;
  pollSequence_ = 0;
  targetRevision_ = target;
  pollDeviceId_ = snapshotDeviceId_;
  pollCpuWasChanged_ = cpuWasChanged;
  pollCpuTarget_ = cpuTarget;
  setFormMessage(QStringLiteral("服务器已接收/已排队（HTTP 200）。本次目标 revision=%1。\n"
                                "POST 成功不等于已生效：正每约 2 秒 GET 查询，直到 pending 清空且 "
                                "configured.revision 与 applied.revision 都等于本次目标版本%2。")
                     .arg(target, cpuWasChanged ? QStringLiteral("，并核对 state.cpu.actual")
                                                : QString()),
                 false);
  refreshPresentation();
  pollTimer_->start(kRetentionPollMs);
}

void LogRetentionDialog::pollRetention()
{
  if (!polling_ || pollInFlight_ || !loggedIn_ || pollDeviceId_.isEmpty())
  {
    return;
  }
  pollInFlight_ = true;
  const quint64 sequence = ++pollSequence_;
  const quint64 requestEpoch = epoch_;
  const quint64 token = pollToken_;
  client_->fetchRetention(pollDeviceId_, [this, requestEpoch, sequence, token](
                                               const protocol::LogServiceClient::Response& response) {
    if (requestEpoch != epoch_ || !polling_ || token != pollToken_ || sequence != pollSequence_)
    {
      return;
    }
    pollInFlight_ = false;
    onPollFinished(response);
  });
}

void LogRetentionDialog::onPollFinished(const protocol::LogServiceClient::Response& response)
{
  if (!polling_)
  {
    return;
  }
  if (!response.ok)
  {
    if (response.httpStatus == 401)
    {
      invalidateSession(response.error);
      return;
    }
    const bool retryable = response.networkError || response.timedOut ||
                           response.httpStatus == 429 || response.httpStatus >= 500;
    if (retryable)
    {
      setFormMessage(QStringLiteral("查询确认状态暂时失败，稍后自动重试：%1").arg(response.error),
                     true);
      refreshPresentation();
      pollTimer_->start(kRetentionPollMs);
      return;
    }
    const QString message = QStringLiteral("等待确认失败：%1").arg(response.error);
    endPolling();
    setFormMessage(message, true);
    refreshPresentation();
    requestSnapshot(false);
    return;
  }
  protocol::LogRetentionSnapshot next;
  QString parseError;
  if (!protocol::parseLogRetentionResponse(response.document, &next, &parseError))
  {
    const QString message = QStringLiteral("轮询响应格式异常：%1").arg(parseError);
    endPolling();
    setFormMessage(message, true);
    refreshPresentation();
    requestSnapshot(false);
    return;
  }
  const QString target = targetRevision_;
  const bool cpuWasChanged = pollCpuWasChanged_;
  const qint64 cpuTarget = pollCpuTarget_;
  snapshot_ = next;
  hasSnapshot_ = true;
  const QString pendingResult = protocol::logRetentionPendingResult(next);
  if (!pendingResult.isEmpty() && pendingResult != QStringLiteral("saved"))
  {
    endPolling();
    populateEditor(snapshot_);
    QString message;
    if (pendingResult == QStringLiteral("conflict"))
    {
      message = QStringLiteral("车端返回 result=conflict：配置已被修改，本次指令未生效。"
                               "已载入最新策略，请按最新状态合并后重新提交。");
    }
    else if (pendingResult == QStringLiteral("expired"))
    {
      message = QStringLiteral("车端返回 result=expired：指令已到期（有效期 120 秒），本次未确认生效。"
                               "已载入最新策略，请核对车辆连接后重新提交。");
    }
    else if (pendingResult == QStringLiteral("cpu_rejected"))
    {
      message = QStringLiteral("车端返回 result=cpu_rejected：拒绝了 CPU 上限设置。"
                               "请检查 state.cpu 的限制、权限和占用状态；已载入最新策略。");
    }
    else
    {
      message = QStringLiteral("车端返回 result=%1，本次修改未确认生效。已载入最新策略。")
                    .arg(pendingResult);
    }
    setFormMessage(message, true);
    refreshPresentation();
    return;
  }

  QString blocked;
  const bool confirmed = protocol::logRetentionIsConfirmed(
      next, target, cpuWasChanged, cpuTarget, &blocked);
  if (confirmed)
  {
    const QString confirmedDeviceId = pollDeviceId_;
    endPolling();
    snapshotDeviceId_ = confirmedDeviceId;
    populateEditor(snapshot_);
    setFormMessage(QStringLiteral("修改已生效：pending 已清空，state.configured.revision 与 "
                                  "state.applied.revision 都等于本次目标版本 %1%2。")
                       .arg(target, cpuWasChanged ? QStringLiteral("，state.cpu.actual 已与目标核对一致")
                                                  : QString()),
                   false);
    refreshPresentation();
    return;
  }

  const bool versionsMet = next.configured.valid && next.applied.valid &&
                           next.configured.revision == target &&
                           next.applied.revision == target;
  if (!next.pendingPresent)
  {
    if (versionsMet)
    {
      // 版本已经一致但仍未确认，通常只剩 CPU actual 尚未更新，继续轮询。
      refreshPresentation();
      pollTimer_->start(kRetentionPollMs);
      return;
    }
    endPolling();
    const QString configuredRevision =
        next.configured.valid ? next.configured.revision : QStringLiteral("—");
    const QString appliedRevision =
        next.applied.valid ? next.applied.revision : QStringLiteral("—");
    populateEditor(snapshot_);
    setFormMessage(QStringLiteral("本次修改未确认生效：pending 已清空，但 configured.revision=%1、"
                                  "applied.revision=%2，与本次目标版本 %3 不一致。"
                                  "不能用其他人的新版本当作本次提交的结果；已载入最新策略，请核对后重新提交。")
                       .arg(configuredRevision, appliedRevision, target),
                   true);
    refreshPresentation();
    return;
  }

  // pending 仍存在：若它已经属于另一个 revision，说明本次指令被其他修改取代/覆盖。
  if (!next.pendingPolicyRevision.isEmpty() && next.pendingPolicyRevision != target)
  {
    endPolling();
    populateEditor(snapshot_);
    setFormMessage(QStringLiteral("本次修改未确认成功：pending.policy.revision=%1 已不是本次目标版本 %2，"
                                  "说明待处理指令已被其他修改取代。已载入最新策略，请核对后重新提交。")
                       .arg(next.pendingPolicyRevision, target),
                   true);
    refreshPresentation();
    return;
  }

  // 仍在等待：更新只读摘要与说明，继续轮询。
  setFormMessage(QStringLiteral("服务器已接收/已排队。等待生效中（目标 revision=%1）：%2")
                     .arg(target, blocked),
                 false);
  refreshPresentation();
  pollTimer_->start(kRetentionPollMs);
}

void LogRetentionDialog::endPolling()
{
  polling_ = false;
  pollInFlight_ = false;
  pollTimer_->stop();
  ++pollToken_;
  ++pollSequence_;
  targetRevision_.clear();
  pollDeviceId_.clear();
  pollCpuWasChanged_ = false;
  pollCpuTarget_ = 0;
}

}  // namespace ui
}  // namespace ant_ui

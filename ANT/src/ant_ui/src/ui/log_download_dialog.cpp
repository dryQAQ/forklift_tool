#include "ant_ui/ui/log_download_dialog.h"

#include "ant_ui/ui/log_service_connection_widget.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTimer>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>
#include <QVariant>

#include <algorithm>
#include <cmath>

namespace ant_ui
{
namespace ui
{
namespace
{

constexpr int kStatusPollMs = 1500;
constexpr int kFileIdleTimeoutMs = 90000;
constexpr int kMaxFileAttempts = 6;

QString formatBytes(qint64 bytes)
{
  if (bytes < 0)
  {
    return QStringLiteral("未提供大小");
  }
  static const char* const units[] = {"B", "KiB", "MiB", "GiB", "TiB"};
  double value = static_cast<double>(bytes);
  int unit = 0;
  while (value >= 1024.0 && unit < 4)
  {
    value /= 1024.0;
    ++unit;
  }
  if (unit == 0)
  {
    return QStringLiteral("%1 B").arg(bytes);
  }
  const int decimals = value >= 100.0 ? 0 : (value >= 10.0 ? 1 : 2);
  return QStringLiteral("%1 %2")
      .arg(QString::number(value, 'f', decimals))
      .arg(QString::fromLatin1(units[unit]));
}

QString formatDuration(qint64 seconds)
{
  if (seconds < 0)
  {
    return QStringLiteral("—");
  }
  if (seconds < 60)
  {
    return QStringLiteral("%1 秒").arg(seconds);
  }
  if (seconds < 3600)
  {
    return QStringLiteral("%1 分 %2 秒").arg(seconds / 60).arg(seconds % 60);
  }
  return QStringLiteral("%1 小时 %2 分").arg(seconds / 3600).arg((seconds % 3600) / 60);
}

QString formatLocalTimeRange(qint64 startSeconds, qint64 endSeconds)
{
  const QDateTime start =
      QDateTime::fromSecsSinceEpoch(startSeconds, Qt::UTC).toLocalTime();
  const QDateTime end = QDateTime::fromSecsSinceEpoch(endSeconds, Qt::UTC).toLocalTime();
  if (start.date() == end.date())
  {
    return start.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")) + QStringLiteral(" → ") +
           end.toString(QStringLiteral("HH:mm:ss"));
  }
  return start.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")) + QStringLiteral(" → ") +
         end.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
}

QString setGrayStyle(QLabel* label)
{
  label->setStyleSheet(QStringLiteral("color:#475467;"));
  return QString();
}

}  // namespace

LogDownloadDialog::LogDownloadDialog(QWidget* parent) : QWidget(parent)
{
  setObjectName(QStringLiteral("logDownloadDialog"));
  setWindowTitle(QStringLiteral("行车日志下载"));
  setMinimumSize(960, 740);
  resize(1140, 890);
  client_ = new protocol::LogServiceClient(this);
  statusTimer_ = new QTimer(this);
  statusTimer_->setSingleShot(true);
  fileIdleTimer_ = new QTimer(this);
  fileIdleTimer_->setSingleShot(true);
  fileIdleTimer_->setInterval(kFileIdleTimeoutMs);
  buildUi();
  wireSignals();
  connect(statusTimer_, &QTimer::timeout, this, [this]() {
    if (taskStage_ == TaskStage::Waiting || taskStage_ == TaskStage::DirectSaving)
    {
      pollStatus();
    }
  });
  connect(fileIdleTimer_, &QTimer::timeout, this, [this]() {
    if (fileReply_ != nullptr && fileReply_->isRunning())
    {
      fileIdleTimedOut_ = true;
      fileReply_->abort();
    }
  });
  updateDirectAvailability();
  updateUiState();
}

LogDownloadDialog::~LogDownloadDialog()
{
  if (statusTimer_ != nullptr)
  {
    statusTimer_->stop();
  }
  if (fileIdleTimer_ != nullptr)
  {
    fileIdleTimer_->stop();
  }
  ++resumeToken_;
  ++taskToken_;
  if (fileReply_ != nullptr)
  {
    fileReply_->disconnect(this);
    fileReply_->abort();
    fileReply_ = nullptr;
  }
  if (client_ != nullptr)
  {
    client_->abortAll();
  }
  // 关闭窗口/主程序时清理尚未完成的 .part；本实现不跨进程续传，保留它只会成为孤儿文件。
  cleanupPartFile();
}

void LogDownloadDialog::applyConnectedVehicleHost(const QString& host)
{
  if (connection_ != nullptr)
  {
    connection_->applyVehicleHost(host);
  }
}

void LogDownloadDialog::buildUi()
{
  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(14, 14, 14, 14);
  root->setSpacing(10);

  connection_ = new LogServiceConnectionWidget(this);
  root->addWidget(connection_);

  auto* selectionGroup = new QGroupBox(QStringLiteral("1. 选择车辆与已结束时间包"), this);
  selectionGroup->setObjectName(QStringLiteral("logDownloadSelectionGroup"));
  auto* selectionLayout = new QVBoxLayout(selectionGroup);
  selectionLayout->setContentsMargins(12, 10, 12, 10);
  selectionLayout->setSpacing(6);

  auto* vehicleRow = new QHBoxLayout();
  vehicleRow->addWidget(new QLabel(QStringLiteral("车辆（来自 /api/devices）："), selectionGroup));
  deviceCombo_ = new QComboBox(selectionGroup);
  deviceCombo_->setObjectName(QStringLiteral("logDownloadDeviceCombo"));
  deviceCombo_->setMinimumWidth(320);
  deviceCombo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  vehicleRow->addWidget(deviceCombo_, 1);
  refreshDevicesButton_ = new QPushButton(QStringLiteral("刷新车辆"), selectionGroup);
  refreshDevicesButton_->setObjectName(QStringLiteral("logDownloadRefreshDevicesButton"));
  vehicleRow->addWidget(refreshDevicesButton_);
  refreshCatalogButton_ = new QPushButton(QStringLiteral("刷新目录"), selectionGroup);
  refreshCatalogButton_->setObjectName(QStringLiteral("logDownloadRefreshCatalogButton"));
  vehicleRow->addWidget(refreshCatalogButton_);
  selectionLayout->addLayout(vehicleRow);

  catalogStatusLabel_ = new QLabel(
      QStringLiteral("登录后选择车辆，再读取目录。目录只返回已结束的时间包；时间范围仅用于展示。"),
      selectionGroup);
  catalogStatusLabel_->setObjectName(QStringLiteral("logDownloadCatalogStatus"));
  catalogStatusLabel_->setWordWrap(true);
  catalogStatusLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  setGrayStyle(catalogStatusLabel_);
  selectionLayout->addWidget(catalogStatusLabel_);

  packageTree_ = new QTreeWidget(selectionGroup);
  packageTree_->setObjectName(QStringLiteral("logDownloadPackageTree"));
  packageTree_->setColumnCount(4);
  packageTree_->setHeaderLabels(QStringList{QStringLiteral("时间范围（本机时区，仅展示）"),
                                            QStringLiteral("bucket（原值）"),
                                            QStringLiteral("模块（勾选要下载的内容）"),
                                            QStringLiteral("源文件大小")});
  packageTree_->setUniformRowHeights(true);
  packageTree_->setAlternatingRowColors(true);
  packageTree_->setMinimumHeight(210);
  packageTree_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
  packageTree_->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
  packageTree_->header()->setSectionResizeMode(2, QHeaderView::Stretch);
  packageTree_->header()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
  selectionLayout->addWidget(packageTree_, 1);

  auto* selectRow = new QHBoxLayout();
  selectAllButton_ = new QPushButton(QStringLiteral("全选所有模块"), selectionGroup);
  selectAllButton_->setObjectName(QStringLiteral("logDownloadSelectAllButton"));
  selectRow->addWidget(selectAllButton_);
  clearSelectionButton_ = new QPushButton(QStringLiteral("清空选择"), selectionGroup);
  clearSelectionButton_->setObjectName(QStringLiteral("logDownloadClearSelectionButton"));
  selectRow->addWidget(clearSelectionButton_);
  selectedLabel_ = new QLabel(QStringLiteral("尚未选择模块"), selectionGroup);
  selectedLabel_->setObjectName(QStringLiteral("logDownloadSelectedSummary"));
  selectRow->addWidget(selectedLabel_, 1);
  selectionLayout->addLayout(selectRow);
  root->addWidget(selectionGroup, 1);

  auto* optionsGroup = new QGroupBox(QStringLiteral("2. 下载方式与保存位置"), this);
  optionsGroup->setObjectName(QStringLiteral("logDownloadOptionsGroup"));
  auto* optionsLayout = new QVBoxLayout(optionsGroup);
  optionsLayout->setContentsMargins(12, 10, 12, 10);
  optionsLayout->setSpacing(6);

  auto* modeRow = new QHBoxLayout();
  localRadio_ = new QRadioButton(QStringLiteral("下载到本机（笔记本）"), optionsGroup);
  localRadio_->setObjectName(QStringLiteral("logDownloadToLocalRadio"));
  localRadio_->setChecked(true);
  modeRow->addWidget(localRadio_);
  directRadio_ =
      new QRadioButton(QStringLiteral("由中央服务器直接保存（save_to_server）"), optionsGroup);
  directRadio_->setObjectName(QStringLiteral("logDownloadToServerRadio"));
  modeRow->addWidget(directRadio_);
  modeRow->addStretch(1);
  optionsLayout->addLayout(modeRow);
  directHintLabel_ = new QLabel(optionsGroup);
  directHintLabel_->setObjectName(QStringLiteral("logDownloadDirectHint"));
  directHintLabel_->setWordWrap(true);
  setGrayStyle(directHintLabel_);
  optionsLayout->addWidget(directHintLabel_);

  auto* directoryRow = new QHBoxLayout();
  directoryRow->addWidget(new QLabel(QStringLiteral("本机保存目录："), optionsGroup));
  directoryEdit_ = new QLineEdit(optionsGroup);
  directoryEdit_->setObjectName(QStringLiteral("logDownloadDirectoryEdit"));
  directoryEdit_->setClearButtonEnabled(true);
  directoryRow->addWidget(directoryEdit_, 1);
  browseButton_ = new QPushButton(QStringLiteral("浏览…"), optionsGroup);
  browseButton_->setObjectName(QStringLiteral("logDownloadBrowseButton"));
  directoryRow->addWidget(browseButton_);
  optionsLayout->addLayout(directoryRow);

  localHintLabel_ = new QLabel(
      QStringLiteral("保存目录只用于本机落盘，不会发给日志服务器。文件按响应 Content-Disposition 命名；"
                     "重名时自动追加 (1)、(2)…，不会覆盖已有文件。"),
      optionsGroup);
  localHintLabel_->setObjectName(QStringLiteral("logDownloadLocalHint"));
  localHintLabel_->setWordWrap(true);
  setGrayStyle(localHintLabel_);
  optionsLayout->addWidget(localHintLabel_);

  preferZipCheck_ = new QCheckBox(
      QStringLiteral("直存时优先保留原始 ZIP（prefer_closed_zip；服务端不支持时回退 .drive.json.gz，"
                     "最终以 saved.path 为准）"),
      optionsGroup);
  preferZipCheck_->setObjectName(QStringLiteral("logDownloadPreferZipCheck"));
  optionsLayout->addWidget(preferZipCheck_);
  root->addWidget(optionsGroup);

  auto* progressRow = new QHBoxLayout();
  progressRow->addWidget(new QLabel(QStringLiteral("任务进度："), this));
  progressBar_ = new QProgressBar(this);
  progressBar_->setObjectName(QStringLiteral("logDownloadProgressBar"));
  progressBar_->setRange(0, 1);
  progressBar_->setValue(0);
  progressBar_->setFormat(QStringLiteral("尚未开始"));
  progressBar_->setTextVisible(true);
  progressRow->addWidget(progressBar_, 1);
  transferInfoLabel_ = new QLabel(this);
  transferInfoLabel_->setObjectName(QStringLiteral("logDownloadTransferInfo"));
  transferInfoLabel_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
  transferInfoLabel_->setMinimumWidth(360);
  transferInfoLabel_->setStyleSheet(QStringLiteral("color:#475467;"));
  progressRow->addWidget(transferInfoLabel_);
  root->addLayout(progressRow);

  taskStatusLabel_ = new QLabel(
      QStringLiteral("未开始。登录 → 选择车辆 → 展开时间包并勾选模块 → 开始下载。"), this);
  taskStatusLabel_->setObjectName(QStringLiteral("logDownloadTaskStatus"));
  taskStatusLabel_->setWordWrap(true);
  taskStatusLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  taskStatusLabel_->setMinimumHeight(52);
  taskStatusLabel_->setStyleSheet(QStringLiteral("color:#344054;"));
  root->addWidget(taskStatusLabel_);

  auto* buttonsRow = new QHBoxLayout();
  openDirectoryButton_ = new QPushButton(QStringLiteral("打开保存文件夹"), this);
  openDirectoryButton_->setObjectName(QStringLiteral("logDownloadOpenDirectoryButton"));
  openDirectoryButton_->setEnabled(false);
  buttonsRow->addWidget(openDirectoryButton_);
  buttonsRow->addStretch(1);
  cancelButton_ = new QPushButton(QStringLiteral("取消任务"), this);
  cancelButton_->setObjectName(QStringLiteral("logDownloadCancelButton"));
  cancelButton_->setEnabled(false);
  buttonsRow->addWidget(cancelButton_);
  startButton_ = new QPushButton(QStringLiteral("开始下载"), this);
  startButton_->setObjectName(QStringLiteral("logDownloadStartButton"));
  startButton_->setDefault(true);
  buttonsRow->addWidget(startButton_);
  root->addLayout(buttonsRow);

  QString initialDirectory;
  {
    QSettings settings;
    initialDirectory = settings.value(QStringLiteral("logService/lastDownloadDirectory")).toString();
  }
  if (initialDirectory.isEmpty() || !QFileInfo(initialDirectory).isDir())
  {
    initialDirectory = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
  }
  if (initialDirectory.isEmpty())
  {
    initialDirectory = QDir::homePath();
  }
  directoryEdit_->setText(QDir::toNativeSeparators(initialDirectory));
}

void LogDownloadDialog::wireSignals()
{
  connect(connection_, &LogServiceConnectionWidget::loginRequested, this,
          &LogDownloadDialog::onLoginRequested);
  connect(connection_, &LogServiceConnectionWidget::logoutRequested, this,
          &LogDownloadDialog::onLogoutRequested);
  connect(deviceCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
    if (populatingTree_ || devicesLoading_ || catalogLoading_ || taskActive() || !loggedIn_)
    {
      return;
    }
    invalidateReusablePrepare();
    fetchCatalog();
  });
  connect(refreshDevicesButton_, &QPushButton::clicked, this, [this]() {
    if (loggedIn_ && !taskActive() && !devicesLoading_)
    {
      invalidateReusablePrepare();
      fetchDevices();
    }
  });
  connect(refreshCatalogButton_, &QPushButton::clicked, this, [this]() {
    if (loggedIn_ && !taskActive() && !catalogLoading_)
    {
      invalidateReusablePrepare();
      fetchCatalog();
    }
  });
  connect(packageTree_, &QTreeWidget::itemChanged, this,
          &LogDownloadDialog::onTreeItemChanged);
  connect(selectAllButton_, &QPushButton::clicked, this,
          [this]() { setAllModulesChecked(true); });
  connect(clearSelectionButton_, &QPushButton::clicked, this,
          [this]() { setAllModulesChecked(false); });
  connect(localRadio_, &QRadioButton::toggled, this, [this](bool checked) {
    if (checked)
    {
      invalidateReusablePrepare();
      updateDirectAvailability();
      updateUiState();
    }
  });
  connect(directRadio_, &QRadioButton::toggled, this, [this](bool checked) {
    if (checked)
    {
      invalidateReusablePrepare();
      updateDirectAvailability();
      updateUiState();
    }
  });
  connect(preferZipCheck_, &QCheckBox::toggled, this, [this](bool) {
    invalidateReusablePrepare();
    updateUiState();
  });
  connect(directoryEdit_, &QLineEdit::textChanged, this, [this](const QString&) {
    updateUiState();
  });
  connect(browseButton_, &QPushButton::clicked, this, &LogDownloadDialog::browseDirectory);
  connect(openDirectoryButton_, &QPushButton::clicked, this,
          &LogDownloadDialog::openSaveDirectory);
  connect(startButton_, &QPushButton::clicked, this, &LogDownloadDialog::beginDownload);
  connect(cancelButton_, &QPushButton::clicked, this, &LogDownloadDialog::cancelDownload);
}

bool LogDownloadDialog::taskActive() const
{
  return taskStage_ == TaskStage::Preparing || taskStage_ == TaskStage::Waiting ||
         taskStage_ == TaskStage::Transferring || taskStage_ == TaskStage::DirectSaving ||
         taskStage_ == TaskStage::Cancelling;
}

bool LogDownloadDialog::isTaskActive() const
{
  return taskActive();
}

void LogDownloadDialog::updateDirectAvailability()
{
  const bool central = connection_->entry() == protocol::LogServiceEntry::Central;
  const bool busy = taskActive();
  // supported 只描述入口/目录/账号能力；busy 只影响能否操作，不能因为正在执行任务
  // 就把用户已选的中央直存反选回本机下载（否则任务中途界面会跳回本机选项）。
  const bool supported = loggedIn_ && central && hasCatalog_ && catalog_.online &&
                         catalog_.serverArchiveSaving;
  const bool available = supported && !busy;
  directRadio_->setEnabled(available);
  if (!supported && directRadio_->isChecked())
  {
    const QSignalBlocker blocker(localRadio_);
    localRadio_->setChecked(true);
  }
  preferZipCheck_->setEnabled(supported && directRadio_->isChecked() && !busy);
  localRadio_->setEnabled(!busy);
  directoryEdit_->setEnabled(!busy && localRadio_->isChecked());
  browseButton_->setEnabled(!busy && localRadio_->isChecked());

  QString hint;
  if (!central)
  {
    hint = QStringLiteral("车端入口（局域网 / 网线传输）只能下载到本机，不能由中央服务器直存。");
  }
  else if (!loggedIn_ || !hasCatalog_)
  {
    hint = QStringLiteral("登录并加载目录后，根据车辆的 server_archive_saving 判断能否选择中央直存。");
  }
  else if (!catalog_.online)
  {
    hint = QStringLiteral("车辆当前离线，目录不可用于发起下载；请等待车辆恢复在线后刷新目录。");
  }
  else if (!catalog_.serverArchiveSaving)
  {
    hint = QStringLiteral("该车目录未返回 server_archive_saving:true，只能下载到本机。");
  }
  else
  {
    hint = QStringLiteral("目录已返回 server_archive_saving:true，可选择中央直存。直存只用轮询到 "
                          "state=done 后核对 saved.path / saved.bytes / saved.sha256，直存的 url 为 "
                          "null，不能通过 HTTP 下载。");
  }
  directHintLabel_->setText(hint);
}

void LogDownloadDialog::updateUiState()
{
  updateDirectAvailability();
  const bool busy = taskActive();
  const bool loading = loggingIn_ || devicesLoading_ || catalogLoading_;
  connection_->setLocked(loading || busy);
  const bool logged = loggedIn_;
  deviceCombo_->setEnabled(logged && !busy && !devicesLoading_ && !catalogLoading_);
  refreshDevicesButton_->setEnabled(logged && !busy && !devicesLoading_ && !catalogLoading_);
  refreshCatalogButton_->setEnabled(logged && !busy && !devicesLoading_ && !catalogLoading_ &&
                                     deviceCombo_->count() > 0);
  const bool treeUsable = logged && hasCatalog_ && catalog_.online && !busy && !catalogLoading_;
  packageTree_->setEnabled(treeUsable);
  selectAllButton_->setEnabled(treeUsable && !catalog_.packages.isEmpty());
  clearSelectionButton_->setEnabled(treeUsable && !catalog_.packages.isEmpty());
  localRadio_->setEnabled(!busy);

  const auto files = selectedFiles();
  const qint64 selectedBytes = selectedSourceBytes();
  const QString directoryText = QDir::cleanPath(directoryEdit_->text().trimmed());
  qint64 availableBytes = -1;
  bool spaceInsufficient = false;
  if (localRadio_->isChecked() && !directoryText.isEmpty() && QFileInfo(directoryText).isDir())
  {
    const QStorageInfo storage(directoryText);
    if (storage.isValid() && storage.isReady())
    {
      availableBytes = storage.bytesAvailable();
      spaceInsufficient = availableBytes >= 0 && selectedBytes > 0 &&
                          availableBytes < selectedBytes;
    }
  }
  if (localRadio_->isChecked())
  {
    QString hint = QStringLiteral(
        "保存目录只用于本机落盘，不会发给日志服务器。文件按响应 Content-Disposition 命名；"
        "重名时自动追加 (1)、(2)…，不会覆盖已有文件。");
    if (selectedBytes > 0)
    {
      hint += QStringLiteral("\n已选模块源文件合计约 %1。").arg(formatBytes(selectedBytes));
    }
    if (availableBytes >= 0)
    {
      hint += QStringLiteral(" 保存目录可用空间 %1。").arg(formatBytes(availableBytes));
    }
    if (spaceInsufficient)
    {
      hint += QStringLiteral(" 可用空间小于所选日志的源文件大小，请更换保存目录、释放空间或减少选择。");
    }
    else
    {
      hint += QStringLiteral(" 约 30 GB 的大文件请预留足够空间，并建议选择「网线传输」。");
    }
    localHintLabel_->setText(hint);
    localHintLabel_->setStyleSheet(spaceInsufficient ? QStringLiteral("color:#b42318; font-weight:600;")
                                                     : QStringLiteral("color:#475467;"));
  }
  else
  {
    localHintLabel_->setText(
        QStringLiteral("服务器直存不占用本机保存目录；saved.path 是中央服务器本地路径，不能当 HTTP 链接。"));
    localHintLabel_->setStyleSheet(QStringLiteral("color:#475467;"));
  }
  const bool directoryReady = !localRadio_->isChecked() ||
                              !directoryEdit_->text().trimmed().isEmpty();
  startButton_->setEnabled(logged && !busy && !loading && hasCatalog_ && catalog_.online &&
                           !files.isEmpty() && directoryReady && !spaceInsufficient);
  startButton_->setText(taskStage_ == TaskStage::Failed ? QStringLiteral("重新开始下载")
                                                         : QStringLiteral("开始下载"));
  cancelButton_->setEnabled(busy && !taskId_.isEmpty() && taskStage_ != TaskStage::Cancelling);
  openDirectoryButton_->setEnabled(!lastLocalPath_.isEmpty() &&
                                   QFileInfo(lastLocalPath_).absoluteDir().exists());
}

void LogDownloadDialog::invalidateReusablePrepare()
{
  if (taskActive())
  {
    return;
  }
  reusablePrepare_ = false;
  reusableRequestId_.clear();
  reusableFingerprint_.clear();
}

void LogDownloadDialog::setTaskStatus(const QString& text, bool error)
{
  taskStatusLabel_->setText(text);
  taskStatusLabel_->setStyleSheet(error ? QStringLiteral("color:#b42318;")
                                        : QStringLiteral("color:#344054;"));
}

void LogDownloadDialog::updateTaskProgress(qint64 sent, qint64 total)
{
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  const bool finalUpdate = total > 0 && sent >= total;
  // 30 GB 文件会触发数十万次 readyRead；UI 进度限到约 10 Hz，避免每次小块都刷新控件。
  if (!taskIsDirect_ && lastProgressUiMs_ > 0 && !finalUpdate &&
      now - lastProgressUiMs_ < 100)
  {
    return;
  }
  lastProgressUiMs_ = now;
  if (total > 0 && sent >= 0)
  {
    const qint64 scaled =
        qBound<qint64>(0, static_cast<qint64>((static_cast<long double>(sent) * 1000.0L) /
                                               static_cast<long double>(total)),
                       1000);
    progressBar_->setRange(0, 1000);
    progressBar_->setValue(static_cast<int>(scaled));
    progressBar_->setFormat(taskIsDirect_ ? QStringLiteral("直存进度 %p%")
                                          : QStringLiteral("下载进度 %p%"));
    QString detail = QStringLiteral("已接收 %1 / %2").arg(formatBytes(sent), formatBytes(total));
    if (transferStartedMs_ > 0)
    {
      const qint64 elapsedMs = now - transferStartedMs_;
      if (elapsedMs >= 300)
      {
        const double speed = static_cast<double>(sent) * 1000.0 / static_cast<double>(elapsedMs);
        detail += QStringLiteral(" · %1/s").arg(formatBytes(static_cast<qint64>(speed)));
        if (speed > 1.0 && total > sent)
        {
          detail += QStringLiteral(" · 剩余约 %1")
                        .arg(formatDuration(static_cast<qint64>(
                            static_cast<double>(total - sent) / speed)));
        }
      }
    }
    if (transferInfoLabel_ != nullptr)
    {
      transferInfoLabel_->setText(detail);
    }
  }
  else
  {
    progressBar_->setRange(0, 0);
    progressBar_->setFormat(taskIsDirect_ ? QStringLiteral("服务器直存处理中…")
                                          : QStringLiteral("等待服务器准备…"));
    if (transferInfoLabel_ != nullptr && sent > 0)
    {
      transferInfoLabel_->setText(QStringLiteral("已接收 %1").arg(formatBytes(sent)));
    }
  }
}

void LogDownloadDialog::onLoginRequested(protocol::LogServiceEntry entry, const QUrl& baseUrl,
                                         const QString& username, const QString& password)
{
  if (loggingIn_ || taskActive())
  {
    return;
  }
  ++epoch_;
  const quint64 loginEpoch = epoch_;
  loggingIn_ = true;
  cleanupPartFile();
  resetTaskFields();
  devices_.clear();
  hasCatalog_ = false;
  catalog_ = protocol::LogCatalog();
  catalogDeviceId_.clear();
  ++devicesRequest_;
  ++catalogRequest_;
  devicesLoading_ = false;
  catalogLoading_ = false;
  reusablePrepare_ = false;
  reusableRequestId_.clear();
  reusableFingerprint_.clear();
  {
    const QSignalBlocker blocker(deviceCombo_);
    deviceCombo_->clear();
  }
  populatingTree_ = true;
  packageTree_->clear();
  populatingTree_ = false;
  updateSelectedSummary();
  catalogStatusLabel_->setText(QStringLiteral("正在登录…"));
  setTaskStatus(QStringLiteral("正在以 %1 入口登录日志服务…")
                    .arg(protocol::logServiceEntryName(entry)));
  progressBar_->setRange(0, 1);
  progressBar_->setValue(0);
  progressBar_->setFormat(QStringLiteral("尚未开始"));
  client_->setBaseUrl(baseUrl);
  client_->clearSession();
  connection_->setLoginPending(true);
  updateUiState();
  client_->login(username, password, [this, loginEpoch](const protocol::LogServiceClient::Response& response) {
    if (loginEpoch != epoch_)
    {
      return;
    }
    onLoginFinished(loginEpoch, response);
  });
}

void LogDownloadDialog::onLoginFinished(quint64 loginEpoch,
                                        const protocol::LogServiceClient::Response& response)
{
  if (loginEpoch != epoch_)
  {
    return;
  }
  loggingIn_ = false;
  connection_->setLoginPending(false);
  if (!response.ok)
  {
    connection_->setLoggedIn(false);
    connection_->setStatus(response.error, true);
    setTaskStatus(QStringLiteral("登录失败：%1").arg(response.error), true);
    updateUiState();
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
    updateUiState();
    return;
  }
  loggedIn_ = true;
  connection_->setLoggedIn(true, info.name, info.admin);
  fetchDevices();
}

void LogDownloadDialog::onLogoutRequested()
{
  if (taskActive() || loggingIn_)
  {
    return;
  }
  ++epoch_;
  ++devicesRequest_;
  ++catalogRequest_;
  cleanupPartFile();
  resetTaskFields();
  client_->clearSession();
  loggedIn_ = false;
  devicesLoading_ = false;
  catalogLoading_ = false;
  devices_.clear();
  hasCatalog_ = false;
  catalog_ = protocol::LogCatalog();
  catalogDeviceId_.clear();
  reusablePrepare_ = false;
  reusableRequestId_.clear();
  reusableFingerprint_.clear();
  {
    const QSignalBlocker blocker(deviceCombo_);
    deviceCombo_->clear();
  }
  populatingTree_ = true;
  packageTree_->clear();
  populatingTree_ = false;
  connection_->setLoginPending(false);
  connection_->setLoggedIn(false);
  connection_->setStatus(QStringLiteral("未登录"), false);
  catalogStatusLabel_->setText(QStringLiteral("登录后选择车辆，再读取日志目录。"));
  catalogStatusLabel_->setStyleSheet(QStringLiteral("color:#475467;"));
  setTaskStatus(QStringLiteral("已退出登录。重新登录后才能读取目录或创建下载任务。"));
  progressBar_->setRange(0, 1);
  progressBar_->setValue(0);
  progressBar_->setFormat(QStringLiteral("尚未开始"));
  updateSelectedSummary();
  updateUiState();
}

void LogDownloadDialog::invalidateSession(const QString& reason)
{
  const QString cleaned =
      reason.trimmed().isEmpty() ? QStringLiteral("登录会话已失效") : reason.trimmed();
  ++epoch_;
  loggingIn_ = false;
  loggedIn_ = false;
  cleanupPartFile();
  if (fileReply_ != nullptr)
  {
    QNetworkReply* reply = fileReply_;
    fileReply_ = nullptr;
    reply->disconnect(this);
    reply->abort();
    reply->deleteLater();
  }
  if (partFile_)
  {
    partFile_->close();
    partFile_.reset();
  }
  statusTimer_->stop();
  fileIdleTimer_->stop();
  ++resumeToken_;
  ++taskToken_;
  ++statusRequestSeq_;
  statusRequestInFlight_ = false;
  resumeScheduled_ = false;
  taskId_.clear();
  fileUrl_.clear();
  taskIsDirect_ = false;
  taskStage_ = TaskStage::None;
  reusablePrepare_ = false;
  reusableRequestId_.clear();
  reusableFingerprint_.clear();
  client_->clearSession();
  ++devicesRequest_;
  ++catalogRequest_;
  devicesLoading_ = false;
  catalogLoading_ = false;
  devices_.clear();
  hasCatalog_ = false;
  catalog_ = protocol::LogCatalog();
  catalogDeviceId_.clear();
  {
    const QSignalBlocker blocker(deviceCombo_);
    deviceCombo_->clear();
  }
  populatingTree_ = true;
  packageTree_->clear();
  populatingTree_ = false;
  connection_->setLoginPending(false);
  connection_->setLoggedIn(false);
  connection_->setStatus(QStringLiteral("%1。请重新登录。").arg(cleaned), true);
  catalogStatusLabel_->setText(QStringLiteral("会话失效，请重新登录后重新读取目录。"));
  catalogStatusLabel_->setStyleSheet(QStringLiteral("color:#b42318;"));
  setTaskStatus(QStringLiteral("当前会话已结束：%1。未完成的下载已停止，请重新登录后重新选择并创建任务。")
                    .arg(cleaned),
                true);
  progressBar_->setRange(0, 1);
  progressBar_->setValue(0);
  progressBar_->setFormat(QStringLiteral("已停止"));
  if (transferInfoLabel_ != nullptr)
  {
    transferInfoLabel_->clear();
  }
  updateSelectedSummary();
  updateUiState();
}

void LogDownloadDialog::fetchDevices()
{
  if (!loggedIn_)
  {
    return;
  }
  const quint64 request = ++devicesRequest_;
  const quint64 requestEpoch = epoch_;
  devicesLoading_ = true;
  catalogLoading_ = false;
  ++catalogRequest_;
  setTaskStatus(QStringLiteral("登录成功，正在获取可访问的车辆列表（GET /api/devices）…"));
  updateUiState();
  client_->fetchDevices([this, requestEpoch, request](const protocol::LogServiceClient::Response& response) {
    if (requestEpoch != epoch_ || request != devicesRequest_)
    {
      return;
    }
    onDevicesFinished(requestEpoch, request, response);
  });
}

void LogDownloadDialog::onDevicesFinished(quint64 requestEpoch, quint64 request,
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
    catalogStatusLabel_->setText(QStringLiteral("读取车辆列表失败：%1").arg(response.error));
    catalogStatusLabel_->setStyleSheet(QStringLiteral("color:#b42318;"));
    setTaskStatus(QStringLiteral("读取车辆列表失败：%1").arg(response.error), true);
    updateUiState();
    return;
  }
  QVector<protocol::LogDevice> parsed;
  QString parseError;
  if (!protocol::parseLogDevicesResponse(response.document, &parsed, &parseError))
  {
    catalogStatusLabel_->setText(QStringLiteral("车辆列表响应格式异常：%1").arg(parseError));
    catalogStatusLabel_->setStyleSheet(QStringLiteral("color:#b42318;"));
    setTaskStatus(QStringLiteral("车辆列表响应格式异常：%1").arg(parseError), true);
    updateUiState();
    return;
  }
  devices_ = parsed;
  populateDevices(devices_);
  if (devices_.isEmpty())
  {
    hasCatalog_ = false;
    catalog_ = protocol::LogCatalog();
    populatingTree_ = true;
    packageTree_->clear();
    populatingTree_ = false;
    catalogStatusLabel_->setText(QStringLiteral("该账号没有可访问的车辆（/api/devices 返回空数组）。"));
    catalogStatusLabel_->setStyleSheet(QStringLiteral("color:#b42318;"));
    setTaskStatus(QStringLiteral("该账号没有可访问的车辆，无法继续。"));
    updateSelectedSummary();
    updateUiState();
    return;
  }
  fetchCatalog();
}

void LogDownloadDialog::populateDevices(const QVector<protocol::LogDevice>& devices)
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
                              QStringLiteral("GET /api/devices 返回的 id = %1（提交时使用原值）")
                                  .arg(device.id),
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

void LogDownloadDialog::fetchCatalog()
{
  if (!loggedIn_ || taskActive() || devicesLoading_ || deviceCombo_->count() == 0)
  {
    return;
  }
  const QString deviceId = deviceCombo_->currentData().toString();
  if (deviceId.isEmpty())
  {
    return;
  }
  const quint64 request = ++catalogRequest_;
  const quint64 requestEpoch = epoch_;
  catalogLoading_ = true;
  hasCatalog_ = false;
  catalog_ = protocol::LogCatalog();
  catalogDeviceId_ = deviceId;
  invalidateReusablePrepare();
  catalogStatusLabel_->setText(QStringLiteral("正在读取日志目录（GET /api/catalog?device=…）…"));
  catalogStatusLabel_->setStyleSheet(QStringLiteral("color:#475467;"));
  populatingTree_ = true;
  packageTree_->clear();
  populatingTree_ = false;
  updateSelectedSummary();
  setTaskStatus(QStringLiteral("正在读取车辆 %1 的已结束时间包…").arg(deviceId));
  updateUiState();
  client_->fetchCatalog(deviceId, [this, requestEpoch, request](const protocol::LogServiceClient::Response& response) {
    if (requestEpoch != epoch_ || request != catalogRequest_)
    {
      return;
    }
    onCatalogFinished(requestEpoch, request, response);
  });
}

void LogDownloadDialog::onCatalogFinished(quint64 requestEpoch, quint64 request,
                                          const protocol::LogServiceClient::Response& response)
{
  if (requestEpoch != epoch_ || request != catalogRequest_)
  {
    return;
  }
  catalogLoading_ = false;
  if (!response.ok)
  {
    if (response.httpStatus == 401)
    {
      invalidateSession(response.error);
      return;
    }
    const QString message = QStringLiteral("读取日志目录失败：%1").arg(response.error);
    catalogStatusLabel_->setText(message);
    catalogStatusLabel_->setStyleSheet(QStringLiteral("color:#b42318;"));
    setTaskStatus(message, true);
    updateUiState();
    return;
  }
  protocol::LogCatalog parsed;
  QString parseError;
  if (!protocol::parseLogCatalogResponse(response.document, &parsed, &parseError))
  {
    const QString message = QStringLiteral("日志目录响应格式异常：%1").arg(parseError);
    catalogStatusLabel_->setText(message);
    catalogStatusLabel_->setStyleSheet(QStringLiteral("color:#b42318;"));
    setTaskStatus(message, true);
    updateUiState();
    return;
  }
  if (!parsed.deviceId.isEmpty() && !catalogDeviceId_.isEmpty() &&
      parsed.deviceId != catalogDeviceId_)
  {
    const QString message =
        QStringLiteral("目录返回的 device_id（%1）与所选车辆（%2）不一致，已拒绝使用该目录。")
            .arg(parsed.deviceId, catalogDeviceId_);
    catalogStatusLabel_->setText(message);
    catalogStatusLabel_->setStyleSheet(QStringLiteral("color:#b42318;"));
    setTaskStatus(message, true);
    updateUiState();
    return;
  }
  if (parsed.deviceId.isEmpty())
  {
    parsed.deviceId = catalogDeviceId_;
  }
  catalog_ = parsed;
  hasCatalog_ = true;
  rebuildCatalogTree();
  if (!catalog_.online)
  {
    catalogStatusLabel_->setText(
        connection_->entry() == protocol::LogServiceEntry::Central
            ? QStringLiteral("车辆当前离线（online=false）。中央入口要求车辆在线，请等待车辆恢复连接后刷新目录。")
            : QStringLiteral("车端日志读取服务当前不可达（online=false）。请确认本车 32181 日志服务可访问后刷新目录。"));
    catalogStatusLabel_->setStyleSheet(QStringLiteral("color:#b42318;"));
    setTaskStatus(QStringLiteral("目录已读取，但车辆不在线，暂时不能下载。"), true);
  }
  else
  {
    const bool central = connection_->entry() == protocol::LogServiceEntry::Central;
    QString summary = QStringLiteral("目录已加载：online=true · %1 个已结束时间包 · ")
                          .arg(catalog_.packages.size());
    if (central)
    {
      summary += catalog_.serverArchiveSaving
                     ? QStringLiteral("server_archive_saving=true（可直存）")
                     : QStringLiteral("server_archive_saving=false（仅本机下载）");
    }
    else
    {
      summary += QStringLiteral("车端局域网入口（只能下载到本机）");
    }
    catalogStatusLabel_->setText(summary);
    catalogStatusLabel_->setStyleSheet(QStringLiteral("color:#475467;"));
    setTaskStatus(QStringLiteral("目录已更新。请勾选要下载的时间包模块。"));
  }
  updateSelectedSummary();
  updateUiState();
}

void LogDownloadDialog::rebuildCatalogTree()
{
  populatingTree_ = true;
  packageTree_->clear();
  QVector<int> order;
  order.reserve(catalog_.packages.size());
  for (int i = 0; i < catalog_.packages.size(); ++i)
  {
    order.append(i);
  }
  std::sort(order.begin(), order.end(), [this](int a, int b) {
    const protocol::LogPackage& left = catalog_.packages.at(a);
    const protocol::LogPackage& right = catalog_.packages.at(b);
    if (left.bucket != right.bucket)
    {
      return left.bucket > right.bucket;
    }
    return left.start > right.start;
  });
  int totalModules = 0;
  for (int index : order)
  {
    const protocol::LogPackage& package = catalog_.packages.at(index);
    auto* packageItem = new QTreeWidgetItem(packageTree_);
    packageItem->setData(0, Qt::UserRole, QVariant::fromValue<qlonglong>(package.bucket));
    packageItem->setText(0, formatLocalTimeRange(package.start, package.end));
    packageItem->setText(1, QString::number(package.bucket));
    packageItem->setText(2, QStringLiteral("%1 个模块（点击可展开）").arg(package.modules.size()));
    packageItem->setText(3, QString());
    packageItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
    packageItem->setCheckState(0, Qt::Unchecked);
    packageItem->setToolTip(
        0, QStringLiteral("start=%1（Unix UTC 秒）  end=%2（Unix UTC 秒）\n仅用于展示，不提交。")
               .arg(package.start)
               .arg(package.end));
    packageItem->setToolTip(1, QStringLiteral("bucket 原样回传，不要改写或重新计算。"));
    for (const protocol::LogPackageModule& module : package.modules)
    {
      auto* child = new QTreeWidgetItem(packageItem);
      child->setData(0, Qt::UserRole, QVariant::fromValue<qlonglong>(package.bucket));
      child->setData(0, Qt::UserRole + 1, module.name);
      child->setText(0, QString());
      child->setText(1, QString());
      child->setText(2, module.name);
      child->setText(3, module.bytes >= 0 ? formatBytes(module.bytes)
                                           : QStringLiteral("旧目录未给大小"));
      if (module.bytes >= 0)
      {
        child->setToolTip(3, QStringLiteral("%1 字节").arg(module.bytes));
      }
      child->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
      child->setCheckState(0, Qt::Unchecked);
      ++totalModules;
    }
    packageItem->setExpanded(catalog_.packages.size() <= 12 || totalModules <= 80);
  }
  populatingTree_ = false;
  updateSelectedSummary();
}

QVector<protocol::LogSelectedFile> LogDownloadDialog::selectedFiles() const
{
  QVector<protocol::LogSelectedFile> files;
  for (int i = 0; i < packageTree_->topLevelItemCount(); ++i)
  {
    const QTreeWidgetItem* parent = packageTree_->topLevelItem(i);
    for (int j = 0; j < parent->childCount(); ++j)
    {
      const QTreeWidgetItem* child = parent->child(j);
      if (child->checkState(0) != Qt::Checked)
      {
        continue;
      }
      protocol::LogSelectedFile file;
      file.bucket = child->data(0, Qt::UserRole).toLongLong();
      file.module = child->data(0, Qt::UserRole + 1).toString();
      files.append(file);
    }
  }
  return files;
}

void LogDownloadDialog::onTreeItemChanged(QTreeWidgetItem* item, int column)
{
  if (populatingTree_ || column != 0 || item == nullptr)
  {
    return;
  }
  populatingTree_ = true;
  if (item->parent() == nullptr)
  {
    Qt::CheckState state = item->checkState(0);
    if (state == Qt::PartiallyChecked)
    {
      state = Qt::Checked;
    }
    item->setCheckState(0, state);
    for (int i = 0; i < item->childCount(); ++i)
    {
      item->child(i)->setCheckState(0, state);
    }
  }
  else
  {
    QTreeWidgetItem* parent = item->parent();
    int checked = 0;
    for (int i = 0; i < parent->childCount(); ++i)
    {
      if (parent->child(i)->checkState(0) == Qt::Checked)
      {
        ++checked;
      }
    }
    const Qt::CheckState state =
        checked == 0 ? Qt::Unchecked
                     : (checked == parent->childCount() ? Qt::Checked : Qt::PartiallyChecked);
    parent->setCheckState(0, state);
  }
  populatingTree_ = false;
  invalidateReusablePrepare();
  updateSelectedSummary();
}

void LogDownloadDialog::setAllModulesChecked(bool checked)
{
  if (!hasCatalog_ || !catalog_.online || taskActive())
  {
    return;
  }
  populatingTree_ = true;
  for (int i = 0; i < packageTree_->topLevelItemCount(); ++i)
  {
    QTreeWidgetItem* parent = packageTree_->topLevelItem(i);
    for (int j = 0; j < parent->childCount(); ++j)
    {
      parent->child(j)->setCheckState(0, checked ? Qt::Checked : Qt::Unchecked);
    }
    parent->setCheckState(0, checked ? Qt::Checked : Qt::Unchecked);
  }
  populatingTree_ = false;
  invalidateReusablePrepare();
  updateSelectedSummary();
}

void LogDownloadDialog::updateSelectedSummary()
{
  const QVector<protocol::LogSelectedFile> files = selectedFiles();
  QSet<qint64> buckets;
  for (const protocol::LogSelectedFile& file : files)
  {
    buckets.insert(file.bucket);
  }
  QString summary = files.isEmpty()
                        ? QStringLiteral("尚未选择模块")
                        : QStringLiteral("已选 %1 个模块，来自 %2 个时间包")
                              .arg(files.size())
                              .arg(buckets.size());
  const qint64 sourceBytes = selectedSourceBytes();
  if (sourceBytes > 0)
  {
    summary += QStringLiteral(" · 源文件合计约 %1").arg(formatBytes(sourceBytes));
  }
  selectedLabel_->setText(summary);
  updateUiState();
}

qint64 LogDownloadDialog::selectedSourceBytes() const
{
  qint64 total = 0;
  const QVector<protocol::LogSelectedFile> files = selectedFiles();
  for (const protocol::LogSelectedFile& file : files)
  {
    for (const protocol::LogPackage& package : catalog_.packages)
    {
      if (package.bucket != file.bucket)
      {
        continue;
      }
      for (const protocol::LogPackageModule& module : package.modules)
      {
        if (module.name == file.module && module.bytes > 0)
        {
          total += module.bytes;
        }
      }
    }
  }
  return total;
}

void LogDownloadDialog::browseDirectory()
{
  const QString start = directoryEdit_->text().trimmed().isEmpty()
                            ? QDir::homePath()
                            : directoryEdit_->text().trimmed();
  const QString selected =
      QFileDialog::getExistingDirectory(this, QStringLiteral("选择本机保存目录"), start);
  if (!selected.isEmpty())
  {
    directoryEdit_->setText(QDir::toNativeSeparators(QDir::cleanPath(selected)));
  }
}

void LogDownloadDialog::openSaveDirectory()
{
  if (lastLocalPath_.isEmpty())
  {
    return;
  }
  const QFileInfo info(lastLocalPath_);
  QDesktopServices::openUrl(QUrl::fromLocalFile(info.absolutePath()));
}

QString LogDownloadDialog::fallbackArchiveName() const
{
  const QString device = lastSubmitDeviceId_.isEmpty()
                             ? (deviceCombo_ ? deviceCombo_->currentData().toString() : QString())
                             : lastSubmitDeviceId_;
  const QVector<protocol::LogSelectedFile> files = selectedFiles();
  if (files.isEmpty())
  {
    return QStringLiteral("ant_log.drive.json.gz");
  }
  if (files.size() == 1)
  {
    return QStringLiteral("%1_%2_%3.drive.json.gz")
        .arg(device)
        .arg(files.at(0).bucket)
        .arg(files.at(0).module);
  }
  qint64 minBucket = files.at(0).bucket;
  qint64 maxBucket = files.at(0).bucket;
  for (const protocol::LogSelectedFile& file : files)
  {
    minBucket = std::min(minBucket, file.bucket);
    maxBucket = std::max(maxBucket, file.bucket);
  }
  return QStringLiteral("%1_%2-%3_%4-items.drive.json.gz")
      .arg(device)
      .arg(minBucket)
      .arg(maxBucket)
      .arg(files.size());
}

void LogDownloadDialog::resetTaskFields()
{
  ++taskToken_;
  ++resumeToken_;
  ++statusRequestSeq_;
  if (statusTimer_ != nullptr)
  {
    statusTimer_->stop();
  }
  if (fileIdleTimer_ != nullptr)
  {
    fileIdleTimer_->stop();
  }
  if (fileReply_ != nullptr)
  {
    QNetworkReply* reply = fileReply_;
    fileReply_ = nullptr;
    reply->disconnect(this);
    reply->abort();
    reply->deleteLater();
  }
  if (partFile_)
  {
    partFile_->close();
    partFile_.reset();
  }
  taskStage_ = TaskStage::None;
  statusRequestInFlight_ = false;
  resumeScheduled_ = false;
  taskId_.clear();
  fileUrl_.clear();
  taskIsDirect_ = false;
  taskIsDeferred_ = false;
  suggestedName_.clear();
  stagingPath_.clear();
  expectedTotal_ = -1;
  receivedBytes_ = 0;
  responseStarted_ = false;
  responseWritable_ = false;
  responseStatus_ = 0;
  canResumeAfterResponse_ = false;
  responseEtag_.clear();
  acceptRangesAfterResponse_.clear();
  expectedDigestSha_.clear();
  fileError_.clear();
  fileIdleTimedOut_ = false;
  fileAttempts_ = 0;
  fileHash_.reset();
  fileHashActive_ = false;
  transferStartedMs_ = 0;
  lastProgressUiMs_ = 0;
  if (transferInfoLabel_ != nullptr)
  {
    transferInfoLabel_->clear();
  }
}

void LogDownloadDialog::cleanupPartFile()
{
  if (partFile_)
  {
    partFile_->flush();
    partFile_->close();
    partFile_.reset();
  }
  if (!stagingPath_.isEmpty())
  {
    QFile::remove(stagingPath_);
    stagingPath_.clear();
  }
}

void LogDownloadDialog::beginDownload()
{
  if (!loggedIn_ || taskActive() || devicesLoading_ || catalogLoading_)
  {
    return;
  }
  if (!hasCatalog_)
  {
    setTaskStatus(QStringLiteral("还没有可用的日志目录，请先刷新目录。"), true);
    return;
  }
  if (!catalog_.online)
  {
    setTaskStatus(QStringLiteral("车辆离线，不能创建下载任务。请等待车辆恢复在线后刷新目录。"), true);
    return;
  }
  const QVector<protocol::LogSelectedFile> files = selectedFiles();
  if (files.isEmpty())
  {
    setTaskStatus(QStringLiteral("请至少勾选一个时间包内的模块。"), true);
    return;
  }
  const bool direct = directRadio_->isChecked();
  const protocol::LogServiceEntry mode = connection_->entry();
  if (direct && (mode != protocol::LogServiceEntry::Central || !catalog_.serverArchiveSaving))
  {
    setTaskStatus(QStringLiteral("当前入口或车辆目录不支持中央服务器直存（需要中央入口且 "
                                 "server_archive_saving=true）。"),
                  true);
    return;
  }

  QString directory;
  if (!direct)
  {
    directory = QDir::cleanPath(directoryEdit_->text().trimmed());
    if (directory.isEmpty())
    {
      setTaskStatus(QStringLiteral("请选择本机保存目录。"), true);
      return;
    }
    QDir dir(directory);
    if (!dir.exists() && !dir.mkpath(QStringLiteral(".")))
    {
      setTaskStatus(QStringLiteral("无法创建本机保存目录：%1").arg(QDir::toNativeSeparators(directory)), true);
      return;
    }
    if (!QFileInfo(directory).isDir())
    {
      setTaskStatus(QStringLiteral("本机保存路径不是目录：%1").arg(QDir::toNativeSeparators(directory)), true);
      return;
    }
    saveDirectory_ = QDir(directory).absolutePath();
    const qint64 sourceBytes = selectedSourceBytes();
    if (sourceBytes > 0)
    {
      const QStorageInfo storage(saveDirectory_);
      if (storage.isValid() && storage.isReady())
      {
        const qint64 available = storage.bytesAvailable();
        if (available >= 0 && available < sourceBytes)
        {
          setTaskStatus(QStringLiteral("本机保存目录空间不足：所选日志源文件合计约 %1，当前可用 %2。"
                                       "请更换保存目录、释放空间或减少选择。")
                            .arg(formatBytes(sourceBytes), formatBytes(available)),
                        true);
          return;
        }
      }
    }
  }
  else
  {
    saveDirectory_.clear();
  }

  const QString deviceId = deviceCombo_->currentData().toString();
  protocol::LogPrepareOptions options;
  options.saveToServer = direct;
  options.preferClosedZip = direct && preferZipCheck_->isChecked();
  QJsonObject basePayload;
  QString error;
  if (!protocol::buildLogPreparePayload(deviceId, files, options, QString(), &basePayload,
                                        &error))
  {
    setTaskStatus(QStringLiteral("无法构造下载请求：%1").arg(error), true);
    return;
  }
  const QString fingerprint =
      QString::fromUtf8(QJsonDocument(basePayload).toJson(QJsonDocument::Compact)) +
      QLatin1Char('\n') + client_->baseUrl().toString(QUrl::FullyEncoded) + QLatin1Char('\n') +
      QString::number(client_->sessionGeneration());
  QString requestId;
  if (reusablePrepare_ && reusableFingerprint_ == fingerprint &&
      protocol::isValidLogRequestId(reusableRequestId_))
  {
    requestId = reusableRequestId_;
  }
  else
  {
    requestId = protocol::generateLogRequestId();
    reusableRequestId_ = requestId;
    reusableFingerprint_ = fingerprint;
    reusablePrepare_ = true;
  }
  QJsonObject payload = basePayload;
  payload.insert(QStringLiteral("request_id"), requestId);

  cleanupPartFile();
  resetTaskFields();
  lastSubmitDeviceId_ = deviceId;
  fallbackName_ = fallbackArchiveName();
  taskIsDirect_ = direct;
  taskStage_ = TaskStage::Preparing;
  const quint64 requestEpoch = epoch_;
  const quint64 token = taskToken_;
  progressBar_->setRange(0, 0);
  progressBar_->setFormat(QStringLiteral("正在创建任务…"));
  setTaskStatus(direct
                    ? QStringLiteral("正在创建服务器直存任务（POST /api/download/prepare，"
                                     "save_to_server=true）…")
                    : QStringLiteral("正在创建本机下载任务（POST /api/download/prepare）…"));
  updateUiState();
  client_->prepareDownload(payload, [this, requestEpoch, token, requestId](
                                         const protocol::LogServiceClient::Response& response) {
    if (requestEpoch != epoch_ || token != taskToken_ || taskStage_ != TaskStage::Preparing)
    {
      return;
    }
    handlePrepareResponse(response, requestId);
  });
}

void LogDownloadDialog::handlePrepareResponse(const protocol::LogServiceClient::Response& response,
                                              const QString& requestId)
{
  if (taskStage_ != TaskStage::Preparing)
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
    const bool uncertain = response.networkError || response.timedOut ||
                           response.httpStatus == 429 || response.httpStatus >= 500;
    finishTaskFailure(QStringLiteral("创建下载任务失败：%1").arg(response.error), uncertain);
    return;
  }
  protocol::LogPrepareResult prepared;
  QString parseError;
  if (!protocol::parseLogPrepareResponse(response.document, &prepared, &parseError))
  {
    finishTaskFailure(QStringLiteral("创建下载任务响应格式异常：%1").arg(parseError), false);
    return;
  }
  if (!(reusablePrepare_ && reusableRequestId_ == requestId))
  {
    // 理论上不会发生；防御旧响应覆盖。
    return;
  }
  reusablePrepare_ = false;
  taskId_ = prepared.id;
  taskIsDeferred_ = prepared.deferred;
  fileUrl_ = prepared.hasUrl ? prepared.url : QString();
  if (taskIsDirect_)
  {
    taskStage_ = TaskStage::DirectSaving;
    transferStartedMs_ = QDateTime::currentMSecsSinceEpoch();
    lastProgressUiMs_ = 0;
    if (transferInfoLabel_ != nullptr)
    {
      transferInfoLabel_->clear();
    }
    progressBar_->setRange(0, 0);
    progressBar_->setFormat(QStringLiteral("服务器直存处理中…"));
    setTaskStatus(QStringLiteral("已创建服务器直存任务：%1\n直存不通过 HTTP 取文件（url 可能为 null）；"
                                 "正在轮询状态，直到 state=done 并核对 saved。")
                      .arg(taskId_));
    updateUiState();
    pollStatus();
    return;
  }
  if (!prepared.hasUrl)
  {
    finishTaskFailure(QStringLiteral("任务已创建（id=%1），但响应没有返回可用的文件 url，无法下载到本机。")
                          .arg(taskId_),
                      false);
    return;
  }
  if (!prepared.deferred)
  {
    beginFileTransfer();
    return;
  }
  taskStage_ = TaskStage::Waiting;
  progressBar_->setRange(0, 0);
  progressBar_->setFormat(QStringLiteral("等待服务器准备…"));
  setTaskStatus(QStringLiteral("已创建任务：%1（deferred=true）。\n先查询进度：%2。")
                    .arg(taskId_,
                         protocol::logServiceEntryUsesVehicleLan(connection_->entry())
                             ? QStringLiteral("车端处于 waiting 时要立即请求文件以启动打包")
                             : QStringLiteral("中央普通下载等 ready:true 后立即请求文件，不能等 done")));
  updateUiState();
  pollStatus();
}

void LogDownloadDialog::scheduleStatusPoll(int delayMs)
{
  if (taskStage_ != TaskStage::Waiting && taskStage_ != TaskStage::DirectSaving)
  {
    return;
  }
  statusTimer_->start(delayMs);
}

void LogDownloadDialog::pollStatus()
{
  if (taskStage_ != TaskStage::Waiting && taskStage_ != TaskStage::DirectSaving)
  {
    return;
  }
  if (taskId_.isEmpty() || statusRequestInFlight_)
  {
    return;
  }
  statusTimer_->stop();
  statusRequestInFlight_ = true;
  const quint64 sequence = ++statusRequestSeq_;
  const quint64 requestEpoch = epoch_;
  const quint64 token = taskToken_;
  const QString requestedId = taskId_;
  client_->fetchDownloadStatus(requestedId, [this, requestEpoch, sequence, token, requestedId](
                                                   const protocol::LogServiceClient::Response& response) {
    if (requestEpoch != epoch_ || sequence != statusRequestSeq_ || token != taskToken_ ||
        requestedId != taskId_)
    {
      return;
    }
    statusRequestInFlight_ = false;
    handleStatusResponse(response);
  });
}

void LogDownloadDialog::handleStatusResponse(const protocol::LogServiceClient::Response& response)
{
  if (!response.ok)
  {
    if (response.httpStatus == 401)
    {
      invalidateSession(response.error);
      return;
    }
    const bool retryable = response.networkError || response.timedOut ||
                           response.httpStatus == 429 || response.httpStatus >= 500;
    if (retryable && (taskStage_ == TaskStage::Waiting || taskStage_ == TaskStage::DirectSaving))
    {
      setTaskStatus(QStringLiteral("查询任务进度暂时失败，稍后自动重试：%1").arg(response.error), true);
      scheduleStatusPoll(2000);
      return;
    }
    finishTaskFailure(QStringLiteral("查询下载任务状态失败：%1").arg(response.error), false);
    return;
  }
  protocol::LogTaskStatus status;
  QString parseError;
  if (!protocol::parseLogTaskStatusResponse(response.document, &status, &parseError))
  {
    finishTaskFailure(QStringLiteral("下载任务状态响应格式异常：%1").arg(parseError), false);
    return;
  }

  // 文档要求：先检查失败状态，再决定是否请求文件。
  if (protocol::logTaskStateIsFailure(status.state))
  {
    QString message = status.error.trimmed();
    if (message.isEmpty())
    {
      message = status.state == QStringLiteral("failed")
                    ? QStringLiteral("下载任务失败（state=failed）")
                    : QStringLiteral("下载任务中断（state=%1）").arg(status.state);
    }
    finishTaskFailure(message, false);
    return;
  }

  if (taskIsDirect_)
  {
    if (status.state == QStringLiteral("done"))
    {
      if (!status.hasSaved)
      {
        finishTaskFailure(QStringLiteral("直存任务 state=done，但响应缺少 saved 对象，无法核对结果。"),
                          false);
        return;
      }
      QString savedError;
      if (!protocol::validateLogSavedFile(status.saved, &savedError))
      {
        finishTaskFailure(QStringLiteral("直存任务 state=done，但 saved 信息不完整：%1").arg(savedError),
                          false);
        return;
      }
      finishDirectSuccess(status.saved);
      return;
    }
    const bool readyOnly = status.ready;
    updateTaskProgress(status.progress.sentBytes, status.progress.totalBytes);
    QString text = QStringLiteral("服务器直存任务：%1\nstate=%2 · ready=%3（ready 只表示上传准备就绪，不是完成）")
                       .arg(taskId_, protocol::logTaskStateDisplayName(status.state),
                            readyOnly ? QStringLiteral("true") : QStringLiteral("false"));
    if (!status.progress.phase.isEmpty())
    {
      text += QStringLiteral(" · phase=%1").arg(status.progress.phase);
    }
    if (status.hasError)
    {
      text += QStringLiteral("\n服务器提示：%1").arg(status.error);
    }
    setTaskStatus(text);
    scheduleStatusPoll(kStatusPollMs);
    return;
  }

  if (taskStage_ != TaskStage::Waiting)
  {
    return;
  }
  const bool lan = protocol::logServiceEntryUsesVehicleLan(connection_->entry());
  const bool shouldRequestFile = status.ready || (lan && status.state == QStringLiteral("waiting"));
  if (shouldRequestFile)
  {
    beginFileTransfer();
    return;
  }
  if (status.state == QStringLiteral("done"))
  {
    finishTaskFailure(QStringLiteral("普通下载任务状态已为 done，但本机尚未收到文件（ready 不为 true），"
                                     "不能把 done 当作已下载；请重新开始下载。"),
                      false);
    return;
  }
  progressBar_->setRange(0, 0);
  progressBar_->setFormat(QStringLiteral("等待服务器准备…"));
  QString text = QStringLiteral("任务：%1\n状态：%2 · ready=false").arg(
      taskId_, protocol::logTaskStateDisplayName(status.state));
  if (!status.progress.phase.isEmpty())
  {
    text += QStringLiteral(" · phase=%1").arg(status.progress.phase);
  }
  if (status.hasError)
  {
    text += QStringLiteral("\n服务器提示：%1").arg(status.error);
  }
  setTaskStatus(text);
  scheduleStatusPoll(kStatusPollMs);
}

void LogDownloadDialog::beginFileTransfer()
{
  if (taskStage_ != TaskStage::Waiting && taskStage_ != TaskStage::Preparing)
  {
    return;
  }
  if (fileUrl_.isEmpty())
  {
    finishTaskFailure(QStringLiteral("没有可用的文件 URL，无法发起文件请求。"), false);
    return;
  }
  statusTimer_->stop();
  ++statusRequestSeq_;
  statusRequestInFlight_ = false;
  taskStage_ = TaskStage::Transferring;
  progressBar_->setRange(0, 0);
  progressBar_->setFormat(QStringLiteral("等待文件响应…"));
  expectedTotal_ = -1;
  expectedDigestSha_.clear();
  responseEtag_.clear();
  acceptRangesAfterResponse_.clear();
  canResumeAfterResponse_ = false;
  fileAttempts_ = 0;
  fileError_.clear();
  suggestedName_.clear();
  receivedBytes_ = 0;
  ++resumeToken_;
  resumeScheduled_ = false;
  fileHash_.reset();
  fileHashActive_ = false;
  transferStartedMs_ = QDateTime::currentMSecsSinceEpoch();
  lastProgressUiMs_ = 0;
  if (transferInfoLabel_ != nullptr)
  {
    transferInfoLabel_->clear();
  }

  QString safeId = taskId_;
  safeId.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9_.-]")), QStringLiteral("_"));
  if (safeId.isEmpty())
  {
    safeId = QStringLiteral("task");
  }
  stagingPath_ = QDir(saveDirectory_)
                     .filePath(QStringLiteral(".ant-log-%1.part").arg(safeId));
  QFile::remove(stagingPath_);
  updateUiState();
  startFileRequest(false, 0, QByteArray());
}

void LogDownloadDialog::startFileRequest(bool resume, qint64 offset, const QByteArray& etag)
{
  if (taskStage_ != TaskStage::Transferring || fileUrl_.isEmpty())
  {
    return;
  }
  if (fileAttempts_ >= kMaxFileAttempts)
  {
    finishTaskFailure(QStringLiteral("文件传输连续中断（已尝试 %1 次），已停止续传。请重新开始下载。")
                          .arg(fileAttempts_),
                      false);
    return;
  }
  ++fileAttempts_;
  fileError_.clear();
  responseStarted_ = false;
  responseWritable_ = false;
  responseStatus_ = 0;
  fileIdleTimedOut_ = false;
  QByteArray rangeHeader;
  QByteArray ifRangeHeader;
  if (resume && offset > 0 && !etag.trimmed().isEmpty())
  {
    rangeHeader = QByteArray("bytes ") + QByteArray::number(offset) + QByteArray("-");
    ifRangeHeader = etag;
  }
  QNetworkReply* reply = client_->requestDownloadFile(fileUrl_, rangeHeader, ifRangeHeader);
  if (reply == nullptr)
  {
    finishTaskFailure(QStringLiteral("无法创建文件 GET 请求。"), false);
    return;
  }
  fileReply_ = reply;
  // 30 GB 文件用固定 8 MiB 接收缓冲 + readyRead 持续排空：不把整个响应堆在内存里，
  // 同时背压能限制 Qt 内部 socket 读取速度，内存峰值与文件大小无关。
  reply->setReadBufferSize(8 * 1024 * 1024);
  fileIdleTimer_->start(kFileIdleTimeoutMs);
  if (resume)
  {
    setTaskStatus(QStringLiteral("文件传输中断，本机已保存 %1 字节。\n上次响应同时提供 "
                                 "Accept-Ranges: bytes 与 ETag，正在发送 Range: %2 与 If-Range 续传"
                                 "（第 %3 次文件请求）…")
                      .arg(offset)
                      .arg(QString::fromLatin1(rangeHeader))
                      .arg(fileAttempts_));
  }
  else
  {
    setTaskStatus(QStringLiteral("正在接收文件流（首次请求不带 Range；响应到达后按 Content-Disposition "
                                 "保存并核对 Content-Length / ETag）…"));
  }
  connect(reply, &QNetworkReply::readyRead, this, [this, reply]() {
    if (reply == fileReply_)
    {
      onFileReadyRead(reply);
    }
  });
  connect(reply, &QNetworkReply::finished, this, [this, reply]() {
    if (reply == fileReply_)
    {
      onFileFinished(reply);
    }
    else
    {
      reply->deleteLater();
    }
  });
}

bool LogDownloadDialog::setupFileResponse(QNetworkReply* reply)
{
  if (responseStarted_)
  {
    return responseWritable_;
  }
  responseStarted_ = true;
  responseStatus_ = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
  const int status = responseStatus_;
  if (status != 200 && status != 206)
  {
    responseWritable_ = false;
    return false;
  }
  const QByteArray acceptRanges = reply->rawHeader("Accept-Ranges");
  const QByteArray etag = reply->rawHeader("ETag").trimmed();
  if (status == 200)
  {
    if (partFile_)
    {
      partFile_->close();
      partFile_.reset();
    }
    QFile::remove(stagingPath_);
    partFile_.reset(new QFile(stagingPath_));
    if (!partFile_->open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
      fileError_ = QStringLiteral("无法创建本机临时文件 %1：%2")
                       .arg(QDir::toNativeSeparators(stagingPath_), partFile_->errorString());
      partFile_.reset();
      reply->abort();
      return false;
    }
    receivedBytes_ = 0;
    fileHash_.reset();
    fileHashActive_ = true;
    const QByteArray lengthHeader = reply->rawHeader("Content-Length").trimmed();
    bool lengthOk = false;
    const qint64 length = lengthHeader.toLongLong(&lengthOk);
    expectedTotal_ = (lengthOk && length >= 0) ? length : -1;
    const QString proposed =
        protocol::parseLogContentDispositionFileName(reply->rawHeader("Content-Disposition"));
    if (!proposed.isEmpty())
    {
      suggestedName_ = proposed;
    }
    else if (suggestedName_.isEmpty())
    {
      suggestedName_ = fallbackArchiveName();
    }
    expectedDigestSha_ = protocol::logEtagSha256Candidate(etag);
    responseEtag_ = etag;
    acceptRangesAfterResponse_ = acceptRanges;
    canResumeAfterResponse_ = protocol::logCanAttemptResume(acceptRanges, etag);
    responseWritable_ = true;
    return true;
  }

  // 206：只有上一响应满足续传条件时调用方才会发 Range。必须核对起点后才追加。
  qint64 start = -1;
  qint64 end = -1;
  qint64 total = -1;
  if (receivedBytes_ <= 0 || stagingPath_.isEmpty() || !QFileInfo::exists(stagingPath_))
  {
    fileError_ = QStringLiteral("收到 HTTP 206，但本机没有可续传的临时文件");
    reply->abort();
    return false;
  }
  if (!fileHashActive_)
  {
    fileError_ = QStringLiteral("HTTP 206 续传时缺少与已写入字节匹配的 SHA-256 状态");
    reply->abort();
    return false;
  }
  if (!protocol::parseLogContentRange(reply->rawHeader("Content-Range"), &start, &end, &total))
  {
    fileError_ = QStringLiteral("HTTP 206 的 Content-Range 无效，无法确认追加起点");
    reply->abort();
    return false;
  }
  if (start != receivedBytes_)
  {
    fileError_ = QStringLiteral("HTTP 206 的 Content-Range 起点 %1 与本机已写入偏移 %2 不一致")
                     .arg(start)
                     .arg(receivedBytes_);
    reply->abort();
    return false;
  }
  if (expectedTotal_ >= 0 && total >= 0 && total != expectedTotal_)
  {
    fileError_ = QStringLiteral("HTTP 206 的 Content-Range 总长 %1 与首次 Content-Length %2 不一致")
                     .arg(total)
                     .arg(expectedTotal_);
    reply->abort();
    return false;
  }
  if (expectedTotal_ < 0 && total >= 0)
  {
    expectedTotal_ = total;
  }
  partFile_.reset(new QFile(stagingPath_));
  if (!partFile_->open(QIODevice::WriteOnly | QIODevice::Append))
  {
    fileError_ = QStringLiteral("无法打开本机临时文件续传：%1").arg(partFile_->errorString());
    partFile_.reset();
    reply->abort();
    return false;
  }
  if (partFile_->size() != receivedBytes_)
  {
    fileError_ = QStringLiteral("本机临时文件大小（%1）与续传偏移（%2）不一致")
                     .arg(partFile_->size())
                     .arg(receivedBytes_);
    partFile_->close();
    partFile_.reset();
    reply->abort();
    return false;
  }
  if (!etag.isEmpty())
  {
    const QString candidate = protocol::logEtagSha256Candidate(etag);
    if (!expectedDigestSha_.isEmpty() && !candidate.isEmpty() &&
        candidate != expectedDigestSha_)
    {
      fileError_ = QStringLiteral("HTTP 206 响应的 ETag 摘要与首次响应不一致");
      partFile_->close();
      partFile_.reset();
      reply->abort();
      return false;
    }
    if (!candidate.isEmpty())
    {
      expectedDigestSha_ = candidate;
    }
    responseEtag_ = etag;
  }
  const QString proposed =
      protocol::parseLogContentDispositionFileName(reply->rawHeader("Content-Disposition"));
  if (suggestedName_.isEmpty() && !proposed.isEmpty())
  {
    suggestedName_ = proposed;
  }
  acceptRangesAfterResponse_ = acceptRanges;
  canResumeAfterResponse_ = protocol::logCanAttemptResume(acceptRanges, etag);
  responseWritable_ = true;
  return true;
}

void LogDownloadDialog::onFileReadyRead(QNetworkReply* reply)
{
  if (reply != fileReply_)
  {
    return;
  }
  fileIdleTimer_->start(kFileIdleTimeoutMs);
  if (!responseStarted_)
  {
    if (!setupFileResponse(reply))
    {
      if (!fileError_.isEmpty())
      {
        reply->abort();
      }
      return;
    }
  }
  if (!responseWritable_)
  {
    return;
  }
  const QByteArray chunk = reply->readAll();
  if (chunk.isEmpty())
  {
    return;
  }
  const qint64 written = partFile_->write(chunk);
  if (written != chunk.size())
  {
    fileError_ = QStringLiteral("写入本机临时文件失败：%1").arg(partFile_->errorString());
    reply->abort();
    return;
  }
  fileHash_.addData(chunk);
  receivedBytes_ += written;
  updateTaskProgress(receivedBytes_, expectedTotal_);
}

void LogDownloadDialog::onFileFinished(QNetworkReply* reply)
{
  if (reply != fileReply_)
  {
    reply->deleteLater();
    return;
  }
  fileIdleTimer_->stop();
  fileReply_ = nullptr;
  if (!responseStarted_)
  {
    setupFileResponse(reply);
  }
  if (responseWritable_ && partFile_)
  {
    const QByteArray rest = reply->readAll();
    if (!rest.isEmpty() && fileError_.isEmpty())
    {
      const qint64 written = partFile_->write(rest);
      if (written != rest.size())
      {
        fileError_ = QStringLiteral("写入本机临时文件失败：%1").arg(partFile_->errorString());
      }
      else
      {
        fileHash_.addData(rest);
        receivedBytes_ += written;
      }
    }
  }
  if (partFile_)
  {
    if (fileError_.isEmpty())
    {
      partFile_->flush();
    }
    partFile_->close();
    partFile_.reset();
  }
  const bool timedOut = fileIdleTimedOut_;
  const int status = responseStatus_;
  const bool networkFailure = reply->error() != QNetworkReply::NoError;
  const QString networkErrorText = reply->errorString();
  QByteArray errorBody;
  if (status != 200 && status != 206)
  {
    errorBody = reply->readAll();
  }
  reply->deleteLater();

  if (!fileError_.isEmpty())
  {
    finishTaskFailure(QStringLiteral("接收文件失败：%1").arg(fileError_), false);
    return;
  }

  if (status != 200 && status != 206)
  {
    if (status == 401)
    {
      invalidateSession(describeStatusCode(status, errorBody));
      return;
    }
    if (status == 0)
    {
      const QString why = timedOut ? QStringLiteral("90 秒没有收到任何响应数据") : networkErrorText;
      if (receivedBytes_ > 0 && canResumeAfterResponse_ && !responseEtag_.isEmpty())
      {
        maybeScheduleResume(why);
      }
      else
      {
        finishTaskFailure(QStringLiteral("请求文件失败：%1").arg(why), false);
      }
      return;
    }
    finishTaskFailure(describeTransferFailure(status, errorBody), false);
    return;
  }

  if (expectedTotal_ >= 0 && receivedBytes_ == expectedTotal_)
  {
    finalizeLocalFile();
    return;
  }
  if (expectedTotal_ >= 0 && receivedBytes_ > expectedTotal_)
  {
    finishTaskFailure(QStringLiteral("下载字节数超过 Content-Length：已收到 %1，响应声明 %2。")
                          .arg(receivedBytes_)
                          .arg(expectedTotal_),
                      false);
    return;
  }

  QString why;
  if (timedOut)
  {
    why = QStringLiteral("90 秒没有收到新数据");
  }
  else if (networkFailure)
  {
    why = networkErrorText;
  }
  else
  {
    why = QStringLiteral("响应在达到 Content-Length 前结束");
  }
  if (expectedTotal_ < 0 && !networkFailure && !timedOut)
  {
    finishTaskFailure(QStringLiteral("文件响应缺少 Content-Length，无法核对下载完整性。"
                                     "已收到 %1 字节，未标记为完成。")
                          .arg(receivedBytes_),
                      false);
    return;
  }
  if (receivedBytes_ > 0 && canResumeAfterResponse_ && !responseEtag_.isEmpty() &&
      !responseEtag_.trimmed().isEmpty())
  {
    maybeScheduleResume(why);
    return;
  }
  finishTaskFailure(QStringLiteral("文件传输未完成（%1）：已收到 %2%3 字节。"
                                   "服务器没有同时提供上一次响应的 Accept-Ranges: bytes 与 ETag，"
                                   "按接口规则不能续传；请重新开始下载。")
                        .arg(why)
                        .arg(receivedBytes_)
                        .arg(expectedTotal_ >= 0 ? QStringLiteral(" / %1").arg(expectedTotal_)
                                                 : QString()),
                    false);
}

void LogDownloadDialog::maybeScheduleResume(const QString& why)
{
  if (taskStage_ != TaskStage::Transferring)
  {
    return;
  }
  if (!canResumeAfterResponse_ || responseEtag_.trimmed().isEmpty() || receivedBytes_ <= 0)
  {
    finishTaskFailure(QStringLiteral("文件传输中断（%1）：已收到 %2 字节，但无法满足续传条件。")
                          .arg(why)
                          .arg(receivedBytes_),
                      false);
    return;
  }
  if (fileAttempts_ >= kMaxFileAttempts)
  {
    finishTaskFailure(QStringLiteral("文件传输中断（%1），已尝试 %2 次仍失败，已停止自动续传。"
                                     "请重新开始下载。")
                          .arg(why)
                          .arg(fileAttempts_),
                      false);
    return;
  }
  resumeScheduled_ = true;
  const quint64 token = ++resumeToken_;
  const qint64 offset = receivedBytes_;
  const QByteArray etag = responseEtag_;
  setTaskStatus(QStringLiteral("文件传输中断（%1）。\n上次响应同时提供 Accept-Ranges: bytes 与 ETag，"
                               "本机已保存 %2 字节，约 0.6 秒后发送 Range: bytes=%2-、If-Range 续传"
                               "（下一次为第 %3 次文件请求）…")
                    .arg(why)
                    .arg(offset)
                    .arg(fileAttempts_ + 1));
  QTimer::singleShot(600, this, [this, token, offset, etag]() {
    if (token != resumeToken_ || taskStage_ != TaskStage::Transferring || !resumeScheduled_)
    {
      return;
    }
    resumeScheduled_ = false;
    startFileRequest(true, offset, etag);
  });
}

void LogDownloadDialog::finalizeLocalFile()
{
  if (stagingPath_.isEmpty() || !QFileInfo::exists(stagingPath_))
  {
    finishTaskFailure(QStringLiteral("临时下载文件不存在，无法完成校验。"), false);
    return;
  }
  const qint64 actualBytes = QFileInfo(stagingPath_).size();
  if (!fileHashActive_ || actualBytes != receivedBytes_ || expectedTotal_ < 0 ||
      receivedBytes_ != expectedTotal_)
  {
    finishTaskFailure(QStringLiteral("下载完整性状态不一致：Content-Length=%1，已接收=%2，"
                                     "临时文件大小=%3；未标记为完成。")
                          .arg(expectedTotal_)
                          .arg(receivedBytes_)
                          .arg(actualBytes),
                      false);
    return;
  }
  // 传输时逐块 addData 到同一个 QCryptographicHash；这里只取摘要，不再二次读取
  // 整个临时文件。30 GB 文件因此只顺序写盘一遍，完成校验不需要再等几分钟磁盘读取。
  const QString actualSha = QString::fromLatin1(fileHash_.result().toHex());
  if (!expectedDigestSha_.isEmpty() &&
      actualSha.compare(expectedDigestSha_, Qt::CaseInsensitive) != 0)
  {
    finishTaskFailure(QStringLiteral("文件 SHA-256 与响应 ETag 不一致，未保存为完成文件。\n"
                                     "ETag 摘要：%1\n本机 SHA-256：%2\n已收到 %3 字节。")
                          .arg(expectedDigestSha_, actualSha)
                          .arg(actualBytes),
                      false);
    return;
  }
  const QString proposedName =
      suggestedName_.isEmpty() ? fallbackArchiveName() : suggestedName_;
  const QString target = protocol::uniqueLogDownloadPath(saveDirectory_, proposedName);
  if (!QFile::rename(stagingPath_, target))
  {
    // 跨卷/杀毒软件占用等场景 rename 可能失败；退化为复制后删除临时文件。
    if (!QFile::copy(stagingPath_, target))
    {
      const QString preservedPath = stagingPath_;
      stagingPath_.clear();
      finishTaskFailure(QStringLiteral("下载与校验已完成，但无法保存到目标路径：%1\n"
                                       "已校验的临时文件仍保留在：%2。请检查目录权限或磁盘空间后手动移入。")
                            .arg(QDir::toNativeSeparators(target),
                                 QDir::toNativeSeparators(preservedPath)),
                        false);
      return;
    }
    QFile::remove(stagingPath_);
  }
  stagingPath_.clear();
  QSettings settings;
  settings.setValue(QStringLiteral("logService/lastDownloadDirectory"), saveDirectory_);
  QString etagNote;
  if (!expectedDigestSha_.isEmpty())
  {
    etagNote = QStringLiteral("已与响应 ETag 的 SHA-256 摘要比对一致。");
  }
  else if (!responseEtag_.isEmpty())
  {
    etagNote = QStringLiteral("响应 ETag 不是 64 位 SHA-256 摘要格式，未做摘要比对（字节数已核对）。");
  }
  else
  {
    etagNote = QStringLiteral("响应未提供 ETag，仅计算并记录本机 SHA-256（字节数已核对）。");
  }
  finishLocalSuccess(target, actualBytes, actualSha, etagNote);
}

void LogDownloadDialog::finishLocalSuccess(const QString& path, qint64 bytes,
                                           const QString& sha256, const QString& etagNote)
{
  taskStage_ = TaskStage::Succeeded;
  ++resumeToken_;
  ++taskToken_;
  statusTimer_->stop();
  lastLocalPath_ = path;
  setTaskStatus(QStringLiteral("下载完成，已保存到本机：\n%1\n大小：%2 字节（已核对 Content-Length）\n"
                               "SHA-256：%3\n%4")
                    .arg(QDir::toNativeSeparators(path))
                    .arg(bytes)
                    .arg(sha256, etagNote));
  progressBar_->setRange(0, 1000);
  progressBar_->setValue(1000);
  progressBar_->setFormat(QStringLiteral("下载完成"));
  if (transferInfoLabel_ != nullptr)
  {
    QString detail = QStringLiteral("已下载 %1").arg(formatBytes(bytes));
    if (transferStartedMs_ > 0)
    {
      const qint64 elapsedMs = qMax<qint64>(1, QDateTime::currentMSecsSinceEpoch() -
                                                   transferStartedMs_);
      detail += QStringLiteral(" · 用时 %1 · 平均 %2/s")
                    .arg(formatDuration(qRound64(static_cast<double>(elapsedMs) / 1000.0)),
                         formatBytes(static_cast<qint64>(static_cast<double>(bytes) * 1000.0 /
                                                         static_cast<double>(elapsedMs))));
    }
    transferInfoLabel_->setText(detail);
  }
  updateUiState();
}

void LogDownloadDialog::finishDirectSuccess(const protocol::LogSavedFile& saved)
{
  taskStage_ = TaskStage::Succeeded;
  ++resumeToken_;
  ++taskToken_;
  statusTimer_->stop();
  setTaskStatus(QStringLiteral("服务器直存完成（state=done）。\n"
                               "未通过 HTTP 下载：直存任务不能从 url 取文件（url 为 null）。\n"
                               "已核对接口返回的 saved 三字段：\n"
                               "saved.path：%1\nsaved.bytes：%2 字节\nsaved.sha256：%3\n"
                               "文件保存在中央服务器，saved.path 是服务器本地路径，不能当作 HTTP 链接。")
                    .arg(saved.path)
                    .arg(saved.bytes)
                    .arg(saved.sha256));
  progressBar_->setRange(0, 1000);
  progressBar_->setValue(1000);
  progressBar_->setFormat(QStringLiteral("服务器直存完成"));
  if (transferInfoLabel_ != nullptr)
  {
    transferInfoLabel_->setText(QStringLiteral("服务器直存完成 · saved.bytes=%1")
                                    .arg(formatBytes(saved.bytes)));
  }
  updateUiState();
}

void LogDownloadDialog::finishTaskFailure(const QString& message,
                                          bool allowPreparedRequestReuse)
{
  statusTimer_->stop();
  fileIdleTimer_->stop();
  ++resumeToken_;
  ++taskToken_;
  ++statusRequestSeq_;
  statusRequestInFlight_ = false;
  resumeScheduled_ = false;
  if (fileReply_ != nullptr)
  {
    QNetworkReply* reply = fileReply_;
    fileReply_ = nullptr;
    reply->disconnect(this);
    reply->abort();
    reply->deleteLater();
  }
  if (partFile_)
  {
    partFile_->close();
    partFile_.reset();
  }
  if (!stagingPath_.isEmpty())
  {
    QFile::remove(stagingPath_);
    stagingPath_.clear();
  }
  if (!allowPreparedRequestReuse)
  {
    reusablePrepare_ = false;
    reusableRequestId_.clear();
    reusableFingerprint_.clear();
  }
  taskStage_ = TaskStage::Failed;
  taskId_.clear();
  fileUrl_.clear();
  taskIsDirect_ = false;
  setTaskStatus(QStringLiteral("下载失败：%1").arg(message), true);
  if (transferInfoLabel_ != nullptr)
  {
    transferInfoLabel_->setText(receivedBytes_ > 0
                                    ? QStringLiteral("已接收 %1 · 未完成").arg(formatBytes(receivedBytes_))
                                    : QString());
  }
  progressBar_->setRange(0, 1000);
  progressBar_->setValue(0);
  progressBar_->setFormat(QStringLiteral("未完成"));
  updateUiState();
}

void LogDownloadDialog::cancelDownload()
{
  if (!taskActive() || taskId_.isEmpty() || taskStage_ == TaskStage::Cancelling)
  {
    return;
  }
  const QString requestedId = taskId_;
  taskStage_ = TaskStage::Cancelling;
  statusTimer_->stop();
  fileIdleTimer_->stop();
  ++resumeToken_;
  ++statusRequestSeq_;
  statusRequestInFlight_ = false;
  resumeScheduled_ = false;
  if (fileReply_ != nullptr)
  {
    QNetworkReply* reply = fileReply_;
    fileReply_ = nullptr;
    reply->disconnect(this);
    reply->abort();
    reply->deleteLater();
  }
  if (partFile_)
  {
    partFile_->flush();
    partFile_->close();
    partFile_.reset();
  }
  setTaskStatus(QStringLiteral("正在请求服务器取消任务 %1（POST /api/download/cancel/{id}）…")
                    .arg(requestedId));
  progressBar_->setRange(0, 0);
  progressBar_->setFormat(QStringLiteral("正在取消…"));
  updateUiState();
  const quint64 requestEpoch = epoch_;
  client_->cancelDownload(requestedId, [this, requestEpoch, requestedId](
                                            const protocol::LogServiceClient::Response& response) {
    if (requestEpoch != epoch_ || taskStage_ != TaskStage::Cancelling || taskId_ != requestedId)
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
      finishTaskFailure(QStringLiteral("取消任务失败：%1。服务器任务可能仍在处理，请稍后重新下载前确认。")
                            .arg(response.error),
                        false);
      return;
    }
    bool ok = false;
    if (response.document.isObject())
    {
      ok = response.document.object().value(QStringLiteral("ok")).toBool(false);
    }
    if (!ok)
    {
      finishTaskFailure(QStringLiteral("取消任务响应未返回 ok:true。"), false);
      return;
    }
    cleanupPartFile();
    taskStage_ = TaskStage::Cancelled;
    taskId_.clear();
    fileUrl_.clear();
    taskIsDirect_ = false;
    reusablePrepare_ = false;
    reusableRequestId_.clear();
    reusableFingerprint_.clear();
    setTaskStatus(QStringLiteral("下载已取消（服务器返回 ok:true）。取消操作不会删除已经直存完成的文件。"
                                 "重新下载时会使用新的 request_id 创建任务。"));
    progressBar_->setRange(0, 1000);
    progressBar_->setValue(0);
    progressBar_->setFormat(QStringLiteral("已取消"));
    if (transferInfoLabel_ != nullptr)
    {
      transferInfoLabel_->clear();
    }
    updateUiState();
  });
}

QString LogDownloadDialog::describeStatusCode(int status, const QByteArray& body) const
{
  const QJsonDocument document = QJsonDocument::fromJson(body);
  const QString serverError = protocol::extractLogServiceError(document);
  QString text;
  switch (status)
  {
    case 400:
      text = QStringLiteral("文件请求参数被拒绝（HTTP 400）");
      break;
    case 401:
      text = QStringLiteral("登录会话无效或已过期（HTTP 401）");
      break;
    case 403:
      text = QStringLiteral("没有权限读取该车辆的文件（HTTP 403）");
      break;
    case 404:
      text = QStringLiteral("文件地址或任务票据已失效（HTTP 404）");
      break;
    case 416:
      text = QStringLiteral("续传范围不被接受（HTTP 416）");
      break;
    case 429:
      text = QStringLiteral("并发已满或请求过多（HTTP 429）");
      break;
    default:
      text = QStringLiteral("文件请求失败（HTTP %1）").arg(status);
      break;
  }
  if (!serverError.trimmed().isEmpty())
  {
    text += QStringLiteral("：") + serverError.trimmed();
  }
  return text;
}

QString LogDownloadDialog::describeTransferFailure(int status, const QByteArray& body) const
{
  QString text = describeStatusCode(status, body);
  if (status == 404)
  {
    text += QStringLiteral("。票据或临时文件失效时请重新开始下载以新建任务。");
  }
  else if (status == 416)
  {
    text += QStringLiteral("。请核对本机已保存偏移与文件总长；重新开始下载会新建任务并从头接收。");
  }
  return text;
}

}  // namespace ui
}  // namespace ant_ui

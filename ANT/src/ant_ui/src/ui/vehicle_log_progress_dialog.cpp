#include "ant_ui/ui/vehicle_log_progress_dialog.h"

#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include <cmath>
#include <limits>

#include "ant_ui/ui/ant_button.h"
#include "ant_ui/ui/material_progress_bar.h"

namespace ant_ui
{
namespace ui
{
namespace
{

const QString kDash = QStringLiteral("—");

QString dataSize(qint64 bytes)
{
  return QLocale().formattedDataSize(bytes, 2);
}

QString timeLeft(double seconds)
{
  if (!std::isfinite(seconds) || seconds <= 0 ||
      seconds >= double(std::numeric_limits<qint64>::max()))
  {
    return kDash;
  }
  const qint64 remaining = static_cast<qint64>(std::ceil(seconds));
  if (remaining >= 3600)
  {
    return QStringLiteral("%1 小时 %2 分钟").arg(remaining / 3600).arg((remaining % 3600) / 60);
  }
  if (remaining >= 60)
  {
    return QStringLiteral("%1 分钟 %2 秒").arg(remaining / 60).arg(remaining % 60);
  }
  return QStringLiteral("%1 秒").arg(remaining);
}

QFrame* separator(QWidget* parent, bool vertical)
{
  auto* frame = new QFrame(parent);
  frame->setStyleSheet(QStringLiteral("background:#dce6f0; border:none;"));
  if (vertical)
  {
    frame->setFixedWidth(1);
  }
  else
  {
    frame->setFixedHeight(1);
  }
  return frame;
}

QLabel* addMetric(QHBoxLayout* row, QWidget* card, const QString& title,
                  const QString& name, int stretch)
{
  auto* column = new QVBoxLayout;
  column->setSpacing(5);
  auto* caption = new QLabel(title, card);
  caption->setStyleSheet(QStringLiteral("color:#526980;"));
  column->addWidget(caption);
  auto* value = new QLabel(kDash, card);
  value->setObjectName(name);
  auto font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
  font.setPointSize(12);
  font.setBold(true);
  value->setFont(font);
  value->setAccessibleName(title);
  value->setStyleSheet(QStringLiteral("color:#142a42;"));
  value->setTextInteractionFlags(Qt::TextSelectableByMouse);
  column->addWidget(value);
  row->addLayout(column, stretch);
  return value;
}

}  // namespace

VehicleLogProgressDialog::VehicleLogProgressDialog(QWidget* parent) : QDialog(parent)
{
  setObjectName(QStringLiteral("vehicleLogReceiveProgress"));
  setWindowTitle(QStringLiteral("接收车体日志"));
  setWindowModality(Qt::NonModal);
  // The operation log can reopen this task, including its final result.
  setAttribute(Qt::WA_DeleteOnClose, false);
  setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);
  setMinimumWidth(650);
  resize(810, 270);

  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(8, 8, 8, 8);
  auto* card = new QFrame(this);
  card->setObjectName(QStringLiteral("vehicleLogTaskCard"));
  card->setStyleSheet(QStringLiteral(
      "QFrame#vehicleLogTaskCard { background:#ffffff; border:1px solid #d9e5f1; border-radius:14px; }"));
  root->addWidget(card);
  auto* content = new QVBoxLayout(card);
  content->setContentsMargins(22, 18, 22, 16);
  content->setSpacing(14);

  auto* heading = new QHBoxLayout;
  auto* title = new QLabel(QStringLiteral("接收车体日志"), card);
  title->setStyleSheet(QStringLiteral("color:#12283e; font-size:20px; font-weight:700;"));
  heading->addWidget(title, 1);
  status_ = new QLabel(card);
  status_->setObjectName(QStringLiteral("vehicleLogTaskStatus"));
  status_->setAlignment(Qt::AlignCenter);
  heading->addWidget(status_);
  content->addLayout(heading);

  const std::array<QString, 4> labels{QStringLiteral("准备"), QStringLiteral("传输"),
                                      QStringLiteral("校验并保存"), QStringLiteral("完成")};
  auto* stageRow = new QHBoxLayout;
  stageRow->setSpacing(8);
  for (std::size_t index = 0; index < labels.size(); ++index)
  {
    auto* step = new QHBoxLayout;
    step->setSpacing(5);
    auto* halo = new QFrame(card);
    halo->setFixedSize(16, 16);
    auto* dot = new QFrame(halo);
    dot->setGeometry(3, 3, 10, 10);
    auto* label = new QLabel(labels[index], card);
    halos_[index] = halo;
    dots_[index] = dot;
    steps_[index] = label;
    step->addWidget(halo, 0, Qt::AlignVCenter);
    step->addWidget(label);
    if (index + 1 < labels.size())
    {
      step->addSpacing(3);
      step->addWidget(separator(card, false), 1, Qt::AlignVCenter);
    }
    else
    {
      step->addStretch(1);
    }
    stageRow->addLayout(step, 1);
  }
  content->addLayout(stageRow);

  progress_ = new MaterialProgressBar(card);
  progress_->setObjectName(QStringLiteral("vehicleLogWrittenProgress"));
  progress_->setAccessibleName(QStringLiteral("车体日志接收进度"));
  progress_->setGradientColors(QColor(QStringLiteral("#e7eef7")), QColor(QStringLiteral("#1d55d8")),
                               QColor(QStringLiteral("#5887ef")));
  content->addWidget(progress_);

  auto* metrics = new QHBoxLayout;
  metrics->setSpacing(13);
  written_ = addMetric(metrics, card, QStringLiteral("已写入 / 总大小"),
                       QStringLiteral("vehicleLogWritten"), 4);
  metrics->addWidget(separator(card, true));
  speed_ = addMetric(metrics, card, QStringLiteral("传输速度"),
                     QStringLiteral("vehicleLogSpeed"), 3);
  metrics->addWidget(separator(card, true));
  remaining_ = addMetric(metrics, card, QStringLiteral("预计剩余"),
                         QStringLiteral("vehicleLogRemaining"), 3);
  written_->setText(QStringLiteral("0 B / %1").arg(kDash));
  content->addLayout(metrics);

  content->addWidget(separator(card, false));
  auto* footer = new QHBoxLayout;
  footer->setSpacing(9);
  detail_ = new QLabel(card);
  detail_->setObjectName(QStringLiteral("vehicleLogTaskDetail"));
  detail_->setTextFormat(Qt::PlainText);
  detail_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  detail_->setWordWrap(true);
  detail_->setStyleSheet(QStringLiteral("color:#526980;"));
  footer->addWidget(detail_, 1);

  cancel_ = new AntButton(QStringLiteral("取消任务"), card);
  cancel_->setObjectName(QStringLiteral("vehicleLogCancel"));
  open_ = new AntButton(QStringLiteral("打开所在位置"), card);
  open_->setObjectName(QStringLiteral("vehicleLogOpenLocation"));
  open_->setVariant(AntButton::Variant::Primary);
  close_ = new AntButton(QStringLiteral("关闭"), card);
  close_->setObjectName(QStringLiteral("vehicleLogClose"));
  for (auto* button : {cancel_, open_, close_})
  {
    button->setAutoDefault(false);
    button->setMinimumHeight(36);
    footer->addWidget(button);
  }
  content->addLayout(footer);

  inactivity_ = new QTimer(this);
  inactivity_->setSingleShot(true);
  inactivity_->setInterval(3000);
  connect(inactivity_, &QTimer::timeout, this, [this] {
    speed_->setText(kDash);
    remaining_->setText(kDash);
    detail_->setText(QStringLiteral("正在等待车体发送数据…"));
    emit summaryChanged();
  });
  connect(cancel_, &AntButton::clicked, this, &VehicleLogProgressDialog::requestCancel);
  connect(close_, &AntButton::clicked, this, &QWidget::hide);
  connect(open_, &AntButton::clicked, this, [this] {
    const QString directory = QFileInfo(savedPath_).absolutePath();
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(directory)))
    {
      detail_->setText(QStringLiteral("无法打开所在位置\n%1").arg(QDir::toNativeSeparators(savedPath_)));
    }
  });

  setPhase(Phase::Preparing, QStringLiteral("正在准备日志快照并检查本机保存空间。"));
}

bool VehicleLogProgressDialog::isActive() const
{
  return phase_ == Phase::Preparing || phase_ == Phase::Transferring ||
         phase_ == Phase::Saving || phase_ == Phase::Cancelling;
}

void VehicleLogProgressDialog::setProgress(qint64 written, qint64 total, double bytesPerSecond)
{
  if (!isActive() || phase_ == Phase::Cancelling || phase_ == Phase::Saving) return;

  written_->setText(QStringLiteral("%1 / %2").arg(dataSize(written), dataSize(total)));
  if (written == total)
  {
    setPhase(Phase::Saving, QStringLiteral("正在核对已写入大小并完成本机保存。"));
    return;
  }

  if (phase_ != Phase::Transferring)
  {
    setPhase(Phase::Transferring);
  }
#if defined(ANT_UI_DEPLOY_PAGE)
  detail_->setText(QStringLiteral("关闭窗口后继续接收，可在「操作日志」查看进度。"));
#else
  detail_->setText(QStringLiteral("正在通过车体文件通道接收日志。"));
#endif
  percent_ = qMin(99, qRound(100.0 * written / total));
  // The receiver already throttles updates. Keep both progress bars on the same sample.
  progress_->setValue(percent_);
  const bool hasSpeed = std::isfinite(bytesPerSecond) && bytesPerSecond > 0;
  speed_->setText(hasSpeed ? QStringLiteral("%1 MiB/s").arg(bytesPerSecond / (1024.0 * 1024.0), 0, 'f', 1)
                           : kDash);
  remaining_->setText(hasSpeed ? timeLeft((total - written) / bytesPerSecond) : kDash);
  inactivity_->start();
  emit summaryChanged();
}

void VehicleLogProgressDialog::setFinished(const QString& path, const QString& error)
{
  if (!path.isEmpty())
  {
    savedPath_ = path;
    setPhase(Phase::Completed, QStringLiteral("已保存到 %1").arg(QDir::toNativeSeparators(path)));
  }
  else if (error.isEmpty())
  {
    setPhase(Phase::Cancelled, QStringLiteral("已清理本次接收的临时文件。"));
  }
  else
  {
    setPhase(Phase::Failed, error);
  }
}

void VehicleLogProgressDialog::setPhase(Phase phase, const QString& detail)
{
  phase_ = phase;
  QString status;
  QString background = QStringLiteral("#eaf1ff");
  QString foreground = QStringLiteral("#1d4fb6");
  switch (phase)
  {
    case Phase::Preparing:
      status = QStringLiteral("准备中");
      break;
    case Phase::Transferring:
      step_ = 1;
      status = QStringLiteral("传输中");
      break;
    case Phase::Saving:
      step_ = 2;
      status = QStringLiteral("校验中");
      break;
    case Phase::Completed:
      step_ = 3;
      status = QStringLiteral("已完成");
      background = QStringLiteral("#e5f5ee");
      foreground = QStringLiteral("#1c775e");
      break;
    case Phase::Cancelling:
      status = QStringLiteral("取消中");
      background = QStringLiteral("#fff1df");
      foreground = QStringLiteral("#8b4d12");
      break;
    case Phase::Cancelled:
      status = QStringLiteral("已取消");
      background = QStringLiteral("#edf2f8");
      foreground = QStringLiteral("#526980");
      break;
    case Phase::Failed:
      status = QStringLiteral("接收失败");
      background = QStringLiteral("#fff0ee");
      foreground = QStringLiteral("#a22d24");
      break;
  }

  status_->setText(status);
  status_->setStyleSheet(QStringLiteral(
      "background:%1; color:%2; border-radius:14px; padding:5px 11px; font-weight:600;")
                             .arg(background, foreground));
  if (!detail.isEmpty()) detail_->setText(detail);
  for (std::size_t index = 0; index < steps_.size(); ++index)
  {
    const bool done = phase == Phase::Completed || static_cast<int>(index) < step_;
    const bool current = !done && static_cast<int>(index) == step_;
    const QString dotColor = done ? QStringLiteral("#279073") : current ? foreground
                                                                      : QStringLiteral("#a4b6c9");
    halos_[index]->setStyleSheet(current
        ? QStringLiteral("background:%1; border-radius:8px;").arg(background)
        : QStringLiteral("background:transparent;"));
    dots_[index]->setStyleSheet(QStringLiteral("background:%1; border:1px solid %2; border-radius:5px;")
                              .arg(done || current ? dotColor : QStringLiteral("#ffffff"), dotColor));
    steps_[index]->setStyleSheet(current ? QStringLiteral("color:%1; font-weight:700;").arg(foreground)
                                        : QStringLiteral("color:#526980;"));
  }

  if (phase != Phase::Transferring)
  {
    inactivity_->stop();
    speed_->setText(kDash);
    remaining_->setText(kDash);
  }
  progress_->setIndeterminate(phase == Phase::Preparing || phase == Phase::Saving);
  if (phase == Phase::Completed) percent_ = 100;
  if (!isActive()) progress_->setValue(percent_);
  cancel_->setVisible(isActive());
  cancel_->setEnabled(phase != Phase::Cancelling);
  open_->setVisible(phase == Phase::Completed);
  close_->setText(isActive() ? QStringLiteral("转入后台") : QStringLiteral("关闭"));
  emit summaryChanged();
}

void VehicleLogProgressDialog::requestCancel()
{
  if (!isActive() || phase_ == Phase::Cancelling) return;
  setPhase(Phase::Cancelling, QStringLiteral("正在取消任务并清理临时文件…"));
  emit cancelRequested();
}

void VehicleLogProgressDialog::showDetails()
{
  showNormal();
  raise();
  activateWindow();
}

QWidget* VehicleLogProgressDialog::createSummary(QWidget* parent, const QString& source)
{
  auto* card = new QFrame(parent);
  card->setObjectName(QStringLiteral("vehicleLogSummary"));
  card->setStyleSheet(QStringLiteral(
      "QFrame#vehicleLogSummary { background:#f5f9ff; border:1px solid #d9e5f1; border-radius:10px; }"));
  auto* row = new QHBoxLayout(card);
  row->setContentsMargins(14, 10, 14, 10);
  row->setSpacing(10);
  auto* column = new QVBoxLayout;
  column->setSpacing(6);
  auto* header = new QHBoxLayout;
  auto* title = new QLabel(QStringLiteral("接收车体日志"), card);
  title->setStyleSheet(QStringLiteral("font-weight:600; color:#142a42;"));
  header->addWidget(title);
  auto* name = new QLabel(card);
  name->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  name->setTextFormat(Qt::PlainText);
  name->setText(QFileInfo(source).fileName());
  name->setToolTip(source);
  header->addWidget(name, 1);
  auto* state = new QLabel(card);
  state->setObjectName(QStringLiteral("vehicleLogSummaryStatus"));
  header->addWidget(state);
  column->addLayout(header);
  auto* bar = new MaterialProgressBar(card);
  bar->setObjectName(QStringLiteral("vehicleLogSummaryProgress"));
  bar->setAccessibleName(QStringLiteral("车体日志接收进度"));
  bar->setGradientColors(QColor("#e1eaf6"), QColor("#1d55d8"), QColor("#5887ef"));
  column->addWidget(bar);
  auto* metrics = new QLabel(card);
  metrics->setObjectName(QStringLiteral("vehicleLogSummaryMetrics"));
  metrics->setWordWrap(true);
  metrics->setTextFormat(Qt::PlainText);
  column->addWidget(metrics);
  row->addLayout(column, 1);
  auto* details = new AntButton(QStringLiteral("查看详情"), card);
  details->setObjectName(QStringLiteral("vehicleLogSummaryDetails"));
  auto* cancel = new AntButton(QStringLiteral("取消任务"), card);
  cancel->setObjectName(QStringLiteral("vehicleLogSummaryCancel"));
  row->addWidget(details);
  row->addWidget(cancel);
  connect(details, &AntButton::clicked, this, &VehicleLogProgressDialog::showDetails);
  connect(cancel, &AntButton::clicked, this, &VehicleLogProgressDialog::requestCancel);
  connect(this, &QObject::destroyed, card, &QObject::deleteLater);

  const auto refresh = [this, state, bar, metrics, cancel] {
    const bool busy = progress_->isIndeterminate();
    state->setText(busy ? status_->text()
                        : QStringLiteral("%1  %2%").arg(status_->text()).arg(percent_));
    if (state->styleSheet() != status_->styleSheet()) state->setStyleSheet(status_->styleSheet());
    bar->setIndeterminate(busy);
    bar->setValue(percent_);
    QString text = written_->text();
    if (phase_ == Phase::Transferring)
    {
      text += QStringLiteral("    %1    剩余 %2").arg(speed_->text(), remaining_->text());
    }
    metrics->setText(text);
    metrics->setToolTip(detail_->text());
    cancel->setVisible(isActive());
    cancel->setEnabled(phase_ != Phase::Cancelling);
  };
  connect(this, &VehicleLogProgressDialog::summaryChanged, card, refresh);
  refresh();
  return card;
}

}  // namespace ui
}  // namespace ant_ui

#include "ant_ui/ui/point_cloud_transfer_progress_dialog.h"

#include "ant_ui/ui/material_progress_bar.h"

#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>

namespace ant_ui
{
namespace ui
{

PointCloudTransferProgressDialog::PointCloudTransferProgressDialog(const QString& title,
                                                                   QWidget* parent)
    : QDialog(parent)
{
  setObjectName(QStringLiteral("pointCloudTransferProgressDialog"));
  setWindowTitle(title);
  setWindowModality(Qt::WindowModal);
  setModal(true);
  setMinimumWidth(440);
  setSizeGripEnabled(false);
  setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);

  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(22, 18, 22, 16);
  root->setSpacing(10);

  stageLabel_ = new QLabel(title, this);
  stageLabel_->setObjectName(QStringLiteral("pointCloudProgressStage"));
  QFont stageFont = stageLabel_->font();
  stageFont.setBold(true);
  stageLabel_->setFont(stageFont);
  stageLabel_->setWordWrap(true);
  root->addWidget(stageLabel_);

  bar_ = new MaterialProgressBar(this);
  bar_->setObjectName(QStringLiteral("pointCloudProgressBar"));
  root->addWidget(bar_);

  auto* infoRow = new QHBoxLayout();
  detailLabel_ = new QLabel(this);
  detailLabel_->setObjectName(QStringLiteral("pointCloudProgressDetail"));
  detailLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  detailLabel_->setWordWrap(false);
  detailLabel_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
  valueLabel_ = new QLabel(this);
  valueLabel_->setObjectName(QStringLiteral("pointCloudProgressValue"));
  valueLabel_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
  valueLabel_->setMinimumWidth(86);
  infoRow->addWidget(detailLabel_, 1);
  infoRow->addWidget(valueLabel_);
  root->addLayout(infoRow);

  auto* buttonRow = new QHBoxLayout();
  buttonRow->addStretch();
  cancelButton_ = new QPushButton(QStringLiteral("取消"), this);
  cancelButton_->setObjectName(QStringLiteral("pointCloudProgressCancel"));
  cancelButton_->setVisible(false);
  buttonRow->addWidget(cancelButton_);
  root->addLayout(buttonRow);

  connect(cancelButton_, &QPushButton::clicked, this, &PointCloudTransferProgressDialog::cancelRequested);
}

void PointCloudTransferProgressDialog::reject()
{
  if (cancelButton_ != nullptr && cancelButton_->isVisible())
  {
    emit cancelRequested();
  }
}

void PointCloudTransferProgressDialog::reloadTheme()
{
  if (bar_ != nullptr)
  {
    bar_->reloadTheme();
  }
}

void PointCloudTransferProgressDialog::setStage(const QString& stage)
{
  stageLabel_->setText(stage);
}

void PointCloudTransferProgressDialog::setDetail(const QString& detail)
{
  detailLabel_->setText(detail);
  detailLabel_->setToolTip(detail);
}

void PointCloudTransferProgressDialog::setProgress(int completed, int total)
{
  if (total <= 0)
  {
    setIndeterminate();
    return;
  }
  const int percent =
      std::clamp(qRound(100.0 * double(completed) / double(total)), 0, 100);
  bar_->setRange(0, 100);
  bar_->setRealProgress(percent);
  valueLabel_->setText(QStringLiteral("%1 / %2").arg(completed).arg(total));
}

void PointCloudTransferProgressDialog::setIndeterminate()
{
  bar_->setIndeterminate(true);
  valueLabel_->setText(QStringLiteral("正在处理…"));
}

void PointCloudTransferProgressDialog::setCancelable(bool cancelable)
{
  cancelButton_->setVisible(cancelable);
}

}  // namespace ui
}  // namespace ant_ui

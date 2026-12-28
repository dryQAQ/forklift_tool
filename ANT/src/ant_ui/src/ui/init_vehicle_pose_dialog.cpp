#include "ant_ui/ui/init_vehicle_pose_dialog.h"

#include <QCryptographicHash>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

#include <cmath>
#include <utility>

#include "ant_ui/storage/remote_fs.h"

namespace ant_ui
{
namespace ui
{
namespace
{

/** @brief 数值输入：不使用后缀，标签与截图一致（x: / y: / z: / w:）。 */
QDoubleSpinBox* makeSpin(QWidget* parent, int decimals, double step)
{
  auto* spin = new QDoubleSpinBox(parent);
  spin->setRange(-1000000.0, 1000000.0);
  spin->setDecimals(decimals);
  spin->setSingleStep(step);
  spin->setAccelerated(true);
  spin->setKeyboardTracking(false);
  spin->setMinimumWidth(160);
  return spin;
}

/** @brief 正文内的「使用当前车辆位姿填入」：浅蓝色底，区别于底部白色次按钮。 */
const char* const kFillButtonStyle =
    "QPushButton {"
    " background:#dbeafe; border:1px solid #a8caf2; border-radius:6px;"
    " color:#1b4f86; padding:6px 16px; }"
    "QPushButton:hover { background:#cfe5ff; border-color:#8db9ea; }"
    "QPushButton:pressed { background:#bfdbfb; border-color:#7aa9dd; }"
    "QPushButton:disabled { background:#f1f6fc; border-color:#dae6f2;"
    " color:#98adc2; }";

}  // namespace

InitVehiclePoseDialog::InitVehiclePoseDialog(
    QString displayPath, ReadFn read, WriteFn write, tool::NdtInitPose initial,
    std::function<bool(tool::NdtInitPose*)> currentPose, QWidget* parent)
  : AntDialog(parent),
    displayPath_(std::move(displayPath)),
    read_(std::move(read)),
    write_(std::move(write)),
    currentPose_(std::move(currentPose)),
    pose_(initial)
{
  setObjectName(QStringLiteral("initPoseDialog"));
  setDialogTitle(QStringLiteral("初始化位置"));
  // 预留下方状态区的高度：读失败/沙箱错误可能换行到 3 行，固定尺寸下不能裁掉。
  setMinimumCardSize(QSize(420, 620));
  setResizable(false);
  setCloseOnMaskClick(false);
  buildUi();
  pathLabel_->setText(QStringLiteral("写入文件： %1").arg(displayPath_));
  applyValues(pose_);
  setStatus(QStringLiteral("正在读取 ndt_init_pose.yaml…"), false);
  setBusy(true, false);
  // 先让窗口显示出来，再发远程读取，避免构造期间阻塞。
  QTimer::singleShot(0, this, &InitVehiclePoseDialog::loadFile);
}

void InitVehiclePoseDialog::buildUi()
{
  QWidget* const body = bodyWidget();
  auto* layout = contentLayout();
  layout->setContentsMargins(20, 14, 20, 14);
  layout->setSpacing(10);

  pathLabel_ = new QLabel(body);
  pathLabel_->setObjectName(QStringLiteral("initPosePathLabel"));
  pathLabel_->setWordWrap(true);
  pathLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  layout->addWidget(pathLabel_);

  auto* positionGroup = new QGroupBox(QStringLiteral("位置"), body);
  auto* positionForm = new QFormLayout(positionGroup);
  positionForm->setContentsMargins(12, 10, 12, 10);
  positionForm->setSpacing(6);
  positionX_ = makeSpin(positionGroup, 3, 0.1);
  positionX_->setObjectName(QStringLiteral("initPosePositionX"));
  positionY_ = makeSpin(positionGroup, 3, 0.1);
  positionY_->setObjectName(QStringLiteral("initPosePositionY"));
  positionZ_ = makeSpin(positionGroup, 3, 0.1);
  positionZ_->setObjectName(QStringLiteral("initPosePositionZ"));
  positionForm->addRow(QStringLiteral("x:"), positionX_);
  positionForm->addRow(QStringLiteral("y:"), positionY_);
  positionForm->addRow(QStringLiteral("z:"), positionZ_);
  layout->addWidget(positionGroup);

  auto* orientationGroup = new QGroupBox(QStringLiteral("朝向（四元数）"), body);
  auto* orientationForm = new QFormLayout(orientationGroup);
  orientationForm->setContentsMargins(12, 10, 12, 10);
  orientationForm->setSpacing(6);
  orientationX_ = makeSpin(orientationGroup, 6, 0.01);
  orientationX_->setObjectName(QStringLiteral("initPoseOrientationX"));
  orientationY_ = makeSpin(orientationGroup, 6, 0.01);
  orientationY_->setObjectName(QStringLiteral("initPoseOrientationY"));
  orientationZ_ = makeSpin(orientationGroup, 6, 0.01);
  orientationZ_->setObjectName(QStringLiteral("initPoseOrientationZ"));
  orientationW_ = makeSpin(orientationGroup, 6, 0.01);
  orientationW_->setObjectName(QStringLiteral("initPoseOrientationW"));
  orientationForm->addRow(QStringLiteral("x:"), orientationX_);
  orientationForm->addRow(QStringLiteral("y:"), orientationY_);
  orientationForm->addRow(QStringLiteral("z:"), orientationZ_);
  orientationForm->addRow(QStringLiteral("w:"), orientationW_);
  layout->addWidget(orientationGroup);

  fillButton_ = new QPushButton(QStringLiteral("使用当前车辆位姿填入"), body);
  fillButton_->setObjectName(QStringLiteral("initPoseFillButton"));
  fillButton_->setCursor(Qt::PointingHandCursor);
  fillButton_->setMinimumHeight(32);
  fillButton_->setStyleSheet(QString::fromLatin1(kFillButtonStyle));
  layout->addWidget(fillButton_);

  statusLabel_ = new QLabel(body);
  statusLabel_->setObjectName(QStringLiteral("initPoseStatusLabel"));
  statusLabel_->setWordWrap(true);
  statusLabel_->setVisible(false);
  layout->addWidget(statusLabel_);

  QHBoxLayout* const buttons = actionLayout();
  buttons->addStretch(1);
  cancelButton_ = addActionButton(QStringLiteral("取消"), QStringLiteral("initPoseCancelButton"),
                                  ActionRole::Secondary);
  saveButton_ = addActionButton(QStringLiteral("保存"), QStringLiteral("initPoseSaveButton"),
                                ActionRole::Primary);
  saveButton_->setDefault(true);
  saveButton_->setAutoDefault(true);

  connect(cancelButton_, &QPushButton::clicked, this, &QDialog::reject);
  connect(fillButton_, &QPushButton::clicked, this, &InitVehiclePoseDialog::fillFromCurrentPose);
  connect(saveButton_, &QPushButton::clicked, this, &InitVehiclePoseDialog::startSave);
}

void InitVehiclePoseDialog::applyValues(const tool::NdtInitPose& pose)
{
  positionX_->setValue(pose.x);
  positionY_->setValue(pose.y);
  positionZ_->setValue(pose.z);
  orientationX_->setValue(pose.qx);
  orientationY_->setValue(pose.qy);
  orientationZ_->setValue(pose.qz);
  orientationW_->setValue(pose.qw);
}

tool::NdtInitPose InitVehiclePoseDialog::currentValues() const
{
  tool::NdtInitPose pose;
  pose.x = positionX_->value();
  pose.y = positionY_->value();
  pose.z = positionZ_->value();
  pose.qx = orientationX_->value();
  pose.qy = orientationY_->value();
  pose.qz = orientationZ_->value();
  pose.qw = orientationW_->value();
  return pose;
}

void InitVehiclePoseDialog::setStatus(const QString& text, bool error)
{
  statusLabel_->setText(text);
  statusLabel_->setVisible(!text.isEmpty());
  statusLabel_->setStyleSheet(error ? QStringLiteral("color: #c0392b;")
                                    : QStringLiteral("color: #555555;"));
}

void InitVehiclePoseDialog::setBusy(bool busy, bool lockCancel)
{
  busy_ = busy;
  lockCancel_ = busy && lockCancel;
  for (QDoubleSpinBox* spin : {positionX_, positionY_, positionZ_, orientationX_,
                               orientationY_, orientationZ_, orientationW_})
  {
    spin->setEnabled(!busy);
  }
  fillButton_->setEnabled(!busy);
  saveButton_->setEnabled(!busy && readReady_);
  cancelButton_->setEnabled(!lockCancel_);
  setCloseButtonEnabled(!lockCancel_);
}

void InitVehiclePoseDialog::reject()
{
  if (lockCancel_)
  {
    return;
  }
  QDialog::reject();
}

void InitVehiclePoseDialog::loadFile()
{
  if (!read_)
  {
    setBusy(false, false);
    setStatus(QStringLiteral("没有可用的文件读取通道，无法读取 ndt_init_pose.yaml"), true);
    return;
  }

  QPointer<InitVehiclePoseDialog> guard(this);
  read_([guard](bool ok, const QByteArray& data, const QString& error) {
    if (!guard)
    {
      return;
    }
    if (!ok)
    {
      if (view::isNotFoundError(error))
      {
        // 文件不存在是正常状态：保存时新建，不能让用户因此无法初始化。
        guard->readReady_ = true;
        guard->original_.clear();
        guard->expectedHash_.clear();
        guard->setBusy(false, false);
        guard->saveButton_->setEnabled(true);
        guard->setStatus(QStringLiteral("暂无该文件，保存时将新建"), false);
        return;
      }
      guard->readReady_ = false;
      guard->setBusy(false, false);
      guard->saveButton_->setEnabled(false);
      if (view::isSandboxError(error))
      {
        guard->setStatus(QStringLiteral("读取失败：车体文件服务拒绝访问（sandbox-violation）。"
                                        "请确认车体 bus.yaml 的 fs_root 已设为 ~/work"),
                         true);
      }
      else
      {
        guard->setStatus(QStringLiteral("读取失败：%1").arg(error), true);
      }
      return;
    }

    guard->original_ = data;
    guard->expectedHash_ =
        QCryptographicHash::hash(data, QCryptographicHash::Sha256);
    if (data.trimmed().isEmpty())
    {
      guard->readReady_ = true;
      guard->setBusy(false, false);
      guard->saveButton_->setEnabled(true);
      guard->setStatus(QStringLiteral("文件为空，保存时将写入当前位姿"), false);
      return;
    }

    tool::NdtInitPose parsed;
    QString parseError;
    if (!tool::parseNdtInitPoseYaml(data, &parsed, &parseError))
    {
      guard->readReady_ = false;
      guard->setBusy(false, false);
      guard->saveButton_->setEnabled(false);
      guard->setStatus(QStringLiteral("文件内容无法识别：%1").arg(parseError), true);
      return;
    }

    guard->applyValues(parsed);
    guard->readReady_ = true;
    guard->setBusy(false, false);
    guard->saveButton_->setEnabled(true);
    guard->setStatus(QString(), false);
  });
}

void InitVehiclePoseDialog::fillFromCurrentPose()
{
  tool::NdtInitPose latest;
  if (!currentPose_ || !currentPose_(&latest))
  {
    setStatus(QStringLiteral("尚未收到车体位姿，无法填入"), true);
    return;
  }
  applyValues(latest);
  setStatus(QStringLiteral("已填入最近一次车体位姿"), false);
}

void InitVehiclePoseDialog::startSave()
{
  if (!readReady_ || busy_)
  {
    return;
  }
  if (!write_)
  {
    setStatus(QStringLiteral("没有可用的文件写入通道，无法保存"), true);
    return;
  }

  pendingPose_ = currentValues();
  QString error;
  if (!tool::validateNdtInitPose(pendingPose_, &error))
  {
    setStatus(error, true);
    return;
  }

  QByteArray content;
  if (!tool::buildNdtInitPoseYaml(original_, pendingPose_, &content, &error))
  {
    setStatus(QStringLiteral("无法生成 ndt_init_pose.yaml：%1").arg(error), true);
    return;
  }

  const double norm = std::sqrt(pendingPose_.qx * pendingPose_.qx +
                                pendingPose_.qy * pendingPose_.qy +
                                pendingPose_.qz * pendingPose_.qz +
                                pendingPose_.qw * pendingPose_.qw);
  const bool needsNormalization = std::fabs(norm - 1.0) > 1e-3;
  setBusy(true, true);
  if (needsNormalization)
  {
    setStatus(QStringLiteral("正在写入…（四元数范数为 %1，不是单位四元数）")
                  .arg(norm, 0, 'f', 4),
              false);
  }
  else
  {
    setStatus(QStringLiteral("正在写入…"), false);
  }

  QPointer<InitVehiclePoseDialog> guard(this);
  write_(content, expectedHash_,
         [guard](bool ok, const QString& writeError) {
           if (!guard)
           {
             return;
           }
           guard->finishSave(ok, writeError);
         });
}

void InitVehiclePoseDialog::finishSave(bool ok, const QString& error)
{
  if (ok)
  {
    pose_ = pendingPose_;
    accept();
    return;
  }

  setBusy(false, false);
  if (view::isConflictError(error))
  {
    setStatus(QStringLiteral("车体文件已被改动，未写入；请重新打开后再试"), true);
    return;
  }
  if (view::isSandboxError(error))
  {
    setStatus(QStringLiteral("车体文件服务拒绝写入（sandbox-violation）。"
                             "请确认车体 bus.yaml 的 fs_root 已设为 ~/work"),
              true);
    return;
  }
  setStatus(QStringLiteral("写入失败：%1").arg(error), true);
}

}  // namespace ui
}  // namespace ant_ui

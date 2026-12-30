/**
 * @file ndt_init_pose_dialog.cpp
 * @brief 初始化位置对话框实现
 */
#include "forklift_nav_deploy/ui/dialogs/ndt_init_pose_dialog.h"

#include <QDialogButtonBox>
#include <QDoubleValidator>
#include <QGridLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPointer>
#include <QPushButton>
#include <QVBoxLayout>
#include <cmath>

namespace forklift_nav {
namespace {

const char* const kFieldNames[7] = {"位置 x", "位置 y", "位置 z", "朝向 x",
                                    "朝向 y", "朝向 z", "朝向 w"};

}  // namespace

NdtInitPoseDialog::NdtInitPoseDialog(const NdtInitPose& initial, const QString& filePath,
                                     QWidget* parent)
    : QDialog(parent), filePath_(filePath) {
  setWindowTitle(QStringLiteral("初始化位置"));
  setMinimumWidth(420);
  // 独立窗口：非模态，不阻塞主界面，可自由拖动（不会带动主窗口）
  setModal(false);
  setWindowModality(Qt::NonModal);
  setWindowFlags(Qt::Dialog | Qt::WindowTitleHint | Qt::WindowSystemMenuHint |
                 Qt::WindowCloseButtonHint | Qt::WindowStaysOnTopHint);
  setAttribute(Qt::WA_DeleteOnClose);
  setupUi();
  setPose(initial);
}

QLineEdit* NdtInitPoseDialog::addField(QGridLayout* grid, int row, const QString& label,
                                       int index) {
  auto* name = new QLabel(label, this);
  auto* edit = new QLineEdit(this);
  auto* validator = new QDoubleValidator(-1e6, 1e6, 15, edit);
  validator->setNotation(QDoubleValidator::StandardNotation);
  validator->setLocale(QLocale::c());
  edit->setValidator(validator);
  edit->setMinimumWidth(220);
  grid->addWidget(name, row, 0);
  grid->addWidget(edit, row, 1);
  fields_[static_cast<std::size_t>(index)] = edit;
  return edit;
}

void NdtInitPoseDialog::setupUi() {
  auto* mainLay = new QVBoxLayout(this);
  mainLay->setSpacing(10);

  auto* pathLabel = new QLabel(QStringLiteral("写入文件：%1").arg(filePath_), this);
  pathLabel->setWordWrap(true);
  pathLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
  pathLabel->setStyleSheet(QStringLiteral("color: #555;"));
  mainLay->addWidget(pathLabel);

  auto* positionGroup = new QGroupBox(QStringLiteral("位置"), this);
  auto* positionLay = new QGridLayout(positionGroup);
  addField(positionLay, 0, QStringLiteral("x:"), 0);
  addField(positionLay, 1, QStringLiteral("y:"), 1);
  addField(positionLay, 2, QStringLiteral("z:"), 2);
  mainLay->addWidget(positionGroup);

  auto* orientationGroup = new QGroupBox(QStringLiteral("朝向（四元数）"), this);
  auto* orientationLay = new QGridLayout(orientationGroup);
  addField(orientationLay, 0, QStringLiteral("x:"), 3);
  addField(orientationLay, 1, QStringLiteral("y:"), 4);
  addField(orientationLay, 2, QStringLiteral("z:"), 5);
  addField(orientationLay, 3, QStringLiteral("w:"), 6);
  mainLay->addWidget(orientationGroup);

  auto* hintLabel = new QLabel(
      QStringLiteral(""),
      this);
  hintLabel->setWordWrap(true);
  hintLabel->setStyleSheet(QStringLiteral("color: #666;"));
  //mainLay->addWidget(hintLabel);

  auto* useCurrentBtn = new QPushButton(QStringLiteral("使用当前车辆位姿填入"), this);
  useCurrentBtn->setToolTip(QStringLiteral("用 /current_pose 最近一帧的数值填充上方输入框"));
  connect(useCurrentBtn, &QPushButton::clicked, this, &NdtInitPoseDialog::onUseCurrentPose);
  mainLay->addWidget(useCurrentBtn);

  auto* buttons = new QDialogButtonBox(this);
  auto* saveBtn = buttons->addButton(QStringLiteral("保存"), QDialogButtonBox::AcceptRole);
  buttons->addButton(QStringLiteral("取消"), QDialogButtonBox::RejectRole);
  connect(saveBtn, &QPushButton::clicked, this, &NdtInitPoseDialog::onSave);
  connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
  mainLay->addWidget(buttons);
}

void NdtInitPoseDialog::setPose(const NdtInitPose& pose) {
  const double values[7] = {pose.x, pose.y, pose.z, pose.qx, pose.qy, pose.qz, pose.qw};
  for (std::size_t i = 0; i < fields_.size(); ++i) {
    if (!fields_[i]) continue;
    fields_[i]->setText(formatNdtInitPoseScalar(values[i]));
  }
}

bool NdtInitPoseDialog::parsePose(NdtInitPose* pose, QString* error) const {
  if (error) error->clear();
  const QLocale locale = QLocale::c();
  double values[7] = {0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0};
  for (std::size_t i = 0; i < fields_.size(); ++i) {
    if (!fields_[i]) continue;
    bool ok = false;
    const QString text = fields_[i]->text().trimmed();
    values[i] = locale.toDouble(text, &ok);
    if (!ok || !std::isfinite(values[i])) {
      if (error) {
        *error = QStringLiteral("%1 不是有效数值：%2")
                     .arg(QString::fromUtf8(kFieldNames[i]), text);
      }
      return false;
    }
  }

  NdtInitPose result;
  result.x = values[0];
  result.y = values[1];
  result.z = values[2];
  result.qx = values[3];
  result.qy = values[4];
  result.qz = values[5];
  result.qw = values[6];
  if (pose) *pose = result;
  return true;
}

void NdtInitPoseDialog::onUseCurrentPose() {
  emit currentPoseRequested();
}

void NdtInitPoseDialog::onSave() {
  NdtInitPose pose;
  QString error;
  if (!parsePose(&pose, &error)) {
    QMessageBox::warning(this, QStringLiteral("初始化位置"), error);
    return;
  }

  if (!writeNdtInitPoseFile(filePath_, pose, &error)) {
    QMessageBox::warning(this, QStringLiteral("初始化位置"),
                         QStringLiteral("写入失败：%1").arg(error));
    return;
  }

  wroteFile_ = true;
  resultMessage_ = QStringLiteral("已写入 %1\n%2")
                       .arg(filePath_, QString::fromUtf8(formatNdtInitPoseYaml(pose).trimmed()));
  accept();
}

void NdtInitPoseDialog::openModeless(QWidget* owner) {
  if (owner) {
    setWindowIcon(owner->windowIcon());
    const QRect frame = owner->window()->frameGeometry();
    const QSize size = sizeHint().expandedTo(minimumSize());
    move(frame.center() - QPoint(size.width() / 2, size.height() / 2));
  }
  show();
  raise();
  activateWindow();
}

void NdtInitPoseDialog::mousePressEvent(QMouseEvent* event) {
  if (event->button() == Qt::LeftButton) {
    dragging_ = true;
    dragOffset_ = event->globalPos() - frameGeometry().topLeft();
    event->accept();
    return;
  }
  QDialog::mousePressEvent(event);
}

void NdtInitPoseDialog::mouseMoveEvent(QMouseEvent* event) {
  if (dragging_ && (event->buttons() & Qt::LeftButton)) {
    move(event->globalPos() - dragOffset_);
    event->accept();
    return;
  }
  QDialog::mouseMoveEvent(event);
}

void showNdtInitPoseDialog(QWidget* parent) {
  // 同一时间只允许一个对话框，重复点击时把已有窗口提到前面
  static QPointer<NdtInitPoseDialog> existing;
  if (existing) {
    existing->raise();
    existing->activateWindow();
    return;
  }

  const QString path = ndtInitPosePath();

  // 预填顺序：最近一帧 /current_pose -> 文件中已有位姿 -> 默认值
  NdtInitPose initial;
  if (!latestNdtInitPose(&initial)) {
    QString readError;
    if (!readNdtInitPoseFile(path, &initial, &readError)) initial = NdtInitPose();
  }

  auto* dialog = new NdtInitPoseDialog(initial, path, nullptr);
  existing = dialog;

  QObject::connect(dialog, &NdtInitPoseDialog::currentPoseRequested, dialog, [dialog, parent]() {
    NdtInitPose pose;
    if (latestNdtInitPose(&pose)) {
      dialog->setPose(pose);
    } else {
      QMessageBox::information(dialog, QStringLiteral("初始化位置"),
                               QStringLiteral("尚未收到车辆位姿，无法使用当前车辆位姿。"));
    }
  });
  QObject::connect(dialog, &QDialog::accepted, dialog, [dialog, parent]() {
    // 非阻塞提示：主界面保持可操作，提示框也不占用对话框的父对象生命周期
    auto* notice = new QMessageBox(QMessageBox::Information, QStringLiteral("初始化位置"),
                                   dialog->resultMessage(), QMessageBox::Ok, parent);
    notice->setAttribute(Qt::WA_DeleteOnClose);
    notice->setWindowModality(Qt::NonModal);
    notice->open();
  });

  dialog->openModeless(parent);
}

}  // namespace forklift_nav

/**
 * @file vehicle_model_selector.cpp
 */
#include "forklift_nav_deploy/ui/vehicle_model_selector.h"

#include <algorithm>
#include <cmath>

#include <QColorDialog>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPushButton>
#include <QSettings>
#include <QVBoxLayout>

#include <ros/node_handle.h>
#include <ros/package.h>
#include <ros/ros.h>

#include "forklift_nav_deploy/ui/vehicle_model_defaults.h"
#include "forklift_nav_deploy/utils/logger.h"
#include "forklift_nav_deploy/utils/path_utils.h"

namespace forklift_nav {
namespace {

const QString kBrowseData = QStringLiteral("__browse__");
const QString kModelFileKey = QStringLiteral("editor/vehicleModelFile");
const QString kRecentKey = QStringLiteral("editor/vehicleModelRecent");
const QString kDirectoryKey = QStringLiteral("editor/vehicleModelDirectory");
const QString kOffsetXKey = QStringLiteral("editor/vehicleModelOffsetX");
const QString kOffsetYKey = QStringLiteral("editor/vehicleModelOffsetY");
const QString kOffsetZKey = QStringLiteral("editor/vehicleModelOffsetZ");
const QString kRollKey = QStringLiteral("editor/vehicleModelRollDeg");
const QString kPitchKey = QStringLiteral("editor/vehicleModelPitchDeg");
const QString kYawKey = QStringLiteral("editor/vehicleModelYawDeg");
const QString kScaleKey = QStringLiteral("editor/vehicleModelScale");
const QString kColorKey = QStringLiteral("editor/vehicleModelColor");
const QString kBaseLinkScaleKey = QStringLiteral("editor/vehicleBaseLinkScale");
// 标记缩放值已按“界面输入倍数 x，内部 x*0.001”的新格式保存。
const QString kScaleIsMultiplierKey = QStringLiteral("editor/vehicleModelScaleIsMultiplier");
constexpr int kMaxRecent = 8;

QStringList existingRecentModels() {
  QStringList result;
  for (const QString& path : QSettings().value(kRecentKey).toStringList()) {
    if (!path.isEmpty() && QFileInfo::exists(path) && !result.contains(path)) {
      result.append(path);
    }
  }
  return result;
}

/** 读取缩放倍数；兼容旧版本保存的“绝对缩放 / 0=自动”值。 */
double scaleFromSettings() {
  const double raw = QSettings().value(kScaleKey, 1.0).toDouble();
  if (QSettings().value(kScaleIsMultiplierKey, false).toBool()) return raw;
  // 旧格式：0 表示自动（等同 1），否则是直接作用于网格的绝对比例（如 0.001）。
  if (raw <= 0.0) return 1.0;
  return raw < 1.0 ? raw * 1000.0 : raw;
}

/** 仅用于“调整模型位置”窗体：按住标记为 windowDragSource 的控件即可移动窗口。 */
class WindowDragFilter : public QObject {
public:
  explicit WindowDragFilter(QObject* parent) : QObject(parent) {}

protected:
  bool eventFilter(QObject* obj, QEvent* event) override {
    auto* widget = qobject_cast<QWidget*>(obj);
    if (!widget || !widget->property("windowDragSource").toBool()) {
      return QObject::eventFilter(obj, event);
    }
    QWidget* window = widget->window();
    if (!window) return QObject::eventFilter(obj, event);

    switch (event->type()) {
      case QEvent::MouseButtonPress: {
        auto* mouse = static_cast<QMouseEvent*>(event);
        if (mouse->button() != Qt::LeftButton) break;
        dragging_ = true;
        offset_ = mouse->globalPos() - window->frameGeometry().topLeft();
        widget->setCursor(Qt::ClosedHandCursor);
        return true;
      }
      case QEvent::MouseMove: {
        if (!dragging_) break;
        auto* mouse = static_cast<QMouseEvent*>(event);
        window->move(mouse->globalPos() - offset_);
        return true;
      }
      case QEvent::MouseButtonRelease: {
        if (!dragging_) break;
        dragging_ = false;
        widget->setCursor(Qt::OpenHandCursor);
        return true;
      }
      default:
        break;
    }
    return QObject::eventFilter(obj, event);
  }

private:
  bool dragging_{false};
  QPoint offset_;
};

QDoubleSpinBox* makeSpin(QWidget* parent, double min, double max, int decimals,
                         double step, const QString& suffix = QString()) {
  auto* spin = new QDoubleSpinBox(parent);
  spin->setRange(min, max);
  spin->setDecimals(decimals);
  spin->setSingleStep(step);
  if (!suffix.isEmpty()) spin->setSuffix(suffix);
  return spin;
}

QString defaultVehicleModelDirectory() {
  return QDir(QDir::homePath()).absoluteFilePath(QStringLiteral("work/PARAM"));
}

/** ROS 私有参数 vehicle_model_file：直接指定模型，便于部署变体与开发机验证。 */
QString configuredVehicleModelFile() {
  if (!ros::isInitialized()) return {};
  ros::NodeHandle privateNode("~");
  std::string configured;
  if (!privateNode.getParam("vehicle_model_file", configured)) return {};
  return expandHomePath(QString::fromStdString(configured).trimmed());
}

/** ROS 私有参数 vehicle_model_dir：默认扫描 ~/work/PARAM。 */
QString configuredVehicleModelDirectory() {
  if (ros::isInitialized()) {
    ros::NodeHandle privateNode("~");
    std::string configured;
    if (privateNode.getParam("vehicle_model_dir", configured)) {
      const QString path = expandHomePath(QString::fromStdString(configured).trimmed());
      if (!path.isEmpty()) return path;
    }
  }
  return defaultVehicleModelDirectory();
}

QString resolveProductionModel(QString* directory, QString* error) {
  if (directory) *directory = configuredVehicleModelDirectory();
  if (error) error->clear();

  const QString direct = configuredVehicleModelFile();
  if (!direct.isEmpty()) {
    const QFileInfo info(direct);
    if (info.isFile() && info.isReadable()) {
      if (directory) *directory = info.absolutePath();
      return info.absoluteFilePath();
    }
    if (error)
      *error = QStringLiteral("ROS 参数 vehicle_model_file 指定的模型不可读：%1").arg(direct);
  }

  const VehicleModelDefault resolved = resolveVehicleModelDefault(configuredVehicleModelDirectory());
  if (directory) *directory = resolved.directory;
  if (resolved.modelFile.isEmpty() && error) *error = resolved.error;
  return resolved.modelFile;
}

}  // namespace

VehicleModelSelector::VehicleModelSelector(QWidget* parent) : QComboBox(parent) {
  setObjectName(QStringLiteral("vehicleModelCombo"));
  setMinimumWidth(150);
  setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  setToolTip(QStringLiteral("选择用于 RViz 显示的车体模型文件"));

  QString selected = QSettings().value(kModelFileKey, defaultModelFile()).toString();
  if (!selected.isEmpty() && !QFileInfo::exists(selected)) {
    selected = defaultModelFile();
  }
  rebuildItems(selected);
  previousFile_ = currentModelFile();

  connect(this, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
    if (rebuilding_) return;
    const QString data = currentData().toString();
    if (data == kBrowseData) {
      openModelFile();
      return;
    }
    previousFile_ = data;
    QSettings().setValue(kModelFileKey, data);
    emit modelFileChanged(data);
  });
}

QString VehicleModelSelector::currentModelFile() const {
  const QString data = currentData().toString();
  return data == kBrowseData ? QString() : data;
}

VehicleModelTransform VehicleModelSelector::modelTransform() const {
  VehicleModelTransform transform;
  transform.offsetX = QSettings().value(kOffsetXKey, 0.0).toDouble();
  transform.offsetY = QSettings().value(kOffsetYKey, 0.0).toDouble();
  transform.offsetZ = QSettings().value(kOffsetZKey, 0.0).toDouble();
  transform.roll = QSettings().value(kRollKey, 0.0).toDouble();
  transform.pitch = QSettings().value(kPitchKey, 0.0).toDouble();
  transform.yaw = QSettings().value(kYawKey, 0.0).toDouble();
  transform.scale = scaleFromSettings();
  const QColor color(QSettings().value(kColorKey, QStringLiteral("#ff0000")).toString());
  transform.color = color.isValid() ? color : QColor(255, 0, 0);
  transform.baseLinkScale = QSettings().value(kBaseLinkScaleKey, 1.0).toDouble();
  if (!std::isfinite(transform.baseLinkScale)) transform.baseLinkScale = 1.0;
  // 与对话框范围保持一致，避免配置里的极端值导致界面显示与实际不一致。
  transform.baseLinkScale = std::max(0.1, std::min(transform.baseLinkScale, 20.0));
  return transform;
}

void VehicleModelSelector::reloadFromSettings() {
  QString selected = QSettings().value(kModelFileKey, defaultModelFile()).toString();
  if (!selected.isEmpty() && !QFileInfo::exists(selected)) {
    selected = defaultModelFile();
  }
  rebuildItems(selected);
  previousFile_ = currentModelFile();
}

QString VehicleModelSelector::modelDirectory() {
  const QString package = QString::fromStdString(ros::package::getPath("forklift_nav_deploy"));
  if (!package.isEmpty()) {
    const QDir candidate(QDir(package).filePath(QStringLiteral("models")));
    if (candidate.exists()) return candidate.absolutePath();
  }
  // 已安装/独立运行时：可执行文件同级或 share 目录下的 models/。
  const QDir appDir(QCoreApplication::applicationDirPath());
  for (const QString& relative :
       {QStringLiteral("models"), QStringLiteral("../share/forklift_nav_deploy/models")}) {
    const QDir candidate(appDir.filePath(relative));
    if (candidate.exists()) return candidate.absolutePath();
  }
  return {};
}

QStringList VehicleModelSelector::bundledModels() {
  const QString directory = modelDirectory();
  if (directory.isEmpty()) return {};
  QStringList result;
  const QStringList filters{QStringLiteral("*.stl"), QStringLiteral("*.STL"),
                            QStringLiteral("*.dae"), QStringLiteral("*.DAE"),
                            QStringLiteral("*.obj"), QStringLiteral("*.OBJ")};
  for (const QFileInfo& entry : QDir(directory).entryInfoList(filters, QDir::Files, QDir::Name)) {
    result.append(entry.absoluteFilePath());
  }
  return result;
}

QString VehicleModelSelector::defaultModelFile() {
  return resolveProductionModel(nullptr, nullptr);
}

void VehicleModelSelector::applyStartupModelDefault() {
  QString directory;
  QString error;
  const QString modelFile = resolveProductionModel(&directory, &error);
  QSettings().setValue(kModelFileKey, modelFile);
  QSettings().sync();

  if (modelFile.isEmpty()) {
    LOG_WARN("VehicleModelSelector: 未找到默认车辆模型，默认不显示：%s",
             error.toStdString().c_str());
    return;
  }
  LOG_INFO("VehicleModelSelector: 默认车体模型 目录=%s 文件=%s", directory.toStdString().c_str(),
           modelFile.toStdString().c_str());
}

void VehicleModelSelector::rebuildItems(const QString& selected) {
  rebuilding_ = true;
  const bool blocked = blockSignals(true);
  clear();
  addItem(QStringLiteral("不显示"), QString());
  // 项目 models/ 目录内的模型自动列出：替换或新增文件即可生效。
  for (const QString& path : bundledModels()) {
    addItem(QFileInfo(path).fileName(), path);
    setItemData(count() - 1,
               QStringLiteral("项目模型目录：%1").arg(QFileInfo(path).absolutePath()),
               Qt::ToolTipRole);
  }
  for (const QString& path : existingRecentModels()) {
    if (findData(path) >= 0) continue;
    addItem(QFileInfo(path).fileName(), path);
    setItemData(count() - 1, path, Qt::ToolTipRole);
  }
  if (!selected.isEmpty() && findData(selected) < 0 && QFileInfo::exists(selected)) {
    addItem(QFileInfo(selected).fileName(), selected);
    setItemData(count() - 1, selected, Qt::ToolTipRole);
  }
  insertSeparator(count());
  addItem(QStringLiteral("导入模型…"), kBrowseData);

  const int index = findData(selected);
  setCurrentIndex(index >= 0 ? index : 0);
  blockSignals(blocked);
  rebuilding_ = false;
}

void VehicleModelSelector::openModelFile() {
  QString start = QSettings().value(kDirectoryKey).toString();
  if (start.isEmpty() && !previousFile_.isEmpty()) {
    start = QFileInfo(previousFile_).absolutePath();
  }
  const QString path = QFileDialog::getOpenFileName(
      this, QStringLiteral("导入车体模型"), start,
      QStringLiteral("三维模型 (*.stl *.STL *.dae *.obj);;所有文件 (*)"));
  if (path.isEmpty()) {
    rebuildItems(previousFile_);
    return;
  }
  const QString suffix = QFileInfo(path).suffix().toLower();
  if (!QStringList{QStringLiteral("stl"), QStringLiteral("dae"), QStringLiteral("obj")}
           .contains(suffix)) {
    QMessageBox::warning(this, QStringLiteral("导入车体模型"),
                         QStringLiteral("仅支持 STL / DAE / OBJ 三维模型文件。"));
    rebuildItems(previousFile_);
    return;
  }

  QSettings().setValue(kDirectoryKey, QFileInfo(path).absolutePath());
  rememberModel(path);
  rebuildItems(path);
  previousFile_ = path;
  QSettings().setValue(kModelFileKey, path);
  emit modelFileChanged(path);
}

void VehicleModelSelector::rememberModel(const QString& path) {
  QStringList recent = existingRecentModels();
  recent.removeAll(path);
  recent.prepend(path);
  while (recent.size() > kMaxRecent) recent.removeLast();
  QSettings().setValue(kRecentKey, recent);
}

void VehicleModelSelector::openAdjustDialog() {
  if (currentModelFile().isEmpty()) {
    QMessageBox::information(this, QStringLiteral("调整模型位置"),
                             QStringLiteral("请先选择一个车体模型。"));
    return;
  }
  if (adjustDialog_) {
    adjustDialog_->raise();
    adjustDialog_->activateWindow();
    return;
  }

  const VehicleModelTransform current = modelTransform();
  auto* dialog = new QDialog(this);
  dialog->setWindowTitle(QStringLiteral("调整模型位置"));
  dialog->setMinimumWidth(440);
  dialog->setAttribute(Qt::WA_DeleteOnClose, true);
  // 父级面板的样式表会把 QLabel 设成浅色（#f0f0f0），套到浅色对话框上文字不可见。
  // 这里显式覆盖为深色文字 + 浅色背景，保证在编辑页/主界面下都清晰可读。
  // 父级面板的样式表含 QFrame{background:#303030}，而 QLabel/QGroupBox 都继承 QFrame，
  // 会把标签刷成深色底、浅色字。这里完整覆盖为浅底 + 黑色文字，并让标签透明。
  dialog->setStyleSheet(QStringLiteral(
      "QDialog, QWidget { background-color: #f2f2f2; color: #000000; }"
      "QLabel { color: #000000; background: transparent; font-size: 12px; }"
      "QGroupBox { color: #000000; background: transparent; font-weight: bold;"
      "  font-size: 12px; border: 1px solid #b0b0b0; border-radius: 4px;"
      "  margin-top: 12px; padding-top: 10px; }"
      "QGroupBox::title { color: #000000; subcontrol-origin: margin; left: 10px;"
      "  padding: 0 4px; background: transparent; }"
      "QDoubleSpinBox { color: #000000; background-color: #ffffff;"
      "  border: 1px solid #9a9a9a; border-radius: 3px; padding: 2px 4px; min-height: 20px; }"
      "QDoubleSpinBox::up-button, QDoubleSpinBox::down-button {"
      "  background-color: #e8e8e8; border: 1px solid #9a9a9a; width: 16px; }"
      "QPushButton { color: #000000; background-color: #f7f7f7;"
      "  border: 1px solid #9a9a9a; border-radius: 3px; padding: 4px 10px; }"
      "QPushButton:hover { background-color: #ffffff; }"));
  adjustDialog_ = dialog;

  auto* root = new QVBoxLayout(dialog);
  auto* hint = new QLabel(QStringLiteral(
      "模型仅用于显示，不会改变 base_link、地图或站点数据。\n"
      "按住本提示文字或对话框空白处即可拖动窗体，方便对照画布调整。"), dialog);
  hint->setWordWrap(true);
  hint->setMinimumHeight(hint->sizeHint().height());
  hint->setCursor(Qt::OpenHandCursor);
  hint->setToolTip(QStringLiteral("按住此处可拖动窗体"));
  root->addWidget(hint);

  auto* positionGroup = new QGroupBox(QStringLiteral("位置偏移"), dialog);
  auto* positionForm = new QFormLayout(positionGroup);
  auto* offsetX = makeSpin(positionGroup, -5.0, 5.0, 3, 0.01, QStringLiteral(" m"));
  auto* offsetY = makeSpin(positionGroup, -5.0, 5.0, 3, 0.01, QStringLiteral(" m"));
  auto* offsetZ = makeSpin(positionGroup, -5.0, 5.0, 3, 0.01, QStringLiteral(" m"));
  offsetX->setValue(current.offsetX);
  offsetY->setValue(current.offsetY);
  offsetZ->setValue(current.offsetZ);
  positionForm->addRow(QStringLiteral("前后 X（车头方向为正）"), offsetX);
  positionForm->addRow(QStringLiteral("左右 Y（车辆左侧为正）"), offsetY);
  positionForm->addRow(QStringLiteral("上下 Z（向上为正，0=车底贴地）"), offsetZ);
  root->addWidget(positionGroup);

  auto* rotationGroup = new QGroupBox(QStringLiteral("旋转"), dialog);
  // 组内用 QVBoxLayout 承载表单 + 换行提示，避免自动换行的标签与上一行重叠。
  auto* rotationLayout = new QVBoxLayout(rotationGroup);
  rotationLayout->setContentsMargins(8, 4, 8, 8);
  rotationLayout->setSpacing(6);
  auto* rotationForm = new QFormLayout;
  rotationLayout->addLayout(rotationForm);
  auto* roll = makeSpin(rotationGroup, -180.0, 180.0, 1, 5.0, QStringLiteral(" °"));
  auto* pitch = makeSpin(rotationGroup, -180.0, 180.0, 1, 5.0, QStringLiteral(" °"));
  auto* yaw = makeSpin(rotationGroup, -180.0, 180.0, 1, 5.0, QStringLiteral(" °"));
  roll->setValue(current.roll);
  pitch->setValue(current.pitch);
  yaw->setValue(current.yaw);
  rotationForm->addRow(QStringLiteral("横滚（绕 X 轴，车头方向）"), roll);
  rotationForm->addRow(QStringLiteral("俯仰（绕 Y 轴，车宽方向）"), pitch);
  rotationForm->addRow(QStringLiteral("航向（绕 Z 轴，水平转向）"), yaw);
  auto* rotationHint = new QLabel(QStringLiteral(
      "旋转是在“长轴自动对齐 +X、水平居中”基础上叠加的角度：\n"
      "上下颠倒请把横滚设为 180；车头朝向相反请把航向设为 180。"), rotationGroup);
  rotationHint->setWordWrap(true);
  rotationLayout->addWidget(rotationHint);
  root->addWidget(rotationGroup);

  auto* scaleGroup = new QGroupBox(QStringLiteral("缩放"), dialog);
  auto* scaleForm = new QFormLayout(scaleGroup);
  auto* scale = makeSpin(scaleGroup, 0.001, 10000.0, 4, 0.01);
  scale->setValue(current.scale);
  scale->setToolTip(QStringLiteral("输入值 × 0.001 作用于模型数据；输入 1 即毫米模型缩放为米"));
  scaleForm->addRow(QStringLiteral("统一缩放"), scale);
  root->addWidget(scaleGroup);

  // base_link 坐标轴显示大小：只影响 RViz 中坐标轴的绘制尺寸，不改变 TF 数据。
  auto* baseLinkGroup = new QGroupBox(QStringLiteral("base_link 显示大小"), dialog);
  auto* baseLinkLayout = new QVBoxLayout(baseLinkGroup);
  baseLinkLayout->setContentsMargins(8, 4, 8, 8);
  baseLinkLayout->setSpacing(6);
  auto* baseLinkForm = new QFormLayout;
  baseLinkLayout->addLayout(baseLinkForm);
  auto* baseLinkScale = makeSpin(baseLinkGroup, 0.1, 20.0, 2, 0.1, QStringLiteral(" 倍"));
  baseLinkScale->setValue(current.baseLinkScale);
  baseLinkScale->setToolTip(
      QStringLiteral("调整 base_link 坐标轴在 RViz 中的显示大小，1.0 为默认；仅影响显示"));
  baseLinkForm->addRow(QStringLiteral("坐标轴大小"), baseLinkScale);
  auto* baseLinkHint = new QLabel(QStringLiteral(
      "仅调整 base_link 坐标轴的显示大小，不影响车辆实际尺寸、TF 或地图数据。"), baseLinkGroup);
  baseLinkHint->setWordWrap(true);
  baseLinkLayout->addWidget(baseLinkHint);
  root->addWidget(baseLinkGroup);

  auto* colorGroup = new QGroupBox(QStringLiteral("颜色"), dialog);
  auto* colorLayout = new QHBoxLayout(colorGroup);
  auto* colorButton = new QPushButton(colorGroup);
  colorButton->setMinimumSize(96, 26);
  // 颜色存在按钮属性里，避免任何回调持有局部变量引用（对话框关闭后会悬垂）。
  QColor chosenColor = current.color.isValid() ? current.color : QColor(255, 0, 0);
  colorButton->setProperty("chosenColor", chosenColor);
  auto buttonColor = [colorButton]() {
    const QVariant value = colorButton->property("chosenColor");
    const QColor color = value.value<QColor>();
    return color.isValid() ? color : QColor(255, 0, 0);
  };
  auto applyColorButton = [colorButton](const QColor& color) {
    colorButton->setText(color.name().toUpper());
    colorButton->setStyleSheet(
        QStringLiteral("QPushButton{background:%1;color:%2;border:1px solid #666;"
                       "border-radius:3px;padding:3px 8px;}")
            .arg(color.name(), color.lightness() > 128 ? QStringLiteral("#000000")
                                                       : QStringLiteral("#ffffff")));
  };
  applyColorButton(chosenColor);
  colorLayout->addWidget(colorButton);
  auto* colorHint = new QLabel(QStringLiteral("默认红色；背面与空白区域同样填充该颜色"),
                               colorGroup);
  colorHint->setWordWrap(true);
  colorHint->setMinimumWidth(140);
  colorLayout->addWidget(colorHint, 1);
  root->addWidget(colorGroup);

  auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel |
                                           QDialogButtonBox::Reset,
                                       dialog);
  root->addWidget(buttons);

  auto gather = [=, buttonColor]() {
    VehicleModelTransform value;
    value.offsetX = offsetX->value();
    value.offsetY = offsetY->value();
    value.offsetZ = offsetZ->value();
    value.roll = roll->value();
    value.pitch = pitch->value();
    value.yaw = yaw->value();
    value.scale = scale->value();
    value.color = buttonColor();
    value.baseLinkScale = baseLinkScale->value();
    return value;
  };
  const VehicleModelTransform original = current;
  auto preview = [this, gather]() { emit modelTransformChanged(gather()); };
  for (QDoubleSpinBox* spin : {offsetX, offsetY, offsetZ, roll, pitch, yaw, scale,
                               baseLinkScale}) {
    connect(spin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
            [preview](double) { preview(); });
  }
  connect(colorButton, &QPushButton::clicked, dialog,
          [colorButton, buttonColor, applyColorButton, preview]() {
            const QColor picked = QColorDialog::getColor(
                buttonColor(), colorButton->parentWidget(),
                QStringLiteral("选择车体显示颜色"));
            if (!picked.isValid()) return;
            colorButton->setProperty("chosenColor", picked);
            applyColorButton(picked);
            preview();
          });
  connect(buttons->button(QDialogButtonBox::Reset), &QPushButton::clicked, dialog,
          [=, colorButton, applyColorButton]() {
    offsetX->setValue(0.0);
    offsetY->setValue(0.0);
    offsetZ->setValue(0.0);
    roll->setValue(0.0);
    pitch->setValue(0.0);
    yaw->setValue(0.0);
    scale->setValue(1.0);
    baseLinkScale->setValue(1.0);
    colorButton->setProperty("chosenColor", QColor(255, 0, 0));
    applyColorButton(QColor(255, 0, 0));
    preview();
  });
  connect(buttons, &QDialogButtonBox::rejected, dialog, [this, original]() {
    emit modelTransformChanged(original);
    if (adjustDialog_) adjustDialog_->reject();
  });
  connect(buttons, &QDialogButtonBox::accepted, dialog, [this, gather]() {
    const VehicleModelTransform updated = gather();
    QSettings().setValue(kOffsetXKey, updated.offsetX);
    QSettings().setValue(kOffsetYKey, updated.offsetY);
    QSettings().setValue(kOffsetZKey, updated.offsetZ);
    QSettings().setValue(kRollKey, updated.roll);
    QSettings().setValue(kPitchKey, updated.pitch);
    QSettings().setValue(kYawKey, updated.yaw);
    QSettings().setValue(kScaleKey, updated.scale);
    QSettings().setValue(kScaleIsMultiplierKey, true);
    QSettings().setValue(kColorKey, updated.color.name(QColor::HexRgb));
    QSettings().setValue(kBaseLinkScaleKey, updated.baseLinkScale);
    emit modelTransformChanged(updated);
    if (adjustDialog_) adjustDialog_->accept();
  });

  // 只让“调整窗体”本身可拖动：按住提示文字或对话框空白处即可移动窗口。
  dialog->setProperty("windowDragSource", true);
  hint->setProperty("windowDragSource", true);
  auto* dragFilter = new WindowDragFilter(dialog);
  dialog->installEventFilter(dragFilter);
  hint->installEventFilter(dragFilter);

  connect(dialog, &QDialog::finished, this, [this](int) { adjustDialog_ = nullptr; });

  dialog->show();
}

}  // namespace forklift_nav

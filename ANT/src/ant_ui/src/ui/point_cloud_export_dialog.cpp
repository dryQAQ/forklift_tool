#include "ant_ui/ui/point_cloud_export_dialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>
#include <QWidget>

namespace ant_ui
{
namespace ui
{
namespace
{

QDoubleSpinBox* makeSpin(QWidget* parent, double minimum, double maximum, int decimals,
                         double step, const QString& suffix)
{
  auto* spin = new QDoubleSpinBox(parent);
  spin->setRange(minimum, maximum);
  spin->setDecimals(decimals);
  spin->setSingleStep(step);
  spin->setSuffix(suffix);
  spin->setKeyboardTracking(false);
  spin->setAccelerated(true);
  spin->setMinimumWidth(160);
  return spin;
}

}  // namespace

PointCloudExportDialog::PointCloudExportDialog(QWidget* parent) : AntDialog(parent)
{
  setObjectName(QStringLiteral("pointCloudExportDialog"));
  setDialogTitle(QStringLiteral("导出点云图"));
  setMinimumCardSize(QSize(600, 560));
  setResizable(false);
  setCloseOnMaskClick(false);
  buildUi();
}

void PointCloudExportDialog::buildUi()
{
  const view::PointCloudGridOptions defaults;
  QWidget* const body = bodyWidget();
  QVBoxLayout* const layout = contentLayout();
  layout->setContentsMargins(20, 14, 20, 14);
  layout->setSpacing(10);

  summaryLabel_ = new QLabel(body);
  summaryLabel_->setObjectName(QStringLiteral("pointCloudExportSummary"));
  summaryLabel_->setWordWrap(true);
  summaryLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  layout->addWidget(summaryLabel_);

  // ---- 输出文件 ----
  auto* outputGroup = new QGroupBox(QStringLiteral("输出文件"), body);
  auto* outputLayout = new QHBoxLayout(outputGroup);
  outputLayout->setContentsMargins(12, 10, 12, 10);
  outputLayout->setSpacing(8);
  pathEdit_ = new QLineEdit(outputGroup);
  pathEdit_->setObjectName(QStringLiteral("pointCloudExportPath"));
  pathEdit_->setPlaceholderText(QStringLiteral("选择或输入 .png 路径（JSON 写到同目录同名文件）"));
  outputLayout->addWidget(pathEdit_, 1);
  auto* browseButton = new QPushButton(QStringLiteral("浏览…"), outputGroup);
  browseButton->setObjectName(QStringLiteral("pointCloudExportBrowse"));
  outputLayout->addWidget(browseButton, 0);
  layout->addWidget(outputGroup);

  // ---- 转换参数 ----
  auto* paramsGroup = new QGroupBox(QStringLiteral("转换参数"), body);
  auto* form = new QFormLayout(paramsGroup);
  form->setContentsMargins(12, 10, 12, 10);
  form->setSpacing(6);

  resolution_ = makeSpin(paramsGroup, 0.005, 2.0, 3, 0.01, QStringLiteral(" m/px"));
  resolution_->setObjectName(QStringLiteral("pointCloudExportResolution"));
  resolution_->setValue(defaults.resolution);
  resolution_->setToolTip(QStringLiteral("每个像素代表的实际距离；0.05 m/px = 20 px/m"));
  form->addRow(QStringLiteral("分辨率："), resolution_);

  methodCombo_ = new QComboBox(paramsGroup);
  methodCombo_->setObjectName(QStringLiteral("pointCloudExportGroundMethod"));
  methodCombo_->addItem(QStringLiteral("渐进形态学（PMF）"), 0);
  methodCombo_->addItem(QStringLiteral("固定地面高度"), 1);
  form->addRow(QStringLiteral("地面方式："), methodCombo_);

  groundZ_ = makeSpin(paramsGroup, -1000.0, 1000.0, 3, 0.1, QStringLiteral(" m"));
  groundZ_->setObjectName(QStringLiteral("pointCloudExportGroundZ"));
  groundZ_->setValue(defaults.groundZ);
  groundZ_->setToolTip(QStringLiteral("固定地面高度模式下使用；PMF 模式忽略"));
  form->addRow(QStringLiteral("固定地面 Z："), groundZ_);

  groundThreshold_ =
      makeSpin(paramsGroup, 0.0, 10.0, 3, 0.05, QStringLiteral(" m"));
  groundThreshold_->setObjectName(QStringLiteral("pointCloudExportGroundThreshold"));
  groundThreshold_->setValue(defaults.groundThreshold);
  groundThreshold_->setToolTip(QStringLiteral("地面上方此高度内视为地面并去除"));
  form->addRow(QStringLiteral("地面阈值："), groundThreshold_);

  groundGrid_ = makeSpin(paramsGroup, 0.05, 10.0, 2, 0.1, QStringLiteral(" m"));
  groundGrid_->setObjectName(QStringLiteral("pointCloudExportGroundGrid"));
  groundGrid_->setValue(defaults.groundGrid);
  groundGrid_->setToolTip(QStringLiteral("PMF 格网边长；地图有离群点时增大"));
  form->addRow(QStringLiteral("地面网格："), groundGrid_);

  auto* maxHeightRow = new QWidget(paramsGroup);
  auto* maxHeightLayout = new QHBoxLayout(maxHeightRow);
  maxHeightLayout->setContentsMargins(0, 0, 0, 0);
  maxHeightLayout->setSpacing(8);
  maxHeightCheck_ = new QCheckBox(QStringLiteral("限制相对地面高度"), maxHeightRow);
  maxHeightCheck_->setObjectName(QStringLiteral("pointCloudExportMaxHeightEnabled"));
  maxHeightCheck_->setChecked(defaults.hasMaxHeight);
  maxHeight_ = makeSpin(maxHeightRow, 0.05, 50.0, 2, 0.1, QStringLiteral(" m"));
  maxHeight_->setObjectName(QStringLiteral("pointCloudExportMaxHeight"));
  maxHeight_->setValue(defaults.maxHeight);
  maxHeight_->setToolTip(QStringLiteral("只保留地面以上到这个高度的点；过滤天花板/高架"));
  maxHeightLayout->addWidget(maxHeightCheck_);
  maxHeightLayout->addWidget(maxHeight_, 1);
  form->addRow(QString(), maxHeightRow);

  padding_ = makeSpin(paramsGroup, 0.0, 50.0, 2, 0.5, QStringLiteral(" m"));
  padding_->setObjectName(QStringLiteral("pointCloudExportPadding"));
  padding_->setValue(defaults.padding);
  padding_->setToolTip(QStringLiteral("图片四周留白（米）"));
  form->addRow(QStringLiteral("四周留白："), padding_);

  layout->addWidget(paramsGroup);

  auto* note = new QLabel(
      QStringLiteral("输出为 8 位灰度 PNG：黑色=障碍，白色=仅表示没有障碍证据，"
                     "不代表已验证可通行。坐标/分辨率/统计同时写入同名 JSON。\n"
                     "导出不限制像素数：点云范围越大、m/px 越小，图片越大、导出越慢。"),
      body);
  note->setWordWrap(true);
  note->setStyleSheet(QStringLiteral("color: #666666;"));
  layout->addWidget(note);

  statusLabel_ = new QLabel(body);
  statusLabel_->setObjectName(QStringLiteral("pointCloudExportStatus"));
  statusLabel_->setWordWrap(true);
  statusLabel_->setVisible(false);
  layout->addWidget(statusLabel_);

  QHBoxLayout* const buttons = actionLayout();
  buttons->addStretch(1);
  auto* cancelButton = addActionButton(QStringLiteral("取消"),
                                       QStringLiteral("pointCloudExportCancel"),
                                       ActionRole::Secondary);
  auto* exportButton = addActionButton(QStringLiteral("导出"),
                                       QStringLiteral("pointCloudExportConfirm"),
                                       ActionRole::Primary);
  exportButton->setDefault(true);
  exportButton->setAutoDefault(true);

  connect(cancelButton, &QPushButton::clicked, this, &QDialog::reject);
  connect(browseButton, &QPushButton::clicked, this, &PointCloudExportDialog::browseOutput);
  connect(exportButton, &QPushButton::clicked, this,
          &PointCloudExportDialog::confirmAndAccept);
  connect(methodCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
          [this](int) { updateGroundZEnabled(); });
  connect(maxHeightCheck_, &QCheckBox::toggled, this,
          [this](bool) { updateMaxHeightEnabled(); });

  updateGroundZEnabled();
  updateMaxHeightEnabled();
}

void PointCloudExportDialog::setPointCloudSummary(int floor, const QString& source,
                                                  std::size_t points)
{
  const QString floorText =
      floor > 0 ? QStringLiteral("F%1").arg(floor) : QStringLiteral("全部楼层");
  summaryLabel_->setText(
      QStringLiteral("来源：%1 · %2 · %3 点\n"
                     "输出：同名 PNG（灰度障碍图）+ JSON（坐标/分辨率/统计）")
          .arg(source.isEmpty() ? QStringLiteral("点云") : source, floorText)
          .arg(static_cast<qulonglong>(points)));
}

void PointCloudExportDialog::setDefaultOutputPath(const QString& path)
{
  if (path.isEmpty())
  {
    return;
  }
  pathEdit_->setText(QDir::toNativeSeparators(path));
}

QString PointCloudExportDialog::outputPath() const
{
  QString path = pathEdit_->text().trimmed();
  if (path.isEmpty())
  {
    return QString();
  }
  if (QFileInfo(path).suffix().isEmpty())
  {
    path += QStringLiteral(".png");
  }
  return QDir::cleanPath(QFileInfo(path).absoluteFilePath());
}

view::PointCloudGridOptions PointCloudExportDialog::options() const
{
  view::PointCloudGridOptions options;
  options.resolution = resolution_->value();
  options.padding = padding_->value();
  options.fixedGround = methodCombo_->currentData().toInt() == 1;
  options.groundZ = groundZ_->value();
  options.groundThreshold = groundThreshold_->value();
  options.groundGrid = groundGrid_->value();
  options.hasMaxHeight = maxHeightCheck_->isChecked();
  options.maxHeight = maxHeight_->value();
  // 「导出图片」不再按像素数设上限：按用户填的分辨率与点云范围出图，只受内存限制。
  // （0 = 不限制；导入后自动出图仍用默认 2000 万，避免画布纹理被离群点撑爆。）
  options.maxCells = 0;
  return options;
}

void PointCloudExportDialog::browseOutput()
{
  const QString current = outputPath();
  const QString start = current.isEmpty()
                            ? QDir::homePath()
                            : QFileInfo(current).absolutePath();
  QString path = QFileDialog::getSaveFileName(
      this, QStringLiteral("保存点云栅格图"), start,
      QStringLiteral("PNG 图片 (*.png);;所有文件 (*)"));
  if (path.isEmpty())
  {
    return;
  }
  if (QFileInfo(path).suffix().isEmpty())
  {
    path += QStringLiteral(".png");
  }
  pathEdit_->setText(QDir::toNativeSeparators(path));
}

void PointCloudExportDialog::updateGroundZEnabled()
{
  groundZ_->setEnabled(methodCombo_->currentData().toInt() == 1);
}

void PointCloudExportDialog::updateMaxHeightEnabled()
{
  maxHeight_->setEnabled(maxHeightCheck_->isChecked());
}

void PointCloudExportDialog::confirmAndAccept()
{
  const QString path = outputPath();
  if (path.isEmpty())
  {
    setStatus(QStringLiteral("请先填写输出 PNG 路径。"), true);
    return;
  }
  if (QFileInfo(path).suffix().compare(QStringLiteral("png"), Qt::CaseInsensitive) != 0)
  {
    setStatus(QStringLiteral("输出文件扩展名必须是 .png。"), true);
    return;
  }
  if (QFile::exists(path))
  {
    const auto answer = QMessageBox::question(
        this, QStringLiteral("覆盖确认"),
        QStringLiteral("文件已存在，是否覆盖？\n%1").arg(QDir::toNativeSeparators(path)),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes)
    {
      return;
    }
  }
  setStatus(QString(), false);
  accept();
}

void PointCloudExportDialog::setStatus(const QString& text, bool error)
{
  statusLabel_->setText(text);
  statusLabel_->setVisible(!text.isEmpty());
  statusLabel_->setStyleSheet(error ? QStringLiteral("color: #c0392b;")
                                    : QStringLiteral("color: #555555;"));
}

}  // namespace ui
}  // namespace ant_ui

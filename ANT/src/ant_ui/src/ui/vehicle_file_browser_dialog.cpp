#include "ant_ui/ui/vehicle_file_browser_dialog.h"

#include <QPointer>

#include <QApplication>
#include <QCloseEvent>
#include <QDateTime>
#include <QDialog>
#include <QDir>
#include <QFileInfo>
#include <QFont>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTimer>
#include <QVBoxLayout>

#include "ant_ui/storage/remote_vehicle_fs.h"
#include "ant_ui/storage/config_store.h"
#include "ant_ui/view/point_cloud_grid_export.h"

namespace ant_ui
{
namespace ui
{
namespace
{

/** @brief 文本预览上限：只读查看用，不把大文件整个拉进来。 */
constexpr qint64 kMaxPreviewBytes = 512 * 1024;

QString fileNameOf(const QString& remotePath)
{
  return QFileInfo(remotePath).fileName();
}

}  // namespace

VehicleFileBrowserDialog::VehicleFileBrowserDialog(view::RemoteVehicleFs* fs, Purpose purpose,
                                                   const QString& initialPath, QWidget* parent)
  : VehicleFileBrowserDialog(fs, purpose, initialPath, fs ? ListEntries(
        [fs](const QString& path, view::IRemoteFs::ListCallback callback) {
          fs->listEntriesAsync(path, std::move(callback));
        }) : ListEntries(), parent)
{
}

VehicleFileBrowserDialog::VehicleFileBrowserDialog(Purpose purpose, ListEntries listEntries,
                                                   QWidget* parent)
  : VehicleFileBrowserDialog(nullptr, purpose, {}, std::move(listEntries), parent)
{
}

VehicleFileBrowserDialog::VehicleFileBrowserDialog(view::RemoteVehicleFs* fs, Purpose purpose,
                                                   const QString& initialPath, ListEntries listEntries,
                                                   QWidget* parent)
  : AntDialog(parent), fs_(fs), listEntries_(std::move(listEntries)), purpose_(purpose)
{
  setObjectName(QStringLiteral("vehicleFileBrowserDialog"));
  setDialogTitle(titleForPurpose(purpose_));
  setCardSize(QSize(980, 640));
  setMinimumCardSize(QSize(860, 540));
  setResizable(true);
  setCloseOnMaskClick(false);

  buildUi();
  connectSignals();

  if (!listEntries_)
  {
    setStatusError(QStringLiteral("车体文件服务不可用（未连接车体）"));
    updateState();
    return;
  }

  // 构造期间不要同步拉目录：先把窗口显示出来，再由事件循环发起第一次请求。
  // 这样车体响应慢时用户看到的是“正在读取”，而不是主界面卡住后才弹窗。
  const QString initial = normalizeRemotePath(initialPath);
  QTimer::singleShot(0, this, [this, initial]() {
    if (!navigateTo(initial) && !initial.isEmpty() &&
        lastListError_.contains(QStringLiteral("not-found")))
    {
      // 上次目录已被删除/改名：回退到根目录，而不是给用户一个空窗口。
      navigateTo(QString());
    }
  });
}

VehicleFileBrowserDialog::~VehicleFileBrowserDialog()
{
  if (busy_)
  {
    QApplication::restoreOverrideCursor();
  }
}

void VehicleFileBrowserDialog::buildUi()
{
  QWidget* const body = bodyWidget();
  auto* root = contentLayout();
  root->setContentsMargins(16, 12, 16, 12);
  root->setSpacing(8);

  auto* pathRow = new QHBoxLayout();
  pathLabel_ = new QLabel(displayRemotePath(QString()), body);
  pathLabel_->setTextFormat(Qt::PlainText);
  pathLabel_->setObjectName(QStringLiteral("vehicleFilePathLabel"));
  pathLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  pathLabel_->setStyleSheet(QStringLiteral("font-weight:600;"));
  pathRow->addWidget(pathLabel_, 1);

  upButton_ = new QPushButton(QStringLiteral("上一级"), body);
  upButton_->setObjectName(QStringLiteral("vehicleFileUpButton"));
  refreshButton_ = new QPushButton(QStringLiteral("刷新"), body);
  refreshButton_->setObjectName(QStringLiteral("vehicleFileRefreshButton"));
  pathRow->addWidget(upButton_);
  pathRow->addWidget(refreshButton_);
  root->addLayout(pathRow);

  table_ = new QTableWidget(0, 4, body);
  table_->setObjectName(QStringLiteral("vehicleFileTable"));
  table_->setHorizontalHeaderLabels({QStringLiteral("名称"), QStringLiteral("类型"),
                                     QStringLiteral("大小"), QStringLiteral("修改时间")});
  table_->verticalHeader()->setVisible(false);
  table_->setSelectionBehavior(QAbstractItemView::SelectRows);
  table_->setSelectionMode(QAbstractItemView::SingleSelection);
  table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  table_->setAlternatingRowColors(true);
  table_->setShowGrid(false);
  table_->setSortingEnabled(false);
  table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
  table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
  table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
  table_->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
  root->addWidget(table_, 1);

  detailLabel_ = new QLabel(body);
  detailLabel_->setTextFormat(Qt::PlainText);
  detailLabel_->setObjectName(QStringLiteral("vehicleFileDetailLabel"));
  detailLabel_->setWordWrap(true);
  root->addWidget(detailLabel_);

  statusLabel_ = new QLabel(body);
  statusLabel_->setTextFormat(Qt::PlainText);
  statusLabel_->setObjectName(QStringLiteral("vehicleFileStatusLabel"));
  statusLabel_->setWordWrap(true);
  setStatus(QStringLiteral("正在读取车体目录…"));
  root->addWidget(statusLabel_);

  QHBoxLayout* const bottom = actionLayout();
  bottom->addStretch(1);
  previewButton_ = addActionButton(QStringLiteral("预览…"),
                                   QStringLiteral("vehicleFilePreviewButton"),
                                   ActionRole::Secondary);
  importButton_ = addActionButton(QStringLiteral("导入"),
                                  QStringLiteral("vehicleFileImportButton"),
                                  ActionRole::Primary);
  importButton_->setDefault(true);
  closeButton_ = addActionButton(isImportMode() ? QStringLiteral("取消")
                                                : QStringLiteral("关闭"),
                                 QStringLiteral("vehicleFileCloseButton"),
                                 ActionRole::Secondary);

  if (isImportMode())
  {
    importButton_->show();
    previewButton_->hide();
  }
  else
  {
    importButton_->hide();
    previewButton_->show();
  }

  updateState();
}

void VehicleFileBrowserDialog::connectSignals()
{
  connect(upButton_, &QPushButton::clicked, this, [this]() {
    if (busy_ || currentPath_.isEmpty())
    {
      return;
    }
    const int slash = currentPath_.lastIndexOf(QLatin1Char('/'));
    navigateTo(slash < 0 ? QString() : currentPath_.left(slash));
  });
  connect(refreshButton_, &QPushButton::clicked, this, &VehicleFileBrowserDialog::refresh);
  connect(importButton_, &QPushButton::clicked, this,
          &VehicleFileBrowserDialog::confirmImport);
  connect(previewButton_, &QPushButton::clicked, this,
          &VehicleFileBrowserDialog::openPreview);
  connect(closeButton_, &QPushButton::clicked, this, &VehicleFileBrowserDialog::reject);
  connect(table_, &QTableWidget::itemSelectionChanged, this,
          &VehicleFileBrowserDialog::updateState);
  connect(table_, &QTableWidget::itemActivated, this, [this](QTableWidgetItem* item) {
    activateRow(item == nullptr ? -1 : table_->row(item));
  });
}

bool VehicleFileBrowserDialog::navigateTo(const QString& path)
{
  if (busy_ || !listEntries_)
  {
    return false;
  }

  const QString normalized = purpose_ == Purpose::ReceiveVehicleLogs ? path : normalizeRemotePath(path);
  setBusy(true);
  QPointer<VehicleFileBrowserDialog> guard(this);
  listEntries_(
      normalized,
      [guard, normalized](bool ok, const QList<view::FileEntry>& entries,
                          const QString& error) {
        if (!guard)
        {
          return;
        }
        guard->setBusy(false);
        if (!ok)
        {
          guard->loaded_ = false;
          guard->entries_.clear();
          guard->table_->setRowCount(0);
          guard->lastListError_ = error;
          guard->setStatusError(error.isEmpty() ? QStringLiteral("无法读取车体目录")
                                                : error);
          guard->updateState();
          return;
        }

        guard->loaded_ = true;
        guard->lastListError_.clear();
        guard->currentPath_ = normalized;
        guard->entries_ = entries;
        guard->populateTable();
        guard->pathLabel_->setText(guard->displayRemotePath(guard->currentPath_));
        if (guard->entries_.isEmpty())
        {
          guard->setStatus(
              QStringLiteral("目录为空：%1").arg(guard->displayRemotePath(guard->currentPath_)));
        }
        else
        {
          guard->setStatus(QStringLiteral("%1 个项目").arg(guard->entries_.size()));
        }
        guard->updateState();
      });
  return true;
}

void VehicleFileBrowserDialog::refresh()
{
  if (busy_ || !listEntries_)
  {
    return;
  }
  navigateTo(currentPath_);
}

void VehicleFileBrowserDialog::populateTable()
{
  table_->setRowCount(0);
  table_->setRowCount(entries_.size());

  for (int row = 0; row < entries_.size(); ++row)
  {
    const view::FileEntry& entry = entries_.at(row);
    auto* nameItem = new QTableWidgetItem(fileNameOf(entry.path));
    nameItem->setData(Qt::UserRole, entry.path);
    nameItem->setData(Qt::UserRole + 1, entry.isDirectory);
    nameItem->setFlags(nameItem->flags() & ~Qt::ItemIsEditable);
    if (entry.isDirectory)
    {
      QFont font = nameItem->font();
      font.setBold(true);
      nameItem->setFont(font);
    }
    table_->setItem(row, 0, nameItem);

    auto* typeItem = new QTableWidgetItem(describeType(entry.path, entry.isDirectory));
    typeItem->setFlags(typeItem->flags() & ~Qt::ItemIsEditable);
    table_->setItem(row, 1, typeItem);

    auto* sizeItem = new QTableWidgetItem(entry.isDirectory ? QStringLiteral("—")
                                                            : formatSize(entry.size));
    sizeItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    sizeItem->setFlags(sizeItem->flags() & ~Qt::ItemIsEditable);
    table_->setItem(row, 2, sizeItem);

    auto* timeItem = new QTableWidgetItem(formatTime(entry.modified));
    timeItem->setFlags(timeItem->flags() & ~Qt::ItemIsEditable);
    table_->setItem(row, 3, timeItem);
  }

  table_->clearSelection();
  table_->setCurrentItem(nullptr);
}

void VehicleFileBrowserDialog::updateState()
{
  const bool ready = static_cast<bool>(listEntries_);
  const bool has = hasSelection();
  upButton_->setEnabled(!busy_ && ready && !currentPath_.isEmpty());
  refreshButton_->setEnabled(!busy_ && ready);
  table_->setEnabled(!busy_ && ready);
  closeButton_->setEnabled(!busy_ || purpose_ == Purpose::ReceiveVehicleLogs);

  if (isImportMode())
  {
    importButton_->setVisible(true);
    previewButton_->hide();
    if (purpose_ == Purpose::ImportMap && !has)
    {
      importButton_->setText(QStringLiteral("导入当前目录"));
    }
    else if (purpose_ == Purpose::ImportMap)
    {
      // 新的保存模型只产生单个 .zip；这里明确区分“压缩包”和“目录”。
      importButton_->setText(selectedIsDirectory() ? QStringLiteral("导入选中目录")
                                                   : QStringLiteral("导入选中压缩包"));
    }
    else if (purpose_ == Purpose::SelectDirectory)
    {
      importButton_->setText(has ? QStringLiteral("切换到此目录")
                                 : QStringLiteral("切换到当前目录"));
    }
    else if (purpose_ == Purpose::SaveMapArchive || purpose_ == Purpose::SavePerceptionBundle ||
             purpose_ == Purpose::SaveLogArchive)
    {
      importButton_->setText(has ? QStringLiteral("保存到此目录")
                                 : QStringLiteral("保存到当前目录"));
    }
    else if (purpose_ == Purpose::ReceiveVehicleLogs)
    {
      importButton_->setText(!has ? QStringLiteral("接收当前目录")
                                : selectedIsDirectory() ? QStringLiteral("接收选中目录")
                                                        : QStringLiteral("接收选中文件"));
    }
    else if (purpose_ == Purpose::ImportPerceptionBundle)
    {
      if (!has)
      {
        importButton_->setText(currentPath_.isEmpty() ? QStringLiteral("导入配置包")
                                                       : QStringLiteral("导入当前文件夹"));
      }
      else
      {
        importButton_->setText(selectedIsDirectory() ? QStringLiteral("导入选中文件夹")
                                                     : QStringLiteral("导入选中压缩包"));
      }
    }
    else
    {
      importButton_->setText(QStringLiteral("导入"));
    }
    importButton_->setEnabled(!busy_ && canImportSelection());
  }
  else
  {
    importButton_->hide();
    previewButton_->setVisible(true);
    previewButton_->setEnabled(canPreviewSelection());
  }

  if (has)
  {
    const view::FileEntry& entry = entries_.at(selectedRow());
    detailLabel_->setText(
        QStringLiteral("%1 · %2 · %3 · %4")
            .arg(displayRemotePath(entry.path), describeType(entry.path, entry.isDirectory),
                 entry.isDirectory ? QStringLiteral("—") : formatSize(entry.size),
                 formatTime(entry.modified)));
  }
  else
  {
    detailLabel_->setText(loaded_ ? importHint() : QStringLiteral("正在读取车体目录…"));
  }
}

void VehicleFileBrowserDialog::activateRow(int row)
{
  if (busy_ || row < 0 || row >= entries_.size())
  {
    return;
  }
  const view::FileEntry& entry = entries_.at(row);
  if (entry.isDirectory)
  {
    navigateTo(entry.path);
    return;
  }
  if (!isImportMode())
  {
    openPreview();
    return;
  }
  if (isImportable(purpose_, entry.path, false))
  {
    accept();
  }
  else
  {
    setStatusError(importHint());
  }
}

void VehicleFileBrowserDialog::openPreview()
{
  if (!canPreviewSelection())
  {
    return;
  }
  const int row = selectedRow();
  if (row < 0 || row >= entries_.size())
  {
    return;
  }
  const view::FileEntry entry = entries_.at(row);
  if (!isPreviewableText(entry.path, entry.size))
  {
    showFileInfo(entry);
    return;
  }

  setBusy(true);
  QPointer<VehicleFileBrowserDialog> guard(this);
  fs_->readAsync(
      entry.path,
      [guard, entry](bool ok, const QByteArray& content, const QString& error) {
        if (!guard)
        {
          return;
        }
        guard->setBusy(false);
        if (!ok)
        {
          guard->setStatusError(error);
          QMessageBox::warning(guard, QStringLiteral("读取失败"), error);
          return;
        }
        guard->setStatus(QStringLiteral("已读取 %1 字节（只读）").arg(content.size()));
        guard->showPreviewDialog(entry.path, content);
      });
}

void VehicleFileBrowserDialog::confirmImport()
{
  if (busy_)
  {
    return;
  }
  if (!canImportSelection())
  {
    setStatusError(importHint());
    return;
  }
  accept();
}

void VehicleFileBrowserDialog::setBusy(bool busy)
{
  if (busy_ == busy)
  {
    return;
  }
  busy_ = busy;
  setCloseButtonEnabled(!busy_ || purpose_ == Purpose::ReceiveVehicleLogs);
  if (busy_)
  {
    QApplication::setOverrideCursor(Qt::WaitCursor);
    setStatus(QStringLiteral("正在读取车体文件…"));
  }
  else
  {
    QApplication::restoreOverrideCursor();
  }
  updateState();
}

void VehicleFileBrowserDialog::setStatus(const QString& text)
{
  if (statusLabel_ == nullptr)
  {
    return;
  }
  statusLabel_->setStyleSheet(QStringLiteral("color:#526274;"));
  statusLabel_->setText(text);
}

void VehicleFileBrowserDialog::setStatusError(const QString& text)
{
  if (statusLabel_ == nullptr)
  {
    return;
  }
  statusLabel_->setStyleSheet(QStringLiteral("color:#c62828;"));
  statusLabel_->setText(text);
}

void VehicleFileBrowserDialog::showFileInfo(const view::FileEntry& entry)
{
  const QString text = QStringLiteral(
                           "路径：%1\n类型：%2\n大小：%3\n修改时间：%4\n\n"
                           "只读浏览：该文件不是可预览的文本文件，未读取内容。")
                           .arg(displayRemotePath(entry.path),
                                describeType(entry.path, entry.isDirectory),
                                entry.isDirectory ? QStringLiteral("—") : formatSize(entry.size),
                                formatTime(entry.modified));
  QMessageBox::information(this, QStringLiteral("文件信息"), text);
}

void VehicleFileBrowserDialog::showPreviewDialog(const QString& path, const QByteArray& content)
{
  // 用浏览器所在顶层窗口做父级：预览 overlay 覆盖整块主窗口并排在浏览器
  // overlay 之上，避免“父级被遮罩盖住”的 z-order 歧义。
  AntDialog preview(window());
  preview.setObjectName(QStringLiteral("vehicleFilePreviewDialog"));
  preview.setDialogTitle(QStringLiteral("只读预览 - %1").arg(fileNameOf(path)));
  preview.setCardSize(QSize(900, 600));
  preview.setMinimumCardSize(QSize(640, 420));
  preview.setResizable(true);
  preview.setCloseOnMaskClick(true);

  QWidget* const body = preview.bodyWidget();
  auto* layout = preview.contentLayout();
  layout->setContentsMargins(16, 12, 16, 12);
  layout->setSpacing(8);

  auto* header = new QLabel(displayRemotePath(path), body);
  header->setTextInteractionFlags(Qt::TextSelectableByMouse);
  header->setStyleSheet(QStringLiteral("font-weight:600;"));
  layout->addWidget(header);

  auto* text = new QPlainTextEdit(body);
  text->setReadOnly(true);
  text->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
  text->setPlainText(QString::fromUtf8(content));
  layout->addWidget(text, 1);

  QPushButton* close = preview.addActionButton(QStringLiteral("关闭"),
                                               QStringLiteral("vehicleFilePreviewCloseButton"),
                                               ActionRole::Secondary);
  preview.actionLayout()->insertStretch(0, 1);
  connect(close, &QPushButton::clicked, &preview, &QDialog::accept);

  preview.exec();
}

bool VehicleFileBrowserDialog::hasSelection() const
{
  return selectedRow() >= 0;
}

int VehicleFileBrowserDialog::selectedRow() const
{
  if (table_ == nullptr)
  {
    return -1;
  }
  const int row = table_->currentRow();
  return (row >= 0 && row < entries_.size()) ? row : -1;
}

QString VehicleFileBrowserDialog::selectedPath() const
{
  const int row = selectedRow();
  if (row < 0)
  {
    return {};
  }
  const QTableWidgetItem* item = table_->item(row, 0);
  return item == nullptr ? QString() : item->data(Qt::UserRole).toString();
}

bool VehicleFileBrowserDialog::selectedIsDirectory() const
{
  const int row = selectedRow();
  if (row < 0)
  {
    return false;
  }
  const QTableWidgetItem* item = table_->item(row, 0);
  return item != nullptr && item->data(Qt::UserRole + 1).toBool();
}

bool VehicleFileBrowserDialog::canImportSelection() const
{
  if (!isImportMode() || busy_ || !loaded_ || !listEntries_)
  {
    return false;
  }
  if (purpose_ == Purpose::ImportMap)
  {
    // 地图允许「当前目录」（六文件目录形式），也允许选中一个 .zip 压缩包。
    if (!hasSelection())
    {
      return true;
    }
    return isImportable(purpose_, selectedPath(), selectedIsDirectory());
  }
  if (purpose_ == Purpose::ReceiveVehicleLogs)
  {
    return true;
  }
  if (purpose_ == Purpose::ImportPerceptionBundle)
  {
    // 未选中任何条目时把当前文件夹当作配置目录导入；选中 .zip 或文件夹也可以。
    if (!hasSelection())
    {
      return !currentPath_.isEmpty();
    }
    return isImportable(purpose_, selectedPath(), selectedIsDirectory());
  }
  if (purpose_ == Purpose::SelectDirectory || purpose_ == Purpose::SaveMapArchive ||
      purpose_ == Purpose::SavePerceptionBundle || purpose_ == Purpose::SaveLogArchive)
  {
    // 保存目标必须是目录（压缩包文件名由调用方另问）。
    return !hasSelection() || selectedIsDirectory();
  }
  if (!hasSelection())
  {
    return false;
  }
  return isImportable(purpose_, selectedPath(), selectedIsDirectory());
}

bool VehicleFileBrowserDialog::canPreviewSelection() const
{
  return !isImportMode() && !busy_ && loaded_ && fs_ != nullptr && hasSelection() &&
         !selectedIsDirectory();
}

bool VehicleFileBrowserDialog::entriesContainStl() const
{
  for (const view::FileEntry& entry : entries_)
  {
    if (!entry.isDirectory &&
        QFileInfo(entry.path).suffix().compare(QLatin1String("stl"), Qt::CaseInsensitive) == 0)
    {
      return true;
    }
  }
  return false;
}

QString VehicleFileBrowserDialog::importHint() const
{
  switch (purpose_)
  {
    case Purpose::Browse:
      return QStringLiteral("只读浏览：不会修改车体文件；双击文本文件可只读预览。");
    case Purpose::ReceiveVehicleLogs:
      return QStringLiteral("选择车体上的日志文件或目录。接收目录时会保留子目录结构。");
    case Purpose::ImportMap:
      if (hasSelection() && !selectedIsDirectory() &&
          !isImportable(purpose_, selectedPath(), false))
      {
        return QStringLiteral("地图只支持目录或 .zip 压缩包（当前选择不可导入）。");
      }
      if (hasSelection() && !selectedIsDirectory())
      {
        return QStringLiteral("将导入选中的地图压缩包：%1")
            .arg(displayRemotePath(selectedPath()));
      }
      if (hasSelection())
      {
        return QStringLiteral("将导入选中目录：%1").arg(displayRemotePath(selectedPath()));
      }
      return QStringLiteral("未选择时导入当前目录（六文件地图）：%1；"
                            "选中一个 .zip 则导入该地图压缩包")
          .arg(displayRemotePath(currentPath_));
    case Purpose::SaveMapArchive:
      if (hasSelection() && !selectedIsDirectory())
      {
        return QStringLiteral("保存位置必须是目录（当前选中的是文件）；"
                              "文件名在下一步输入，只写一个 .zip 压缩包。");
      }
      if (hasSelection())
      {
        return QStringLiteral("地图压缩包将保存到选中目录：%1（只写一个 .zip 文件）")
            .arg(displayRemotePath(selectedPath()));
      }
      return QStringLiteral("地图压缩包将保存到当前目录：%1（只写一个 .zip 文件）")
          .arg(displayRemotePath(currentPath_));
    case Purpose::ImportPerceptionBundle:
      if (hasSelection() && !isImportable(purpose_, selectedPath(), selectedIsDirectory()))
      {
        return QStringLiteral("感知配置包只支持 .zip 压缩包或文件夹（当前选择不可导入）。");
      }
      if (hasSelection() && selectedIsDirectory())
      {
        return QStringLiteral("将导入选中的感知配置文件夹：%1")
            .arg(displayRemotePath(selectedPath()));
      }
      if (hasSelection())
      {
        return QStringLiteral("将导入选中的感知配置包：%1")
            .arg(displayRemotePath(selectedPath()));
      }
      if (currentPath_.isEmpty())
      {
        return QStringLiteral("请选择一个 .zip 压缩包或配置文件夹；"
                              "进入配置文件夹后也可直接点「导入当前文件夹」。");
      }
      return QStringLiteral("未选中条目时导入当前文件夹：%1；"
                            "也可以先选中一个 .zip 压缩包或配置文件夹。")
          .arg(displayRemotePath(currentPath_));
    case Purpose::SavePerceptionBundle:
    case Purpose::SaveLogArchive:
    {
      if (hasSelection() && !selectedIsDirectory())
      {
        return QStringLiteral("保存位置必须是目录（当前选中的是文件）；"
                              "文件名在下一步输入，只写一个 .zip 压缩包。");
      }
      const QString package = purpose_ == Purpose::SaveLogArchive ? QStringLiteral("日志压缩包")
                                                                 : QStringLiteral("感知配置包");
      const bool selected = hasSelection();
      return (selected ? QStringLiteral("%1将保存到选中目录：%2（只写一个 .zip 文件）")
                       : QStringLiteral("%1将保存到当前目录：%2（只写一个 .zip 文件）"))
          .arg(package, displayRemotePath(selected ? selectedPath() : currentPath_));
    }
    case Purpose::SelectDirectory:
      if (hasSelection() && !selectedIsDirectory())
      {
        return QStringLiteral("切换目标必须是目录（当前选中的是文件）。");
      }
      if (hasSelection())
      {
        return QStringLiteral("切换后当前地图写入选中车体目录：%1（只写六个地图 JSON，"
                              "车体侧覆盖前自动备份）")
            .arg(displayRemotePath(selectedPath()));
      }
      return QStringLiteral("切换后当前地图写入当前车体目录：%1（只写六个地图 JSON，"
                            "车体侧覆盖前自动备份）")
          .arg(displayRemotePath(currentPath_));
    case Purpose::ImportModel:
      if (hasSelection() && !isImportable(purpose_, selectedPath(), selectedIsDirectory()))
      {
        return QStringLiteral("模型只支持 .stl 文件（当前选择不可导入）；"
                              "车体模型通常在 PARAM/ 下（如 PARAM/叉车01.STL）。");
      }
      if (!entriesContainStl())
      {
        // 首次导入最容易卡在这里：模型不在上次点云目录，用户以为“找不到文件”。
        // 浏览器默认已经进 PARAM；若 PARAM 也不可见，这里说明车体 fs_root 的要求。
        return QStringLiteral("当前目录没有 .stl 文件；车体模型通常在 PARAM/ 下"
                              "（如 PARAM/叉车01.STL，需车体 bus.yaml 的 fs_root 覆盖 ~/work）。");
      }
      return QStringLiteral("请选择要导入的 .stl 车体模型文件。");
    case Purpose::ImportPointCloud:
      if (ant_ui::view::ConfigStore::pointCloudImageImportFormat() == 1)
      {
        if (hasSelection() && !isImportable(purpose_, selectedPath(), selectedIsDirectory()))
        {
          return QStringLiteral(
              "点云图导入格式=1：只接受由 pcd转png 生成的 .png 图片"
              "（当前选择不可导入）。");
        }
        return QStringLiteral(
            "请选择由 pcd转png 生成的 .png 点云图；普通 PNG/JPEG/JSON/PCD 会被拒绝。");
      }
      if (hasSelection() && !isImportable(purpose_, selectedPath(), selectedIsDirectory()))
      {
        return QStringLiteral("点云图支持 .pcd / .ply、常见光栅图片，"
                              "或图片和同名坐标 JSON（当前选择不可导入）。");
      }
      return QStringLiteral("请选择要导入的 .pcd/.ply 点云，或带世界坐标的图片点云图。");
  }
  return QString();
}

void VehicleFileBrowserDialog::closeEvent(QCloseEvent* event)
{
  if (busy_ && purpose_ != Purpose::ReceiveVehicleLogs)
  {
    event->ignore();
    return;
  }
  QDialog::closeEvent(event);
}

void VehicleFileBrowserDialog::reject()
{
  if (busy_ && purpose_ != Purpose::ReceiveVehicleLogs)
  {
    return;
  }
  QDialog::reject();
}

QString VehicleFileBrowserDialog::importPath() const
{
  if (!isImportMode())
  {
    return {};
  }
  if (purpose_ == Purpose::ImportMap || purpose_ == Purpose::ImportPerceptionBundle ||
      purpose_ == Purpose::ReceiveVehicleLogs)
  {
    // 选中 .zip 时返回文件本身，由调用方按文件/文件夹分派导入；否则返回目录。
    if (hasSelection() && !selectedIsDirectory())
    {
      return selectedPath();
    }
    return hasSelection() && selectedIsDirectory() ? selectedPath() : currentPath_;
  }
  if (purpose_ == Purpose::SelectDirectory || purpose_ == Purpose::SaveMapArchive ||
      purpose_ == Purpose::SavePerceptionBundle || purpose_ == Purpose::SaveLogArchive)
  {
    return hasSelection() && selectedIsDirectory() ? selectedPath() : currentPath_;
  }
  return hasSelection() ? selectedPath() : QString();
}

QString VehicleFileBrowserDialog::normalizeRemotePath(const QString& path)
{
  const QString trimmed = path.trimmed();
  if (trimmed.isEmpty())
  {
    return {};
  }
  if (trimmed.contains(QLatin1Char('\\')) || QDir::isAbsolutePath(trimmed) ||
      trimmed.startsWith(QLatin1Char('/')))
  {
    return {};
  }

  QStringList parts = trimmed.split(QLatin1Char('/'), QString::SkipEmptyParts);
  QStringList normalized;
  normalized.reserve(parts.size());
  for (const QString& part : parts)
  {
    if (part == QStringLiteral("."))
    {
      continue;
    }
    if (part == QStringLiteral(".."))
    {
      return {};
    }
    normalized.append(part);
  }
  return normalized.join(QLatin1Char('/'));
}

bool VehicleFileBrowserDialog::isImportable(Purpose purpose, const QString& path,
                                            bool isDirectory)
{
  if (purpose == Purpose::Browse)
  {
    return false;
  }
  if (purpose == Purpose::ReceiveVehicleLogs)
  {
    return isDirectory || !path.isEmpty();
  }
  if (purpose == Purpose::ImportMap)
  {
    // 目录 = 旧的六文件形式；.zip = 新的单文件地图压缩包。
    return isDirectory ||
           (!path.isEmpty() &&
            QFileInfo(path).suffix().compare(QStringLiteral("zip"), Qt::CaseInsensitive) == 0);
  }
  if (purpose == Purpose::ImportPerceptionBundle)
  {
    // 文件夹 = 完整的感知配置目录；.zip = 打包好的配置包。
    return isDirectory ||
           (!path.isEmpty() &&
            QFileInfo(path).suffix().compare(QStringLiteral("zip"), Qt::CaseInsensitive) == 0);
  }
  if (purpose == Purpose::SelectDirectory || purpose == Purpose::SaveMapArchive ||
      purpose == Purpose::SavePerceptionBundle || purpose == Purpose::SaveLogArchive)
  {
    return isDirectory;
  }
  if (isDirectory || path.isEmpty())
  {
    return false;
  }
  const QString suffix = QFileInfo(path).suffix().toLower();
  if (purpose == Purpose::ImportModel)
  {
    return suffix == QStringLiteral("stl");
  }
  if (purpose == Purpose::ImportPointCloud)
  {
    // 点云图导入格式=1：只接受 pcd转png 的 PNG（内容校验在导入时进行）。
    if (ant_ui::view::ConfigStore::pointCloudImageImportFormat() == 1)
    {
      return suffix == QStringLiteral("png");
    }
    return suffix == QStringLiteral("pcd") || suffix == QStringLiteral("ply") ||
           ant_ui::view::isPointCloudRasterImageSuffix(suffix) ||
           suffix == QStringLiteral("json");
  }
  return false;
}

bool VehicleFileBrowserDialog::isPreviewableText(const QString& path, qint64 size)
{
  if (size < 0 || size > kMaxPreviewBytes)
  {
    return false;
  }
  static const QStringList suffixes = {
      QStringLiteral("json"), QStringLiteral("yaml"), QStringLiteral("yml"),
      QStringLiteral("txt"),  QStringLiteral("md"),   QStringLiteral("csv"),
      QStringLiteral("ini"),  QStringLiteral("cfg"),  QStringLiteral("conf"),
      QStringLiteral("log"),  QStringLiteral("xml")};
  return suffixes.contains(QFileInfo(path).suffix().toLower());
}

QString VehicleFileBrowserDialog::titleForPurpose(Purpose purpose)
{
  switch (purpose)
  {
    case Purpose::Browse:
      return QStringLiteral("查看车体文件（只读）");
    case Purpose::ImportMap:
      return QStringLiteral("从车体导入地图");
    case Purpose::SelectDirectory:
      return QStringLiteral("切换车体文件：选择车体目录");
    case Purpose::SaveMapArchive:
      return QStringLiteral("保存地图压缩包：选择车体目录");
    case Purpose::ImportPerceptionBundle:
      return QStringLiteral("从车体导入感知配置包（ZIP 或文件夹）");
    case Purpose::SavePerceptionBundle:
      return QStringLiteral("导出感知配置包到车体：选择保存目录");
    case Purpose::SaveLogArchive:
      return QStringLiteral("导出日志到车体：选择保存目录");
    case Purpose::ReceiveVehicleLogs:
      return QStringLiteral("接收车体日志：选择车体文件或目录");
    case Purpose::ImportModel:
      return QStringLiteral("从车体导入模型");
    case Purpose::ImportPointCloud:
      return QStringLiteral("从车体导入点云图");
  }
  return QStringLiteral("车体文件");
}

QString VehicleFileBrowserDialog::displayRemotePath(const QString& path) const
{
  return (purpose_ == Purpose::ReceiveVehicleLogs ? QStringLiteral("vehicle-log:/")
                                                 : QStringLiteral("vehicle:/")) + path;
}

QString VehicleFileBrowserDialog::describeType(const QString& path, bool isDirectory)
{
  if (isDirectory)
  {
    return QStringLiteral("文件夹");
  }
  const QString suffix = QFileInfo(path).suffix().toLower();
  if (suffix == QStringLiteral("json"))
  {
    return QStringLiteral("JSON");
  }
  if (suffix == QStringLiteral("zip"))
  {
    return QStringLiteral("ZIP 压缩包");
  }
  if (suffix == QStringLiteral("stl"))
  {
    return QStringLiteral("STL 模型");
  }
  if (suffix == QStringLiteral("pcd") || suffix == QStringLiteral("ply"))
  {
    return QStringLiteral("点云") + QStringLiteral("（%1）").arg(suffix.toUpper());
  }
  if (ant_ui::view::isPointCloudRasterImageSuffix(suffix))
  {
    return QStringLiteral("点云图（%1）").arg(suffix.toUpper());
  }
  if (suffix == QStringLiteral("json"))
  {
    return QStringLiteral("JSON（点云图坐标/数据）");
  }
  return suffix.isEmpty() ? QStringLiteral("文件") : suffix.toUpper() + QStringLiteral(" 文件");
}

QString VehicleFileBrowserDialog::formatSize(qint64 bytes)
{
  if (bytes < 0)
  {
    return QStringLiteral("—");
  }
  const double value = static_cast<double>(bytes);
  if (bytes < 1024)
  {
    return QStringLiteral("%1 B").arg(bytes);
  }
  if (bytes < 1024 * 1024)
  {
    return QStringLiteral("%1 KB").arg(value / 1024.0, 0, 'f', 1);
  }
  if (bytes < qint64(1024) * 1024 * 1024)
  {
    return QStringLiteral("%1 MB").arg(value / (1024.0 * 1024.0), 0, 'f', 1);
  }
  return QStringLiteral("%1 GB").arg(value / (1024.0 * 1024.0 * 1024.0), 0, 'f', 1);
}

QString VehicleFileBrowserDialog::formatTime(const QDateTime& time)
{
  return time.isValid() ? QLocale().toString(time, QLocale::ShortFormat) : QStringLiteral("—");
}

}  // namespace ui
}  // namespace ant_ui

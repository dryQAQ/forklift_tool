/**
 * @file vehicle_file_browser_dialog.h
 * @brief 车体文件浏览器（只读）与「导入地图/模型/点云 / 选择保存目录」对话框
 *
 * 只通过 `RemoteVehicleFs` 的 list/read 访问车体，不提供任何写、删、改名入口。
 * 「查看文件」以 Browse 模式打开；「导入」的三个入口分别以 ImportMap /
 * ImportModel / ImportPointCloud 打开，确认后由 MainWindow 负责真正的导入。
 * SelectDirectory 供部署工具页「切换车体文件」选择目标目录：只选目录、不写文件，
 * 真正的写入由调用方通过文件服务完成。
 */
#ifndef ANT_UI_UI_VEHICLE_FILE_BROWSER_DIALOG_H
#define ANT_UI_UI_VEHICLE_FILE_BROWSER_DIALOG_H

#include <QList>
#include <QString>

#include <functional>

#include "ant_ui/storage/remote_fs.h"
#include "ant_ui/ui/ant_dialog.h"

class QCloseEvent;
class QLabel;
class QPushButton;
class QTableWidget;

namespace ant_ui
{
namespace view
{
class RemoteVehicleFs;
}  // namespace view

namespace ui
{

class VehicleFileBrowserDialog final : public AntDialog
{
  Q_OBJECT

public:
  enum class Purpose
  {
    Browse,
    /**
     * @brief 导入地图：**目录或 .zip 压缩包**都可选。
     *
     * 目录 = 旧的六文件形式；.zip = 新的单文件地图压缩包（内部平铺六个 JSON）。
     * 调用方按 `importPath()` 的后缀分派目录导入或 zip 导入。
     */
    ImportMap,
    ImportModel,
    ImportPointCloud,
    /** 切换车体文件时选择目标目录：只返回目录，不触发导入。 */
    SelectDirectory,
    /**
     * @brief 保存地图压缩包：只选目录，文件名由调用方另问。
     *
     * 真正写入由调用方通过文件服务完成（单个 .zip 文件）。
     */
    SaveMapArchive,
    /** 导入感知配置包：可选择车体上的 .zip 压缩包或整个感知配置文件夹。 */
    ImportPerceptionBundle,
    /** 导出感知配置包到车体：只选保存目录，文件名由调用方另问。 */
    SavePerceptionBundle,
    /** 导出日志到车体：只选保存目录，文件名由调用方另问。 */
    SaveLogArchive,
    ReceiveVehicleLogs,
  };

  using ListEntries = std::function<void(const QString&, view::IRemoteFs::ListCallback)>;
  /**
   * @param fs 已连接的车体文件系统（不接管所有权）。
   * @param purpose 浏览或某一种导入；决定标题、可选文件类型与底部按钮。
   * @param initialPath 上次浏览的目录（相对 fs_root）；失效时回退到根目录。
   */
  explicit VehicleFileBrowserDialog(view::RemoteVehicleFs* fs, Purpose purpose,
                                    const QString& initialPath = QString(),
                                    QWidget* parent = nullptr);
  VehicleFileBrowserDialog(Purpose purpose, ListEntries listEntries, QWidget* parent = nullptr);
  ~VehicleFileBrowserDialog() override;

  Purpose purpose() const { return purpose_; }
  bool isImportMode() const { return purpose_ != Purpose::Browse; }

  /** @brief 当前目录（相对 fs_root，根目录为空字符串）。 */
  QString currentDirectory() const { return currentPath_; }

  /**
   * @brief 导入/选目录模式确认后的车体路径。
   *
   * 地图：选中的目录或选中的 .zip 文件；未选中任何行时返回当前目录
   * （允许根目录本身是地图/保存目标）。
   * SelectDirectory / SaveMapArchive：选中的目录；未选中时返回当前目录。
   * 感知配置包导入：选中的 .zip 或目录；未选中时返回当前目录（作为配置文件夹导入）。
   * 模型/点云：选中的文件路径。浏览模式返回空。
   */
  QString importPath() const;

  /** @brief 规范化车体相对路径；绝对路径、反斜杠和 `..` 返回空。 */
  static QString normalizeRemotePath(const QString& path);

  /**
   * @brief 当前选择是否符合目的。
   *
   * 地图 = 目录或 `.zip`；保存压缩包 = 目录；模型 = `.stl`；
   * 感知配置包导入 = `.zip` 文件或文件夹；感知配置包导出 = 目录；
   * 点云 = `.pcd/.ply/.png/.json`；当 `deployment.pointcloud_image_import_format=1`
   * 时只允许 `.png`（是否 pcd转png 的产物由导入端按 PNG 内嵌元数据校验）。
   */
  static bool isImportable(Purpose purpose, const QString& path, bool isDirectory);

  /** @brief 是否适合做只读文本预览（按扩展名与大小上限）。 */
  static bool isPreviewableText(const QString& path, qint64 size);

protected:
  void closeEvent(QCloseEvent* event) override;
  void reject() override;

private:
  VehicleFileBrowserDialog(view::RemoteVehicleFs* fs, Purpose purpose,
                           const QString& initialPath, ListEntries listEntries, QWidget* parent);
  void buildUi();
  void connectSignals();
  bool navigateTo(const QString& path);
  void refresh();
  void populateTable();
  void updateState();
  void activateRow(int row);
  void openPreview();
  void confirmImport();
  void setBusy(bool busy);
  void setStatus(const QString& text);
  void setStatusError(const QString& text);
  void showFileInfo(const view::FileEntry& entry);
  void showPreviewDialog(const QString& path, const QByteArray& content);

  bool hasSelection() const;
  int selectedRow() const;
  QString selectedPath() const;
  bool selectedIsDirectory() const;
  bool canImportSelection() const;
  bool canPreviewSelection() const;
  /** @brief 当前目录列表里是否至少有一个 `.stl`（模型导入提示用）。 */
  bool entriesContainStl() const;
  QString importHint() const;

  static QString titleForPurpose(Purpose purpose);
  QString displayRemotePath(const QString& path) const;
  static QString describeType(const QString& path, bool isDirectory);
  static QString formatSize(qint64 bytes);
  static QString formatTime(const QDateTime& time);

  view::RemoteVehicleFs* fs_{nullptr};
  ListEntries listEntries_;
  Purpose purpose_{Purpose::Browse};
  QString currentPath_;
  QString lastListError_;
  QList<view::FileEntry> entries_;
  bool busy_{false};
  /** 至少成功读过一次目录后才允许导入，避免首次请求尚未返回就点到“导入当前目录”。 */
  bool loaded_{false};

  QLabel* pathLabel_{nullptr};
  QLabel* detailLabel_{nullptr};
  QLabel* statusLabel_{nullptr};
  QTableWidget* table_{nullptr};
  QPushButton* upButton_{nullptr};
  QPushButton* refreshButton_{nullptr};
  QPushButton* importButton_{nullptr};
  QPushButton* previewButton_{nullptr};
  QPushButton* closeButton_{nullptr};
};

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_VEHICLE_FILE_BROWSER_DIALOG_H

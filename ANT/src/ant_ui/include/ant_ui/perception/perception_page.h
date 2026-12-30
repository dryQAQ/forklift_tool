/**
 * @file perception_page.h
 * @brief 嵌入 ANT 模块页签的感知控制台。
 *
 * 页面只依赖 PerceptionController/本地仓库与 OpenGL 场景，不依赖 ROS。
 */
#ifndef ANT_UI_PERCEPTION_PERCEPTION_PAGE_H
#define ANT_UI_PERCEPTION_PERCEPTION_PAGE_H

#include "ant_ui/perception/perception_controller.h"
#include "ant_ui/perception/perception_cloud_stream.h"
#include "ant_ui/perception/perception_local_store.h"
#include "ant_ui/perception/perception_profile_store.h"
#include "ant_ui/perception/perception_types.h"
#include "ant_ui/storage/remote_fs.h"

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QVector>
#include <QWidget>

#include <functional>
#include <memory>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QGridLayout;
class QFrame;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QPlainTextEdit;
class QPushButton;
class QShowEvent;
class QStackedWidget;
class QTabWidget;
class QTableWidget;
class QTimer;
class QVBoxLayout;

namespace ant_ui
{
namespace view
{
class IRemoteFs;
}
namespace ui
{
struct RegionPalette;
}
namespace perception
{

class PerceptionBoxEditor;
class PerceptionSceneWidget;

class PerceptionPage final : public QWidget
{
  Q_OBJECT

public:
  explicit PerceptionPage(QWidget* parent = nullptr);
  ~PerceptionPage() override;

  void applyUiTheme(const ui::RegionPalette& properties, const ui::RegionPalette& sidebar,
                    const ui::RegionPalette& toolbar);

  PerceptionController* controller() const { return controller_; }
  void setGatewayConnected(bool connected);
  void setGatewayPong(const QJsonObject& pongContent);
  void handleGatewayFrame(const QJsonObject& envelope);
  void handleCloudFrame(const QByteArray& body, int channel);
  std::shared_ptr<PerceptionCloudStream> cloudStream() const { return cloudStream_; }
  void clearTopicClouds();
  /** 按 QSettings 中上次导入的车体模型记录刷新三维场景。 */
  void reloadVehicleModelFromSettings();
  PerceptionSceneWidget* scene() const { return scene_; }

  /** 文件来源，与部署工具保持同一「车体文件 / 本机文件」口径。 */
  enum class FileScope
  {
    Local,
    Vehicle,
  };
  using FileLocationChooser = std::function<bool(FileScope defaultScope, FileScope* chosen)>;
  void setFileLocationChooser(FileLocationChooser chooser);
  /** 宿主持有的车体文件系统。用于只读预览、训练和配置包管理。 */
  void setVehicleFileSystem(view::IRemoteFs* fs);
  void setVehicleLinkState(bool connected);
  void setVehicleFileServiceReady(bool ready);
  bool isPreviewing() const { return previewMode_ && controller_->mode() == ConsoleMode::FollowRuntime; }
  FileScope preferredFileScope() const { return preferredFileScope_; }
  FileScope trainingFileScope() const { return trainingScope_; }

  /** @brief 网关 pong 上报的 perception_config.path（runtime.yaml 绝对路径）。 */
  void setVehiclePerceptionConfigPath(const QString& path);
  /** @brief ant_ui.json 的 deployment.perception_profile_local_path（runtime.yaml 路径）。 */
  void setLocalPerceptionConfigPath(const QString& path);
  QString localRuntimeConfigPath() const;
  /**
   * @brief 车体/本机感知配置目录的配置包导入导出（不经过文件对话框）。
   *
   * 界面按钮的流程和测试共用这两个入口：scope 决定操作的是车体文件目录还是
   * 本机目录；路径与 scope 在同一端，车体为相对网关 fs_root 的车体路径
   * （如 `backups/perception.zip` 或 `config/perception`），本机为本机路径。
   * 导出时 zipPath 是 zip 保存路径，写出的 zip 以 perception/ 为顶层目录
   * （所有条目都带 perception/ 前缀）；导入时 sourcePath 可以是 .zip 文件，
   * 也可以是包含 runtime.yaml 的配置文件夹。
   *
   * 本机导入：
   * - sourcePath 是文件夹时只读取、校验该文件夹（或它的 perception 子目录），
   *   然后直接把它设为当前本机感知配置目录：不复制、不替换、不改写文件；
   * - sourcePath 是 .zip 时把压缩包里的 perception 内容解压到压缩包同级的
   *   perception 目录（已存在则原地覆盖并清理旧条目），再采用这个文件夹。
   * 两种本机导入都不使用 localDirectory，也不涉及 ~/work/... 默认目录。
   * 车体导入仍整目录替换车体感知配置目录。成功返回 true。
   */
  bool exportPerceptionConfigBundle(FileScope scope, const QString& zipPath,
                                    QString* error = nullptr,
                                    const QString& localDirectory = QString());
  bool importPerceptionConfigBundle(FileScope scope, const QString& sourcePath,
                                    QString* error = nullptr,
                                    const QString& localDirectory = QString());
  /**
   * @brief 测试/嵌入用：覆盖本机配置包路径选择（返回空 = 取消）。
   *
   * 参数依次是标题、是否保存、建议路径/起始目录。save=true 时返回 ZIP 保存
   * 路径；save=false（导入）时可返回 .zip 文件路径或配置文件夹路径，调用方
   * 按实际路径类型处理。不设置时导出弹 QFileDialog，导入先让用户选择
   * 「ZIP 压缩包」或「文件夹」再弹对应选择框。
   */
  using BundlePathChooser =
      std::function<QString(const QString& title, bool save, const QString& suggested)>;
  void setBundlePathChooser(BundlePathChooser chooser);
  /**
   * @brief 历史保留的本机目录选择器注入点（当前导入流程不再弹目标目录选择框）。
   *
   * 本机文件夹导入直接采用所选文件夹；本机 ZIP 导入直接解压到压缩包同级
   * perception 目录并采用。当前界面流程不再调用本选择器，保留类型与设置入口
   * 以兼容已有测试/嵌入代码。参数依次是标题、起始目录；返回空 = 取消。
   */
  using BundleLocalDirectoryChooser =
      std::function<QString(const QString& title, const QString& startDirectory)>;
  void setBundleLocalDirectoryChooser(BundleLocalDirectoryChooser chooser);
  /**
   * @brief 车体上的配置包路径选择（导入=选择已有 ZIP 或文件夹；导出=选择保存目录）。
   *
   * 不设置时按钮无法选择车体路径；宿主（MainWindow）注入使用
   * VehicleFileBrowserDialog 的实现，测试可注入返回车体相对路径的选择器。
   * 参数依次是标题、是否保存、建议文件名/起始目录；返回空 = 取消。
   * 返回值是相对网关 fs_root 的车体路径。
   */
  using BundleVehiclePathChooser =
      std::function<QString(const QString& title, bool save, const QString& suggested)>;
  void setBundleVehiclePathChooser(BundleVehiclePathChooser chooser);
  /** @brief 测试注入：覆盖本机目录与车体请求目录（空字符串恢复默认解析）。 */
  void setPerceptionConfigRootsForTesting(const QString& localRoot,
                                          const QString& vehicleRequestRoot);

signals:
  void runtimeConfigChanged(ant_ui::perception::PerceptionPage::FileScope scope);

private:
  void buildUi();
  void connectSignals();
  void showEvent(QShowEvent* event) override;
  void syncAll();
  void syncHeader();
  void syncIndicators();
  void syncModeButtons();
  void syncSuiteList(bool force = false);
  void syncOverview();
  void syncSensors();
  void syncProtection();
  void syncRoute();
  void syncActions();
  void syncSceneConfig();
  void syncWarnings();

  const PerceptionConfig& currentConfig() const;
  bool showsVehicleSuites() const;
  bool hasCurrentConfig() const;
  bool configEditable() const;
  void enterPreview();
  void clearVehicleSuites();
  void refreshVehicleSuites();
  void loadPreview(SuiteInfo suite);
  void syncPreviewFields();
  void syncPreviewDirection();
  void syncPreviewRoute();
  bool configLocked() const;
  SuiteInfo selectedSuite() const;
  bool commitDraft(const PerceptionConfig& config);
  bool refreshTrainingSuites(FileScope scope);
  /** @brief 训练套件库的文件系统：车体用注入的 RemoteVehicleFs，本机用本机 perception 目录。 */
  PerceptionProfileStore profileStoreFor(FileScope scope) const;
  /** @brief 按套件库目录读取 YAML 并以训练草稿载入，属性栏因此回填该套件的字段。 */
  bool adoptTrainingSuite(const SuiteInfo& suite);
  bool chooseFileLocation(FileScope defaultScope, FileScope* chosen, const QString& title,
                          const QString& purpose = QString(),
                          const QString& localPurpose = QString());
  bool vehicleTrainingFileReady(const QString& action);
  void updateTrainingLocationLabel();
  void scheduleDisplaySync();
  void showNoticeMessage(const QString& level, const QString& text);
  enum class BundleOperation
  {
    Import,
    Export,
  };
  void showBundleResult(BundleOperation operation, bool success, const QString& message);
  QString bundleLocalRoot() const;
  /** @brief 套件库读取的本机 perception 根目录：优先使用最近成功导入的目标。 */
  QString localPerceptionRoot() const;
  QString bundleVehicleRequestRoot() const;
  QString bundleVehicleDisplayRoot() const;
  void setBundleBusy(bool busy);
  QString chooseBundleZipPath(const QString& title, bool save, const QString& suggested);
  QString chooseBundleImportPath(const QString& title, const QString& startDirectory);
  QString chooseBundleLocalDirectory(const QString& title, const QString& startDirectory);
  QString bundleLocalDirectoryStart() const;
  bool readPerceptionConfigBundleSource(FileScope scope, const QString& sourcePath,
                                        QByteArray* archive, QString* error);
  bool applyPerceptionConfigBundleArchive(FileScope scope, const QByteArray& archive,
                                          QString* error,
                                          const QString& localDirectory = QString());
  /**
   * @brief 本机文件夹导入：采用已校验的文件夹为当前本机感知配置目录。
   *
   * 成功时只更新本机感知配置目录指向并返回实际根目录（选择的文件夹本身，或它
   * 的 perception 子目录），不改写该文件夹；失败返回空并在 error 写明原因。
   */
  QString adoptLocalPerceptionConfigFolder(const QString& sourcePath, QString* error);
  /**
   * @brief 本机配置包导入：文件夹直接采用；ZIP 解压到压缩包同级 perception 后采用。
   *
   * 成功返回实际采用的本机感知配置根目录并在 error 清空；失败返回空并写明原因。
   */
  QString adoptLocalPerceptionConfigBundleSource(const QString& sourcePath, const QByteArray& archive,
                                                 QString* error);
  /** @brief 导入成功后让套件库读取新配置包，并在干净训练草稿时回填导入的 YAML。 */
  void refreshAfterConfigBundleImport(FileScope scope);
  bool confirmAbandon();
  bool confirmWarnings(const PerceptionConfig& config);
  void enterEditFromSelection();
  void loadSelectedTrainingSuite();

  void onRefreshClicked();
  void onUseSuiteClicked();
  void onSuiteDoubleClicked(QListWidgetItem* item);
  void onFollowClicked();
  void onEditClicked();
  void onTrainingClicked();
  void onApplyClicked();
  void onDiscardClicked();
  void onSaveClicked();
  void onSaveAsClicked();
  void onDeleteClicked();
  void onNameEdited();
  void onDescriptionEdited();
  void onImportConfigBundleClicked();
  void onExportConfigBundleClicked();
  void onSensorToggled(int row, int column, bool checked);
  void onDirectionChanged();
  void onGroupChanged();
  void onGroupEnabledChanged(bool enabled);
  void onSourceChanged();
  void onGroupBoxesEdited(const QVector<BoxSpec>& decelBoxes,
                          const QVector<BoxSpec>& stopBoxes);
  void onRouteEnabledChanged(bool enabled);
  void onRouteStartChanged(double value);
  void onRouteZoneChanged();
  void onRouteZoneEnabledChanged(bool enabled);
  void onRouteSourceChanged();
  void onRouteBoxesEdited(const QVector<BoxSpec>& decelBoxes,
                          const QVector<BoxSpec>& stopBoxes);
  void syncCloudDisplay();
  void refreshTopicClouds();
  void onCloudReceived(const CloudPacket& packet);
  void expireClouds();
  void clearClouds();

  PerceptionController* controller_{nullptr};
  PerceptionLocalStore localStore_;
  QVector<SuiteInfo> localSuites_;
  QVector<SuiteInfo> vehicleSuites_;
  /** @brief 本机 perception 目录的 IRemoteFs 适配（空 root，路径即绝对本机路径）。 */
  mutable view::LocalFs localProfileFs_;
  /** @brief 当前载入套件的四份原始 YAML，另存新套件时作为保留未知字段的模板。 */
  QHash<QString, QByteArray> loadedProfileFiles_;
  view::IRemoteFs* vehicleFs_{nullptr};
  QString runtimeSaveAsRoot_;
  bool vehicleLinked_{false};
  bool fileReady_{false};
  bool previewMode_{false};
  std::unique_ptr<QObject> previewRequest_;
  QVector<SuiteInfo> previewSuites_;
  ProfilePreview preview_;
  QString previewStatus_;
  QString previewDirectory_;
  QString previewWarning_;
  QPushButton* previewButton_{nullptr};
  QLabel* previewBanner_{nullptr};
  QWidget* previewSections_[8]{};
  QWidget* previewGroups_[8]{};
  QWidget* previewGroupFields_{nullptr};
  QWidget* previewBoxes_{nullptr};
  QWidget* directionsBar_{nullptr};
  QWidget* routeZonesBar_{nullptr};
  QPushButton* collapsePropertiesButton_{nullptr};
  QLabel* propertyModeLabel_{nullptr};
  QHash<QString, bool> previewBoxExpanded_;
  QWidget* previewZones_{nullptr};
  struct WeatherFile
  {
    FileScope scope{FileScope::Local};
    view::IRemoteFs* fs{nullptr};
    QString path;
  };
  QWidget* buildWeatherPage();
  WeatherFile weatherFile() const;
  bool weatherFileMatches(const WeatherFile& target) const;
  void syncWeatherFileScope();
  void refreshWeatherFile();
  void populateWeatherThresholds(const QStringList& values, const QStringList& labels);
  bool weatherThresholdsChanged() const;
  void setWeatherEditing(bool editing);
  void saveWeatherFile();
  void syncWeatherActions();
  void filterSuites();

  void buildPreviewSection(int index, const QString& label, QVBoxLayout* parent);
  QLabel* sourceTitle_{nullptr};
  QLabel* routeZoneLabel_{nullptr};
  QLabel* protectionHint_{nullptr};
  QLabel* routeHint_{nullptr};
  QLabel* offsetLabel_{nullptr};
  QLabel* routeSourceTitle_{nullptr};
  FileScope preferredFileScope_{FileScope::Local};
  FileScope trainingScope_{FileScope::Local};
  FileLocationChooser fileLocationChooser_;
  QString suiteListSignature_;
  bool populating_{false};
  bool writingDraft_{false};
  bool hasLastMode_{false};
  ConsoleMode lastMode_{ConsoleMode::FollowRuntime};
  qint64 intrusionDeadlineMs_{0};
  qint64 calibrationDeadlineMs_{0};

  QWidget* leftPanel_{nullptr};
  QWidget* rightPanel_{nullptr};
  PerceptionSceneWidget* scene_{nullptr};
  QPushButton* paneSuitesButton_{nullptr};
  QPushButton* paneInspectorButton_{nullptr};
  QLabel* linkPill_{nullptr};
  QLabel* gatePill_{nullptr};
  QWidget* indicatorsHost_{nullptr};
  QHBoxLayout* indicatorsLayout_{nullptr};
  QPushButton* followButton_{nullptr};
  QPushButton* editButton_{nullptr};
  QPushButton* trainingButton_{nullptr};
  QPushButton* threeButton_{nullptr};
  QPushButton* topButton_{nullptr};
  QPushButton* resetViewButton_{nullptr};
  QPushButton* adminButton_{nullptr};
  QLabel* messageLabel_{nullptr};
  QString connectionMessage_;
  QCheckBox* zoneCheck_{nullptr};
  QCheckBox* routeCheck_{nullptr};
  QCheckBox* intrusionCheck_{nullptr};
  QCheckBox* calibrationCheck_{nullptr};
  QString vehicleModelLoadedPath_;

  QPushButton* suiteParametersButton_{nullptr};
  QPushButton* weatherRulesButton_{nullptr};
  QLineEdit* suiteFilter_{nullptr};
  QLabel* suiteFilterEmpty_{nullptr};
  QListWidget* suiteList_{nullptr};
  QPushButton* refreshButton_{nullptr};
  QPushButton* useSuiteButton_{nullptr};
  QLabel* suiteStatus_{nullptr};
  QLabel* localPathLabel_{nullptr};

  QStackedWidget* propertyPages_{nullptr};
  QWidget* weatherPage_{nullptr};
  QWidget* weatherPanel_{nullptr};
  QGridLayout* weatherThresholdsLayout_{nullptr};
  QLabel* weatherPathLabel_{nullptr};
  QLabel* weatherStatusLabel_{nullptr};
  QPushButton* weatherRefreshButton_{nullptr};
  QPushButton* weatherEditButton_{nullptr};
  QPushButton* weatherSaveButton_{nullptr};
  QPushButton* weatherCancelButton_{nullptr};
  QVector<QLineEdit*> weatherThresholds_;
  QStringList weatherOriginalThresholds_;
  std::unique_ptr<QObject> weatherRequest_;
  QByteArray weatherBytes_;
  QByteArray weatherHash_;
  WeatherFile loadedWeatherFile_;
  QString weatherError_;
  bool weatherLoaded_{false};
  bool weatherEditing_{false};
  bool weatherSaving_{false};
  bool weatherStale_{false};

  QTabWidget* tabs_{nullptr};
  QLineEdit* suiteNameEdit_{nullptr};
  QPlainTextEdit* suiteDescEdit_{nullptr};
  QLabel* suiteIdLabel_{nullptr};
  QLabel* suiteVersionLabel_{nullptr};
  QLabel* revisionLabel_{nullptr};
  QLabel* modeStateLabel_{nullptr};
  QLabel* summaryLabel_{nullptr};
  QLabel* warningsLabel_{nullptr};

  QTableWidget* sensorTable_{nullptr};
  QLabel* sensorHint_{nullptr};

  QComboBox* directionCombo_{nullptr};
  QComboBox* groupCombo_{nullptr};
  QCheckBox* groupEnabledCheck_{nullptr};
  QComboBox* sourceCombo_{nullptr};
  PerceptionBoxEditor* boxEditor_{nullptr};

  QCheckBox* routeEnabledCheck_{nullptr};
  QDoubleSpinBox* routeStartSpin_{nullptr};
  QComboBox* routeZoneCombo_{nullptr};
  QCheckBox* routeZoneEnabledCheck_{nullptr};
  QComboBox* routeSourceCombo_{nullptr};
  PerceptionBoxEditor* routeBoxEditor_{nullptr};

  QPushButton* applyButton_{nullptr};
  QPushButton* discardButton_{nullptr};
  QPushButton* saveButton_{nullptr};
  QPushButton* saveAsButton_{nullptr};
  QPushButton* deleteButton_{nullptr};
  QPushButton* importConfigBundleButton_{nullptr};
  QPushButton* exportConfigBundleButton_{nullptr};
  bool bundleBusy_{false};
  QString vehiclePerceptionConfigPath_;
  QString localPerceptionConfigPath_;
  QString localBundleRootOverride_;
  QString vehicleBundleRequestRootOverride_;
  BundlePathChooser bundlePathChooser_;
  BundleVehiclePathChooser bundleVehiclePathChooser_;
  BundleLocalDirectoryChooser bundleLocalDirectoryChooser_;
  QTimer* displayDebounce_{nullptr};
  std::shared_ptr<PerceptionCloudStream> cloudStream_{std::make_shared<PerceptionCloudStream>()};
  QTimer* cloudRefresh_{nullptr};
  QTimer* cloudWatchdog_{nullptr};
};

}  // namespace perception
}  // namespace ant_ui

#endif  // ANT_UI_PERCEPTION_PERCEPTION_PAGE_H

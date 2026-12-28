#pragma once

#include <QMainWindow>
#include <array>
#include "forklift_perception_console/console_status.h"
#include <QMap>
#include <QString>
#include <forklift_perception_business/Forklift3DProtectionConfigSnapshot.h>
#include <forklift_perception_business/ForkliftPerceptionFilterConfigSnapshot.h>
#include <forklift_perception_business/ForkliftTrajectoryEvaluatorConfigSnapshot.h>
#include "forklift_perception_console/profile_model.h"
#include "forklift_perception_console/vehicle_model.h"
#include "forklift_perception_console/local_suite_store.h"

class QCheckBox;
class QButtonGroup;
class QComboBox;
class QCloseEvent;
class QDoubleSpinBox;
class QFrame;
class QGridLayout;
class QLabel;
class QLineEdit;
class QPushButton;
class QResizeEvent;
class QSplitter;
class QTabWidget;
class QTimer;
class QTextEdit;
class QWidget;

namespace forklift_perception_console {
class RvizViewPanel;
class RosTopicAdapter;

class MainWindow : public QMainWindow {
  Q_OBJECT
public:
  explicit MainWindow(const QString& configDirectory,
                      const VehicleModel& vehicleModel,
                      const QString& vehicleModelError,
                      const QString& routeWaypointsTopic,
                      const QString& adminPassword,
                      QWidget* parent = nullptr);

protected:
  void resizeEvent(QResizeEvent* event) override;
  void closeEvent(QCloseEvent* event) override;

private slots:
#if 0  // Legacy local YAML archive actions retained for reference.
  void saveProfile();
  void saveAsProfile();
  void replaceProfile();
#endif
  void validateProfile();
  void applyCurrentProfile();
  void saveAsNewProfile();
  void saveSuite();
  void deleteSuite();
  void changeDirection(int index);
  void changeRearFork(int index);
  void updateTotalLength();
  void showRosEvent(const QString& event);
  void loadEffectiveConfiguration();
  void loadSelectedTemplate();
  void enterFollowMode();
  void enterEditMode();
  void enterTrainingMode();
  void toggleAdministratorMode();
  // 更新车辆空闲门控；不改变当前草稿。 / Update idle gate without replacing the draft.
  void handleTaskStateChanged(const QString& orderId, const QString& state,
                             bool active, const QString& summary);
  void handleSuiteListFinished(qulonglong requestId, bool success,
                               const QString& error);
  void handleSuiteLoadFinished(qulonglong requestId, bool success,
                               const QString& error);
  void handleApplyFinished(qulonglong requestId, bool success,
                           qulonglong publishedRevision,
                           const QString& error);
  void handleProfileCreateFinished(qulonglong requestId, bool success,
                                   const QString& error);
  void handleSuiteSaveFinished(qulonglong requestId, bool success,
                               const QString& error);
  void handleProfileDeleteFinished(qulonglong requestId, bool success,
                                   uint routeMappingsRemoved,
                                   const QString& error);

private:
  friend struct MainWindowTestAccess;
  enum Direction { Front, Rear, Left, Right };
  enum RearFork { LeftFork, RightFork };
  enum Mode { FollowRuntime, EditTemplate, Training };
  struct SensorEditor {
    QLabel* wiring{nullptr};
    QLabel* extrinsics{nullptr};
    QCheckBox* enabled{nullptr};
    QCheckBox* fusionEnabled{nullptr};
    QDoubleSpinBox* voxelLeaf{nullptr};
    QDoubleSpinBox* minimumPoints{nullptr};
    QCheckBox* heightClipEnabled{nullptr};
    QDoubleSpinBox* heightMin{nullptr};
    QDoubleSpinBox* heightMax{nullptr};
    QCheckBox* rangeClipEnabled{nullptr};
    QDoubleSpinBox* rangeMinX{nullptr};
    QDoubleSpinBox* rangeMaxX{nullptr};
    QDoubleSpinBox* rangeMinY{nullptr};
    QDoubleSpinBox* rangeMaxY{nullptr};
  };
  QDoubleSpinBox* makeSpin(double min, double max);
  void buildUi();
  void updateResponsiveLayout();
  void setCompactLayout(bool compact);
  void rebuildHeaderLayout(bool compact);
  void rebuildPreviewToolbar(bool compact);
  void showDrawer(QWidget* panel, const QString& title, bool leftAligned);
  void closeDrawer();
  void restorePanelToSplitter(QWidget* panel);
  void updateDrawerGeometry();
  void resizeActiveDrawerBy(int delta);
  void updateSplitterRatios();
  void resizeSplitterProportionally();
  void toggleFullScreen();
  void schedulePreviewUpdate();
  void applyPreviewUpdate();
#if 0  // Business services are now the only active Profile authority.
  void ensureConfigDirectories();
  void refreshList();
  void refreshProfileList();
  bool saveProfileDirectory(const QString& name, bool replace);
#endif
  void refreshEditor();
  void readEditor();
  void setBox(QDoubleSpinBox* fields[6], const BoxConfig& box);
  void readBox(QDoubleSpinBox* fields[6], BoxConfig& box);
  ZoneConfig* zone();
  DirectionGroups* currentDirectionGroups();
  void refreshConditionEditor();
  void readConditionEditor();
  void refreshGroupSelector();
  QVector<NamedBox>* decelBoxes();
  QVector<NamedBox>* stopBoxes();
  NamedBox* selectedBox(QVector<NamedBox>* boxes, const QString& key);
  void showCurrentDirection();
  void refreshBoxSelectors();
  void selectCurrentBoxes();
  void addDecelBox();
  void addStopBox();
  void removeDecelBox();
  void removeStopBox();
  void message(const QString& value, bool error = false);
  void loadTemplateList();
  void displaySnapshots(
      const forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot& filter,
      const forklift_perception_business::Forklift3DProtectionConfigSnapshot& protection,
      const forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot& evaluator,
      bool runtime);
  void profileFromProtection(
      const forklift_perception_business::Forklift3DProtectionConfigSnapshot& protection);
  void protectionFromProfile();
  void evaluatorFromProfile();
  void refreshFilterEditor();
  void readFilterEditor();
  bool validateDraft(QString* error) const;
  QStringList draftWarnings() const;
  bool confirmDraftWarnings(const QString& action);
  void setEditorMode(Mode mode);
  bool setAdministratorMode(bool enabled);
  void updateFilterTabVisibility();
  void setEditingEnabled(bool enabled);
  void markDraftDirty();
  void setDraftDirty(bool dirty);
  void updateSaveSuiteUi();
  // 统一编辑权限与入口检查。 / Shared edit permissions and entry guards.
  bool editorChangesAllowed() const;
  bool ensureEditorChangesAllowed(uint64_t token = 0);
  void updateEditorPermissions();
  QString suiteProfilePath(const QString& suiteId, uint32_t version, bool isTemplate) const;
  bool loadSuiteDescription(const QString& suiteId, uint32_t version, bool isTemplate, QString* description) const;
  bool saveSuiteDescription(const QString& suiteId, uint32_t version, bool isTemplate, const QString& description, QString* error) const;
  bool saveCurrentSuite(bool askConfirmation = true);
  bool saveAsNewProfileInteractive();
  bool confirmPendingChanges();
  bool currentSuiteImmutable() const;
  qulonglong nextRequestId();
#if 0  // Legacy in-window snapshot conversion helpers.
  VehiclePoint directionReference(const QString& direction) const;
  ZoneConfig* zoneForName(const QString& direction);
#endif

#if 0  // Legacy current/perception.yaml storage state.
  QString directory_;
  QString currentDirectory_;
  QString profilesDirectory_;
  QString directoryError_;
  QString currentFile_;
#endif
  QString configDirectory_;
  LocalSuiteStore localSuiteStore_;
  QString routeWaypointsTopic_;
  QString adminPassword_;
  QTextEdit* suiteDescriptionEdit_{nullptr};
  QLineEdit* suiteNameEdit_{nullptr};
  QLabel* suiteKindLabel_{nullptr};
  QCheckBox* conditionEnabled_{nullptr};
  QMap<QString, QCheckBox*> conditionDirections_;
  QDoubleSpinBox* pickupThreshold_{nullptr};
  QLabel* conditionStatusLabel_{nullptr};
  QComboBox* regionGroupSelector_{nullptr};
  QLineEdit* regionGroupIdEdit_{nullptr};
  QCheckBox* actualDirectionEnabled_{nullptr};
  QPushButton* addGroupButton_{nullptr};
  QPushButton* removeGroupButton_{nullptr};
  QString selectedGroupId_;

  QLabel* pointSizeLabel_{nullptr};
  QDoubleSpinBox* pointSizeSpin_{nullptr};
  VehicleModel vehicleModel_;
  QString vehicleModelError_;
  QString vehicleModelWarning_;
  Profile profile_;
  Direction direction_{Front};
  RearFork rearFork_{LeftFork};
  Mode mode_{FollowRuntime};
  bool administratorMode_{false};
  bool editorReady_{false};
  bool draftAvailable_{false};
  bool draftDirty_{false};
  bool compactLayout_{false};
  bool initialSplitterSizing_{true};
  bool updatingSplitterSizes_{false};
  bool drawerLeftAligned_{true};
  int lastSplitterWidth_{0};
  double leftPanelRatio_{0.2};
  double rightPanelRatio_{0.3};
  uint64_t draftBaseRevision_{0};
  uint64_t runtimeRevision_{0};
  bool draftBaseStale_{false};
  uint64_t pendingRevision_{0};
  qulonglong requestSerial_{0};
  qulonglong pendingSuiteListRequest_{0};
  qulonglong pendingSuiteLoadRequest_{0};
  QString pendingSuiteLoadId_;
  uint32_t pendingSuiteLoadVersion_{0};
  bool pendingSuiteLoadIsTemplate_{false};
  uint64_t pendingSuiteLoadToken_{0};
  qulonglong pendingApplyRequest_{0};
  qulonglong pendingProfileCreateRequest_{0};
  qulonglong pendingSuiteSaveRequest_{0};
  qulonglong pendingProfileDeleteRequest_{0};
  QString pendingProfileCreateId_;
  QString runtimeProfileId_;
  uint32_t runtimeProfileVersion_{0};
  QString editingSuiteId_;
  uint32_t editingSuiteVersion_{0};
  bool editingSuiteIsTemplate_{false};
  forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot draftFilter_;
  forklift_perception_business::Forklift3DProtectionConfigSnapshot draftProtection_;
  forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot draftEvaluator_;
  RvizViewPanel* preview_{nullptr};
  RosTopicAdapter* ros_{nullptr};
  QWidget* root_{nullptr};
  QFrame* header_{nullptr};
  QGridLayout* headerLayout_{nullptr};
  QFrame* compactNavigation_{nullptr};
  QPushButton* operationDrawerButton_{nullptr};
  QPushButton* parameterDrawerButton_{nullptr};
  QSplitter* splitter_{nullptr};
  QFrame* leftPanel_{nullptr};
  QFrame* centerPanel_{nullptr};
  QFrame* rightPanel_{nullptr};
  QFrame* drawer_{nullptr};
  QGridLayout* drawerLayout_{nullptr};
  QLabel* drawerTitle_{nullptr};
  QPushButton* drawerCloseButton_{nullptr};
  QWidget* drawerResizeHandle_{nullptr};
  QWidget* activeDrawerPanel_{nullptr};
  int drawerWidth_{0};
  int drawerMinimumWidth_{0};
  int drawerMaximumWidth_{0};
  QGridLayout* previewToolbarLayout_{nullptr};
  QLabel* pageTitle_{nullptr};
  QLabel* previewTitle_{nullptr};
  QLabel* viewModeLabel_{nullptr};
  QLabel* gridResolutionLabel_{nullptr};
  QComboBox* viewModeSelector_{nullptr};
  QPushButton* zoomInButton_{nullptr};
  QPushButton* zoomOutButton_{nullptr};
  QCheckBox* gridVisibleCheck_{nullptr};
  QDoubleSpinBox* gridResolutionSpin_{nullptr};
  QCheckBox* intrusionCloudCheck_{nullptr};
  QCheckBox* fullCalibrationCloudCheck_{nullptr};
  QCheckBox* safetyRegionsCheck_{nullptr};
  QCheckBox* routeRegionsCheck_{nullptr};
  QCheckBox* vehicleReferencesCheck_{nullptr};
  QLabel* version_{nullptr};
  std::array<QLabel*, 8> indicators_{};
  void updateIndicator(int index, const IndicatorState& state);
  void operationResult(const QString& value, bool error = false);
  QLabel* vehicle_{nullptr};
  QLabel* active_{nullptr};
  QLabel* currentPath_{nullptr};
  QLabel* radarStatus_{nullptr};
  QLabel* calibrationStatus_{nullptr};
  QLabel* routeStatus_{nullptr};
  QLabel* event_{nullptr};
  QLabel* routeAttributeReceived_{nullptr};
  QLabel* routeAttributeAccepted_{nullptr};
  QLabel* routeAttributeState_{nullptr};
  QLabel* taskStateLabel_{nullptr};
  QLabel* message_{nullptr};
  QTabWidget* directionTabs_{nullptr};
  QTabWidget* rearForkTabs_{nullptr};
  QDoubleSpinBox* referencePoint_[3]{};
  QLabel* effectiveReferencePointLabel_{nullptr};
  QCheckBox* bodyEnabled_{nullptr};
  QCheckBox* directionToggle_{nullptr};
  QMap<QString, QCheckBox*> cloudSourceChecks_;
  QButtonGroup* rearSourceGroup_{nullptr};
  QCheckBox* routeEnabled_{nullptr};
  QPushButton* followModeButton_{nullptr};
  QPushButton* editModeButton_{nullptr};
  QPushButton* trainingModeButton_{nullptr};
  QPushButton* administratorModeButton_{nullptr};
  QComboBox* runtimeTemplateSelector_{nullptr};
  QPushButton* loadTemplateButton_{nullptr};
  QPushButton* applyButton_{nullptr};
  QPushButton* reloadButton_{nullptr};
  QPushButton* createProfileButton_{nullptr};
  QPushButton* saveSuiteButton_{nullptr};
  QPushButton* deleteSuiteButton_{nullptr};
  QLabel* draftStatus_{nullptr};
  QTimer* applyTimeout_{nullptr};
  QTimer* previewUpdateTimer_{nullptr};
  QTimer* resizeUpdateTimer_{nullptr};
  QTabWidget* editorTabs_{nullptr};
  QWidget* filterEditorPage_{nullptr};
  int filterEditorTabIndex_{0};
  bool filterEditorTabVisible_{false};
#if 0  // Legacy local Profile archive controls.
  QComboBox* savedProfileSelector_{nullptr};
  QPushButton* replaceSavedProfile_{nullptr};
#endif
  QComboBox* decelBoxSelector_{nullptr};
  QComboBox* stopBoxSelector_{nullptr};
  QCheckBox* decelBoxEnabled_{nullptr};
  QCheckBox* stopBoxEnabled_{nullptr};
  QPushButton* addDecelBoxButton_{nullptr};
  QPushButton* addStopBoxButton_{nullptr};
  QPushButton* removeDecelBox_{nullptr};
  QPushButton* removeStopBox_{nullptr};
  QString selectedDecelKey_{"decel"};
  QString selectedStopKey_{"stop"};
  QDoubleSpinBox* decel_[6]{};
  QDoubleSpinBox* decelSpeed_{nullptr};
  QDoubleSpinBox* stop_[6]{};
  QDoubleSpinBox* routeDecel_[6]{};
  QDoubleSpinBox* routeStop_[6]{};
  QDoubleSpinBox* startOffset_{nullptr};
  QDoubleSpinBox* totalLength_{nullptr};
  QDoubleSpinBox* routeInputTimeoutMs_{nullptr};
  QDoubleSpinBox* routeFutureToleranceMs_{nullptr};
  QDoubleSpinBox* routeClearMs_{nullptr};
  QDoubleSpinBox* filterReceiveTimeoutMs_{nullptr};
  QDoubleSpinBox* filterFutureToleranceMs_{nullptr};
  QCheckBox* preserveSourceStamp_{nullptr};
  QDoubleSpinBox* fusionRateHz_{nullptr};
  QDoubleSpinBox* fusionFreshnessMs_{nullptr};
  QCheckBox* groundFilterEnabled_{nullptr};
  QDoubleSpinBox* groundSeedMinX_{nullptr};
  QDoubleSpinBox* groundSeedMaxX_{nullptr};
  QDoubleSpinBox* groundSeedMinY_{nullptr};
  QDoubleSpinBox* groundSeedMaxY_{nullptr};
  QDoubleSpinBox* groundSeedMaxZ_{nullptr};
  QDoubleSpinBox* groundMinSeedPoints_{nullptr};
  QDoubleSpinBox* groundMaxTiltDeg_{nullptr};
  QDoubleSpinBox* groundDistanceThreshold_{nullptr};
  QDoubleSpinBox* groundRemovalDistance_{nullptr};
  QDoubleSpinBox* groundMaxIterations_{nullptr};
  QDoubleSpinBox* protectionReceiveTimeoutMs_{nullptr};
  QDoubleSpinBox* protectionFutureToleranceMs_{nullptr};
  QDoubleSpinBox* protectionClearMs_{nullptr};
  QMap<QString, SensorEditor> sensorEditors_;
};
}

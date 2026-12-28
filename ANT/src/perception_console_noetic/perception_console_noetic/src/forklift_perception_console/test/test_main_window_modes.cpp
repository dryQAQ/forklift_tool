#include <gtest/gtest.h>
#include <boost/make_shared.hpp>

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QMessageBox>
#include <QPixmap>
#include <QPainter>
#include <QProcess>
#include <QPushButton>
#include <QShortcut>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTextEdit>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <ros/master.h>
#include <ros/ros.h>
#include <ros/callback_queue.h>
#include <autoware_msgs/VehicleStatus.h>
#include <sensor_msgs/point_cloud2_iterator.h>
#include <OgreEntity.h>
#include <OgreMesh.h>
#include <OgreSceneNode.h>
#include <OgreMovableObject.h>
#include <OgreSubMesh.h>
#include <yaml-cpp/yaml.h>

#include <arpa/inet.h>
#include <signal.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cmath>
#include <algorithm>
#include <functional>
#include <initializer_list>
#include <iostream>
#include <memory>
#include <set>
#include <vector>

#include "forklift_perception_console/main_window.h"
#include "forklift_perception_console/ros_topic_adapter.h"
#include "forklift_perception_console/rviz_view_panel.h"
#include "forklift_perception_console/display_bounds.h"
#include "forklift_perception_console/point_cloud_topics.h"
#include "forklift_perception_console/display_pointcloud.h"

namespace forklift_perception_console {

// 仅供测试构造草稿和观察权限，不替代真实任务订阅。 / Test-only draft setup and observation; task gating uses real ROS transport.
struct MainWindowTestAccess {
  static RosTopicAdapter* adapter(MainWindow& window) { return window.ros_; }
  static bool administrator(const MainWindow& window) { return window.administratorMode_; }
  static bool setAdministrator(MainWindow& window, bool enabled) {
    return window.setAdministratorMode(enabled);
  }
  static bool following(const MainWindow& window) { return window.mode_ == MainWindow::FollowRuntime; }
  static bool editing(const MainWindow& window) { return window.mode_ == MainWindow::EditTemplate; }
  static bool training(const MainWindow& window) { return window.mode_ == MainWindow::Training; }
  static bool dirty(const MainWindow& window) { return window.draftDirty_; }
  static void clearDirty(MainWindow& window) { window.draftDirty_ = false; }
  static uint64_t baseline(const MainWindow& window) { return window.draftBaseRevision_; }
  static QString description(const MainWindow& window) { return window.profile_.description; }
  static bool stale(const MainWindow& window) { return window.draftBaseStale_; }
  static QDoubleSpinBox* reference(MainWindow& window) { return window.referencePoint_[0]; }
  static QDoubleSpinBox* parameter(MainWindow& window) { return window.decel_[0]; }
  static QPushButton* trainingButton(MainWindow& window) { return window.trainingModeButton_; }
  static QPushButton* editButton(MainWindow& window) { return window.editModeButton_; }
  static QPushButton* applyButton(MainWindow& window) { return window.applyButton_; }
  static QPushButton* saveButton(MainWindow& window) { return window.saveSuiteButton_; }
  static QPushButton* createButton(MainWindow& window) { return window.createProfileButton_; }
  static QPushButton* deleteButton(MainWindow& window) { return window.deleteSuiteButton_; }
  static QPushButton* loadButton(MainWindow& window) { return window.loadTemplateButton_; }
  static QComboBox* selector(MainWindow& window) { return window.runtimeTemplateSelector_; }
  static QTextEdit* notes(MainWindow& window) { return window.suiteDescriptionEdit_; }
  static QString taskSummary(MainWindow& window) { return window.taskStateLabel_->text(); }
  static void localRoot(MainWindow& window, const QString& root) { window.localSuiteStore_.setRoot(root); }
  static void enterTraining(MainWindow& window) { window.enterTrainingMode(); }
  static void enterEdit(MainWindow& window) { window.enterEditMode(); }
  static void enterFollow(MainWindow& window) { window.enterFollowMode(); }
  static RvizViewPanel* preview(MainWindow& window) { return window.preview_; }
  static QCheckBox* fullCloud(MainWindow& window) { return window.fullCalibrationCloudCheck_; }
  static QCheckBox* intrusionCloud(MainWindow& window) { return window.intrusionCloudCheck_; }
  static QDoubleSpinBox* pointSize(MainWindow& window) { return window.pointSizeSpin_; }
  static QComboBox* viewMode(MainWindow& window) { return window.viewModeSelector_; }
  static void logout(MainWindow& window) { window.toggleAdministratorMode(); }
  static void loadSelected(MainWindow& window) { window.loadSelectedTemplate(); }

  // 使用真实四文件套件建立有效草稿。 / Seed a valid draft from a real four-file suite.
  static bool seedEdit(MainWindow& window, const QString& root, QString* error) {
    LocalSuiteStore store(root);
    LocalSuiteStore::Suite suite{QStringLiteral("eight"), 2, QStringLiteral("eight"), QString(), false};
    forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot filter;
    forklift_perception_business::Forklift3DProtectionConfigSnapshot protection;
    forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot evaluator;
    Profile profile;
    if (!store.load(suite, &filter, &protection, &evaluator, &profile, error)) return false;
    window.mode_ = MainWindow::EditTemplate;
    window.displaySnapshots(filter, protection, evaluator, false);
    window.editingSuiteId_ = suite.id;
    window.editingSuiteVersion_ = suite.version;
    window.editingSuiteIsTemplate_ = false;
    window.draftBaseRevision_ = 42;
    window.runtimeRevision_ = 42;
    window.profile_.description = QStringLiteral("保留的草稿 / retained draft");
    window.suiteDescriptionEdit_->setPlainText(window.profile_.description);
    window.setDraftDirty(true);
    window.updateEditorPermissions();
    return true;
  }

  static void conditionDraft(MainWindow& window, const QString& id) {
    window.editingSuiteId_ = id;
    window.profile_.profileId = id;
    window.profile_.suiteMetadata.suite_kind = suiteKindForId(id).toStdString();
    window.refreshConditionEditor();
    window.setDraftDirty(true);
    window.updateEditorPermissions();
  }
  static QCheckBox* conditionEnable(MainWindow& window) { return window.conditionEnabled_; }
  static QComboBox* groupSelector(MainWindow& window) { return window.regionGroupSelector_; }
  static QString groupId(const MainWindow& window) { return window.selectedGroupId_; }
  static void addGroup(MainWindow& window) { window.addGroupButton_->click(); }
  static int groupCount(MainWindow& window) { return window.currentDirectionGroups()->groups.size(); }
  static void changeDirection(MainWindow& window, int direction) {
    window.directionTabs_->setCurrentIndex(direction);
    if (direction == MainWindow::Rear) window.rearForkTabs_->setCurrentIndex(1);
  }
  static void failApply(MainWindow& window) {
    window.pendingApplyRequest_ = 9;
    window.handleApplyFinished(9, false, 0, QStringLiteral("late error"));
  }
  static void timeoutApply(MainWindow& window, bool waitingForEcho) {
    window.pendingApplyRequest_ = waitingForEcho ? 0 : 10;
    window.pendingRevision_ = waitingForEcho ? 88 : 0;
    QMetaObject::invokeMethod(window.applyTimeout_, "timeout", Qt::DirectConnection);
  }
  static void conflictApply(MainWindow& window) {
    window.pendingApplyRequest_ = 11;
    window.handleApplyFinished(11, false, 89, QStringLiteral("REVISION_CONFLICT"));
  }
  static void apply(MainWindow& window) { window.applyCurrentProfile(); }
  static void removeSuite(MainWindow& window) { window.deleteSuite(); }
  static void setPendingSave(MainWindow& window, qulonglong request) {
    window.pendingSuiteSaveRequest_ = request;
    window.updateEditorPermissions();
  }
  static void runtimeSnapshots(const MainWindow& window,
      forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot* filter,
      forklift_perception_business::Forklift3DProtectionConfigSnapshot* protection,
      forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot* evaluator) {
    *filter = window.draftFilter_;
    *protection = window.draftProtection_;
    *evaluator = window.draftEvaluator_;
    filter->config_revision = protection->config_revision = evaluator->config_revision = 89;
  }
  // 草稿只替换编辑几何，不应改变运行雷达话题映射。 / Drafts replace geometry, never live topic mapping.
  static void showDraft(MainWindow& window,
      const forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot& filter,
      const forklift_perception_business::Forklift3DProtectionConfigSnapshot& protection,
      const forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot& evaluator) {
    window.mode_ = MainWindow::EditTemplate;
    window.displaySnapshots(filter, protection, evaluator, false);
    window.setDraftDirty(true);
  }
  static uint64_t runtimeRevision(const MainWindow& window) { return window.runtimeRevision_; }
  static void invokeRestrictedActions(MainWindow& window) {
    window.applyCurrentProfile();
    window.saveSuite();
    window.deleteSuite();
    window.saveAsNewProfile();
    window.loadSelectedTemplate();
    window.addDecelBox();
    window.addStopBox();
  }
  static qulonglong pendingWrites(const MainWindow& window) {
    return window.pendingApplyRequest_ | window.pendingSuiteSaveRequest_ |
        window.pendingProfileCreateRequest_ | window.pendingProfileDeleteRequest_;
  }
};

// Observe real RViz displays and camera properties without substituting transport.
// 观察真实 RViz 显示与相机属性，不替代订阅传输。
struct RvizViewPanelTestAccess {
  static rviz::Display* fullCloud(RvizViewPanel& panel) { return panel.fullCalibrationCloud_; }
  static rviz::Display* intrusionCloud(RvizViewPanel& panel) { return panel.visualCloud_; }
  static rviz::Display* model(RvizViewPanel& panel) { return panel.robotModel_; }
  static QString fixedFrame(RvizViewPanel& panel) { return panel.manager_->getFixedFrame(); }
  static rviz::ViewController* view(RvizViewPanel& panel) {
    return panel.manager_->getViewManager()->getCurrent();
  }
  static bool bounded(const RvizViewPanel& panel) { return panel.displayBounds_->restricted(); }
  static std::uint64_t calibrationGeneration(RvizViewPanel& panel) {
    std::lock_guard<std::mutex> lock(panel.intrusionMutex_);
    return panel.fullCalibrationGeneration_;
  }
  static void delayedCalibration(RvizViewPanel& panel,
      const sensor_msgs::PointCloud2::ConstPtr& message, std::uint64_t generation) {
    panel.fullCalibrationCloudCallback(message, generation);
  }
  static bool pendingCalibration(RvizViewPanel& panel) {
    std::lock_guard<std::mutex> lock(panel.intrusionMutex_);
    return static_cast<bool>(panel.latestFullCalibrationCloud_);
  }
  static unsigned calibrationDisplaySubscribers(RvizViewPanel& panel) {
    return panel.fullCalibrationCloudPublisher_.getNumSubscribers();
  }
  static std::uint64_t intrusionGeneration(RvizViewPanel& panel) {
    std::lock_guard<std::mutex> lock(panel.intrusionMutex_);
    return panel.intrusionGeneration_;
  }
  static std::size_t intrusionSubscriptions(RvizViewPanel& panel) {
    return panel.intrusionCloudSubscribers_.size();
  }
  static bool pendingIntrusions(RvizViewPanel& panel) {
    std::lock_guard<std::mutex> lock(panel.intrusionMutex_);
    for (const auto& entry : panel.intrusionSources_)
      if (entry.second.cloud) return true;
    return false;
  }
  static void delayedIntrusion(RvizViewPanel& panel,
      const sensor_msgs::PointCloud2::ConstPtr& message, const std::string& topic,
      std::uint64_t generation) {
    panel.calibrationIntrusionCloudCallback(message, topic, generation);
  }
  static void captureViewport(RvizViewPanel& panel, const QString& path) {
    panel.renderPanel_->getRenderWindow()->update();
    panel.renderPanel_->getRenderWindow()->writeContentsToFile(path.toStdString());
  }
  static QRect viewportRect(RvizViewPanel& panel, QWidget* window) {
    return QRect(panel.renderPanel_->mapTo(window, QPoint()), panel.renderPanel_->size());
  }
  static std::size_t renderedObjects(Ogre::SceneNode* node) {
    std::size_t count = 0;
    for (unsigned short i = 0; i < node->numAttachedObjects(); ++i)
      if (!node->getAttachedObject(i)->getBoundingBox().isNull()) ++count;
    auto children = node->getChildIterator();
    while (children.hasMoreElements())
      count += renderedObjects(static_cast<Ogre::SceneNode*>(children.getNext()));
    return count;
  }
  // 收集实际可见的 URDF 实体，检查几何而非仅验证属性存在。
  // Collect rendered URDF entities so tests inspect geometry, not just display properties.
  static std::vector<Ogre::Entity*> visibleEntities(Ogre::SceneNode* node) {
    std::vector<Ogre::Entity*> entities;
    for (unsigned short i = 0; i < node->numAttachedObjects(); ++i) {
      auto* entity = dynamic_cast<Ogre::Entity*>(node->getAttachedObject(i));
      if (entity && entity->isVisible() && !entity->getBoundingBox().isNull())
        entities.push_back(entity);
    }
    auto children = node->getChildIterator();
    while (children.hasMoreElements()) {
      const auto childEntities = visibleEntities(static_cast<Ogre::SceneNode*>(children.getNext()));
      entities.insert(entities.end(), childEntities.begin(), childEntities.end());
    }
    return entities;
  }
  static std::size_t modelTriangles(const std::vector<Ogre::Entity*>& entities) {
    std::size_t count = 0;
    for (const auto* entity : entities) {
      const auto mesh = entity->getMesh();
      for (unsigned short i = 0; i < mesh->getNumSubMeshes(); ++i) {
        const auto* submesh = mesh->getSubMesh(i);
        if (submesh->operationType == Ogre::RenderOperation::OT_TRIANGLE_LIST)
          count += submesh->indexData->indexCount / 3;
      }
    }
    return count;
  }
};

namespace {

// 递归复制到临时目录，所有保存测试与包内配置隔离。 / Copy fixtures; saving never changes package configuration.
bool copyTree(const QString& source, const QString& target) {
  if (!QDir().mkpath(target)) return false;
  const auto entries = QDir(source).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot);
  for (const auto& entry : entries) {
    const QString destination = QDir(target).filePath(entry.fileName());
    if (entry.isDir() ? !copyTree(entry.filePath(), destination)
                      : !QFile::copy(entry.filePath(), destination)) return false;
  }
  return true;
}

// 驱动 Qt 事件和 ROS 后台回显，使用单调计时避免依赖 /clock。 / Pump Qt events with monotonic wall timeout.
bool waitUntil(const std::function<bool()>& predicate, int timeoutMs = 3000) {
  QElapsedTimer elapsed;
  elapsed.start();
  while (!predicate() && elapsed.elapsed() < timeoutMs) {
    QApplication::processEvents(QEventLoop::AllEvents, 10);
    QThread::msleep(5);
  }
  QApplication::processEvents(QEventLoop::AllEvents, 10);
  return predicate();
}

// 仅在隔离 master 上构造已标定输入；源时间为零以验证接收时间语义。
// Build calibrated fixtures on the isolated master; zero stamps exercise receipt-time freshness.
sensor_msgs::PointCloud2 calibrationCloud(std::initializer_list<pcl::PointXYZ> points,
                                        unsigned sequence = 1U) {
  pcl::PointCloud<pcl::PointXYZ> cloud;
  for (const auto& point : points) cloud.push_back(point);
  sensor_msgs::PointCloud2 result;
  pcl::toROSMsg(cloud, result);
  result.header.frame_id = "base_link";
  result.header.seq = sequence;
  return result;
}

struct CalibrationRuntime {
  forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot filter;
  forklift_perception_business::Forklift3DProtectionConfigSnapshot protection;
  forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot evaluator;

  // 两个后雷达刻意不参加防护融合。 / Rear sensors deliberately bypass protection fusion.
  explicit CalibrationRuntime(uint64_t revision = 100U) {
    filter.config_revision = protection.config_revision = evaluator.config_revision = revision;
    filter.identity.profile_id = "eight";
    filter.identity.profile_version = 2U;
    filter.identity.calibration_version = 1U;
    filter.identity.effective_sha256 = "calibration-display-fixture";
    protection.identity = evaluator.identity = filter.identity;
    filter.base_frame = protection.base_frame = evaluator.base_frame = "base_link";
    filter.sensor_receive_timeout_ms = 2000U;
    protection.sensor_receive_timeout_ms = 800U;
    protection.body_3d.sensor_receive_timeout_ms = 800U;
    protection.body_3d.enabled = true;
    evaluator.input_timeout_ms = 800U;
    evaluator.enabled = false;
    for (const std::string& id : {std::string("bleft"), std::string("bright")}) {
      forklift_perception_business::SensorConfig sensor;
      sensor.sensor_id = id;
      sensor.kind = "single_line";
      sensor.enabled = true;
      sensor.fusion_enabled = false;
      sensor.debug_topic = "/console_test/calibrated/" + id + "/calibration";
      sensor.output_topic = "/console_test/filtered/" + id;
      filter.sensors.push_back(sensor);
    }
    forklift_perception_business::DirectionConfig rear;
    rear.direction = "rear";
    rear.enabled = true;
    for (std::size_t index = 0; index < filter.sensors.size(); ++index) {
      forklift_perception_business::RegionGroupConfig group;
      group.group_id = index == 0U ? "rear_left_fork" : "rear_right_fork";
      group.enabled = true;
      group.cloud_source = filter.sensors[index].sensor_id;
      forklift_perception_business::SafetyBox box;
      box.id = "rear_stop";
      box.enabled = true;
      box.center_x = -2.0;
      box.center_y = index == 0U ? 0.7 : -0.7;
      box.center_z = 0.0;
      box.length = 1.0; box.width = 0.5; box.height = 2.0;
      group.stop_boxes.push_back(box);
      rear.groups.push_back(group);
    }
    protection.directions.push_back(rear);
    protection.body_3d.directions = protection.directions;
  }

  std::string topic(std::size_t index) const { return filter.sensors[index].output_topic; }
  void revision(uint64_t value) {
    filter.config_revision = protection.config_revision = evaluator.config_revision = value;
  }
  // 直接面板测试使用相同绝对框位置。 / Direct-panel tests use the same absolute box geometry.
  Profile profile() const {
    Profile result;
    result.bodyEnabled = protection.body_3d.enabled;
    result.routeEnabled = false;
    result.rearReferenceOffset = {0.3, 0.0, -0.75};
    DirectionGroups rear;
    rear.direction = QStringLiteral("rear");
    rear.enabled = protection.directions.front().enabled;
    for (const auto& source : protection.directions.front().groups) {
      RegionGroup group;
      group.id = QString::fromStdString(source.group_id);
      group.zone.enabled = source.enabled;
      group.zone.cloudSources = QStringList{QString::fromStdString(source.cloud_source)};
      group.zone.stopBoxes.clear();
      group.zone.decelBoxes.clear();
      for (const auto& sourceBox : source.stop_boxes) {
        NamedBox box;
        box.key = QString::fromStdString(sourceBox.id);
        box.enabled = sourceBox.enabled;
        box.box.x = sourceBox.center_x; box.box.y = sourceBox.center_y;
        box.box.z = sourceBox.center_z;
        box.box.length = sourceBox.length; box.box.width = sourceBox.width;
        box.box.height = sourceBox.height;
        group.zone.stopBoxes.append(box);
      }
      rear.groups.append(group);
    }
    result.directionGroups.append(rear);
    return result;
  }
  void apply(RvizViewPanel& panel) const {
    panel.setRuntimePointCloudConfig(filter, protection, evaluator);
    panel.setBodyZones(profile());
    panel.setRouteProfile(profile());
  }
};

// 显示捕获使用测试私有队列，禁止驱动默认控制回调队列。 / Capture on a private queue, never spin control callbacks.
class IntrusionCapture {
 public:
  IntrusionCapture() {
    node_.setCallbackQueue(&queue_);
    subscriber_ = node_.subscribe<sensor_msgs::PointCloud2>(
        "/forklift_perception_console/display/intrusions", 1,
        [this](const sensor_msgs::PointCloud2::ConstPtr& message) { latest = message; ++received; });
  }
  bool connected() const { return subscriber_.getNumPublishers() > 0U; }
  void pump() { queue_.callAvailable(ros::WallDuration(0)); }
  bool count(std::size_t expected) {
    pump();
    return latest && static_cast<std::size_t>(latest->width) * latest->height == expected;
  }
  bool hasPoint(float x, float y) {
    pump();
    if (!latest) return false;
    pcl::PointCloud<pcl::PointXYZ> points;
    pcl::fromROSMsg(*latest, points);
    return std::any_of(points.begin(), points.end(), [x, y](const pcl::PointXYZ& point) {
      return std::fabs(point.x - x) < 0.001F && std::fabs(point.y - y) < 0.001F;
    });
  }
  sensor_msgs::PointCloud2::ConstPtr latest;
  unsigned received{0U};

 private:
  ros::CallbackQueue queue_;
  ros::NodeHandle node_;
  ros::Subscriber subscriber_;
};

// 模拟真实模态按钮，意外弹窗自动取消，避免回归测试永久阻塞。 / Answer modal buttons and reject unexpected dialogs safely.
class ModalAnswer {
 public:
  explicit ModalAnswer(const QString& answer) : answer_(answer) {
    QObject::connect(&timer_, &QTimer::timeout, [&] {
      auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
      if (!box) return;
      if (box->windowTitle() == QStringLiteral("操作失败") ||
          box->windowTitle() == QStringLiteral("操作结果")) return;
      for (auto* button : box->buttons()) {
        if (button->text() == answer_ || button->text() == QStringLiteral("继续保存")) {
          ++answers_;
          button->click();
          return;
        }
      }
      ++unexpected_;
      box->reject();
    });
    timer_.start(10);
  }
  int answers() const { return answers_; }
  int unexpected() const { return unexpected_; }

 private:
  QString answer_;
  QTimer timer_;
  int answers_{0};
  int unexpected_{0};
};

class MainWindowModes : public ::testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(temporary_.isValid());
    root_ = QDir(temporary_.path()).filePath(QStringLiteral("perception"));
    const QString source = QDir(QFileInfo(QString::fromUtf8(__FILE__)).absolutePath())
        .filePath(QStringLiteral("../config/perception"));
    ASSERT_TRUE(copyTree(source, root_));
    // 操作结果弹窗仅确认；保存/放弃/删除确认仍由各测试明确选择。
    // Acknowledge results; individual tests still choose destructive and unsaved-change confirmations.
    QObject::connect(&resultDialogs_, &QTimer::timeout, [this] {
      auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
      if (box && (box->windowTitle() == QStringLiteral("操作失败") ||
                  box->windowTitle() == QStringLiteral("操作结果"))) {
        resultMessages_.append(box->text());
        box->accept();
      }
    });
    resultDialogs_.start(5);
    ros::NodeHandle privateNode("~");
    privateNode.setParam("display_voxel_leaf_size", 0.10);
    privateNode.setParam("display_update_hz", 4.0);
    privateNode.setParam("display_max_points", 5000);
    privateNode.setParam("vehicle_status_topic", "/console_test/vehicle_status");
    privateNode.setParam("vehicle_status_timeout_ms", 2000);
    // 仅写入测试自己的 master；不同全局模型可发现误用 /robot_description。
    // The isolated master contains a different global model to expose accidental fallback.
    node_.setParam("/robot_description", std::string(R"(
      <robot name="global_model_must_not_load"><link name="base_link"><visual>
        <origin xyz="20 0 0"/><geometry><sphere radius="5"/></geometry>
      </visual></link></robot>)"));
    node_.setParam("/robot_description_console", std::string(R"(
      <robot name="console_primitive_fixture"><link name="base_link">
        <visual><origin xyz="0.45 -0.25 0.6" rpy="0.2 -0.3 0.4"/>
          <geometry><box size="1.65 0.87 0.9"/></geometry>
          <material name="console_orange"><color rgba="0.9 0.6 0.1 1"/></material>
        </visual>
        <collision><origin xyz="4 0 0"/>
          <geometry><box size="0.2 0.2 0.2"/></geometry>
        </collision>
      </link></robot>)"));
    // 真实模型验收仅覆盖图形用例，默认策略测试仍使用确定的 primitive。
    // A real URDF may replace only the graphics fixture; policy tests keep deterministic primitives.
    const QString acceptanceUrdf = qEnvironmentVariable("CONSOLE_ACCEPTANCE_URDF_PATH");
    if (!acceptanceUrdf.isEmpty() && std::string(::testing::UnitTest::GetInstance()
        ->current_test_info()->name()) ==
        "DebugCloudRendersOutsideBoundsAndEmptyCloudClearsPreviousPoints") {
      QFile urdf(acceptanceUrdf);
      ASSERT_TRUE(urdf.open(QIODevice::ReadOnly)) << acceptanceUrdf.toStdString();
      node_.setParam("/robot_description_console", urdf.readAll().toStdString());
    }
    VehicleModel vehicle;
    vehicle.vehicleId = QStringLiteral("forklift-01");
    vehicle.length = 1.65; vehicle.width = 0.87;
    vehicle.height = 1.5; vehicle.rearOverhang = 0.3;
    window_ = std::make_shared<MainWindow>(root_, vehicle, QString(),
        QStringLiteral("/console_test/route"), QStringLiteral("test-password"));
    MainWindowTestAccess::localRoot(*window_, root_);
    publisher_ = node_.advertise<autoware_msgs::VehicleStatus>("/console_test/vehicle_status", 1, false);
    ASSERT_TRUE(waitUntil([&] { return publisher_.getNumSubscribers() != 0; }));
    QObject::connect(&heartbeat_, &QTimer::timeout, [&] { publisher_.publish(task_); });
  }

  void TearDown() override {
    heartbeat_.stop();
    publisher_.shutdown();
    if (window_) {
      MainWindowTestAccess::clearDirty(*window_);
      window_.reset();
    }
    resultDialogs_.stop();
    QApplication::processEvents();
  }

  bool vehicleStatus(int state, const QString& description = QStringLiteral("测试状态")) {
    task_.Vehicle.vehicle_state = state;
    task_.Vehicle.vehicle_descr = description.toStdString();
    publisher_.publish(task_);
    heartbeat_.start(75);
    return waitUntil([&] {
      return MainWindowTestAccess::adapter(*window_)->runtimeEditsAllowed() == (state == 1) &&
          MainWindowTestAccess::taskSummary(*window_).contains(
              QStringLiteral("状态 %1").arg(state));
    });
  }

  void seedEdit() {
    ASSERT_TRUE(vehicleStatus(1, QStringLiteral("空闲")));
    QString error;
    ASSERT_TRUE(MainWindowTestAccess::seedEdit(*window_, root_, &error)) << error.toStdString();
  }

  void loadTraining() {
    ASSERT_TRUE(MainWindowTestAccess::setAdministrator(*window_, true));
    MainWindowTestAccess::enterTraining(*window_);
    ASSERT_TRUE(MainWindowTestAccess::training(*window_));
    auto* selector = MainWindowTestAccess::selector(*window_);
    const int index = selector->findData(QStringLiteral("eight:2:p"));
    ASSERT_GE(index, 0);
    selector->setCurrentIndex(index);
    MainWindowTestAccess::loadSelected(*window_);
    ASSERT_TRUE(MainWindowTestAccess::reference(*window_)->isEnabled());
  }

  void expectLocked() {
    EXPECT_TRUE(MainWindowTestAccess::editing(*window_));
    EXPECT_TRUE(MainWindowTestAccess::reference(*window_)->isReadOnly());
    EXPECT_FALSE(MainWindowTestAccess::reference(*window_)->isEnabled());
    EXPECT_TRUE(MainWindowTestAccess::parameter(*window_)->isReadOnly());
    EXPECT_TRUE(MainWindowTestAccess::notes(*window_)->isReadOnly());
    for (auto* button : {MainWindowTestAccess::applyButton(*window_),
                         MainWindowTestAccess::saveButton(*window_),
                         MainWindowTestAccess::createButton(*window_),
                         MainWindowTestAccess::deleteButton(*window_),
                         MainWindowTestAccess::loadButton(*window_)}) {
      EXPECT_FALSE(button->isEnabled()) << button->text().toStdString();
    }
    EXPECT_FALSE(MainWindowTestAccess::selector(*window_)->isEnabled());
  }

  QTemporaryDir temporary_;
  QString root_;
  ros::NodeHandle node_;
  ros::Publisher publisher_;
  autoware_msgs::VehicleStatus task_;
  QTimer heartbeat_;
  QTimer resultDialogs_;
  QStringList resultMessages_;
  std::shared_ptr<MainWindow> window_;
};

TEST_F(MainWindowModes, FixedConditionAllowsSaveAndBlocksBaseApplyCreateDelete) {
  seedEdit();
  MainWindowTestAccess::conditionDraft(*window_, QStringLiteral("special_rotation"));
  EXPECT_TRUE(MainWindowTestAccess::saveButton(*window_)->isEnabled());
  EXPECT_FALSE(MainWindowTestAccess::applyButton(*window_)->isEnabled());
  EXPECT_FALSE(MainWindowTestAccess::createButton(*window_)->isEnabled());
  EXPECT_FALSE(MainWindowTestAccess::deleteButton(*window_)->isEnabled());
  EXPECT_TRUE(MainWindowTestAccess::conditionEnable(*window_)->isEnabled());
  MainWindowTestAccess::conditionDraft(*window_, QStringLiteral("special_unloading"));
  EXPECT_FALSE(MainWindowTestAccess::conditionEnable(*window_)->isEnabled());
  EXPECT_TRUE(MainWindowTestAccess::saveButton(*window_)->isEnabled());
}

TEST_F(MainWindowModes, AddedIndependentGroupRemainsSelectableAcrossDirections) {
  seedEdit();
  const int original = MainWindowTestAccess::groupCount(*window_);
  MainWindowTestAccess::addGroup(*window_);
  EXPECT_EQ(original + 1, MainWindowTestAccess::groupCount(*window_));
  const QString added = MainWindowTestAccess::groupId(*window_);
  MainWindowTestAccess::changeDirection(*window_, 1);
  MainWindowTestAccess::changeDirection(*window_, 0);
  EXPECT_GE(MainWindowTestAccess::groupSelector(*window_)->findData(added), 0);
}

TEST_F(MainWindowModes, CalibrationIntrusionsUseRearSourcesAndExcludeCrossSourceHits) {
  window_->show();
  auto* preview = MainWindowTestAccess::preview(*window_);
  CalibrationRuntime config;
  config.apply(*preview);
  IntrusionCapture capture;
  auto left = node_.advertise<sensor_msgs::PointCloud2>(config.topic(0), 1, false);
  auto right = node_.advertise<sensor_msgs::PointCloud2>(config.topic(1), 1, false);
  auto fused = node_.advertise<sensor_msgs::PointCloud2>("/forklift_perception/points_fused", 1, false);
  ASSERT_TRUE(waitUntil([&] { return left.getNumSubscribers() == 1U &&
      right.getNumSubscribers() == 1U && capture.connected(); }));
  EXPECT_EQ(0U, fused.getNumSubscribers());
  left.publish(calibrationCloud({{-2.0F, 0.7F, 0.0F}, {-2.4F, -0.7F, 0.0F}}));
  right.publish(calibrationCloud({{-2.0F, -0.7F, 0.0F}, {-2.4F, 0.7F, 0.0F}}));
  ASSERT_TRUE(waitUntil([&] { return capture.count(2U); }));
  EXPECT_TRUE(capture.hasPoint(-2.0F, 0.7F));
  EXPECT_TRUE(capture.hasPoint(-2.0F, -0.7F));
  EXPECT_FALSE(capture.hasPoint(-2.4F, 0.7F));
  EXPECT_FALSE(capture.hasPoint(-2.4F, -0.7F));
  EXPECT_EQ("base_link", capture.latest->header.frame_id);
  auto* scene = RvizViewPanelTestAccess::intrusionCloud(*preview)->getSceneNode();
  ASSERT_TRUE(waitUntil([&] { return RvizViewPanelTestAccess::renderedObjects(scene) > 0U; }));
  // 自身窗口和 OGRE 视口合成，不采集桌面其他应用。 / Capture only this window and its OGRE viewport.
  const QString screenshot = qEnvironmentVariable("CONSOLE_CALIBRATION_SCREENSHOT");
  if (!screenshot.isEmpty()) {
    const QString viewport = screenshot + QStringLiteral(".rviz.png");
    RvizViewPanelTestAccess::captureViewport(*preview, viewport);
    QPixmap composed = window_->grab();
    QPainter painter(&composed);
    painter.drawPixmap(RvizViewPanelTestAccess::viewportRect(*preview, window_.get()), QPixmap(viewport));
    painter.end();
    ASSERT_TRUE(composed.save(screenshot));
  }
}

TEST_F(MainWindowModes, CalibrationCustomTopicAliasesAndOverlappingRegionsOutputOnePoint) {
  auto* preview = MainWindowTestAccess::preview(*window_);
  CalibrationRuntime config;
  config.filter.sensors[0].output_topic = "/console_test/custom/aliased_lidar/filtered";
  config.filter.sensors[1].output_topic = config.filter.sensors[0].output_topic;
  config.protection.directions.front().groups[1].stop_boxes.front().center_y = 0.7;
  config.apply(*preview);
  // 多来源并集与重叠框不能重复插入同一个源点。 / Source unions and overlapping boxes must not duplicate a source point.
  Profile profile = config.profile();
  profile.directionGroups.front().groups.front().zone.cloudSources.append(QStringLiteral("bright"));
  preview->setBodyZones(profile);
  IntrusionCapture capture;
  auto shared = node_.advertise<sensor_msgs::PointCloud2>(config.topic(0), 1, false);
  auto conventional = node_.advertise<sensor_msgs::PointCloud2>(
      config.filter.sensors[0].debug_topic, 1, false);
  ASSERT_TRUE(waitUntil([&] { return shared.getNumSubscribers() == 1U && capture.connected(); }));
  EXPECT_EQ(1U, RvizViewPanelTestAccess::intrusionSubscriptions(*preview));
  EXPECT_EQ(0U, conventional.getNumSubscribers());
  shared.publish(calibrationCloud({{-2.0F, 0.7F, 0.0F}}));
  ASSERT_TRUE(waitUntil([&] { return capture.count(1U); }));
  EXPECT_TRUE(capture.hasPoint(-2.0F, 0.7F));
}

TEST_F(MainWindowModes, CalibrationExpiryKeepsFreshSourceThenClearsWithoutNewMessages) {
  auto* preview = MainWindowTestAccess::preview(*window_);
  CalibrationRuntime config;
  config.apply(*preview);
  IntrusionCapture capture;
  auto left = node_.advertise<sensor_msgs::PointCloud2>(config.topic(0), 1, false);
  auto right = node_.advertise<sensor_msgs::PointCloud2>(config.topic(1), 1, false);
  ASSERT_TRUE(waitUntil([&] { return left.getNumSubscribers() == 1U &&
      right.getNumSubscribers() == 1U && capture.connected(); }));
  QTimer heartbeat;
  QObject::connect(&heartbeat, &QTimer::timeout, [&] {
    right.publish(calibrationCloud({{-2.0F, -0.7F, 0.0F}}));
  });
  heartbeat.start(75);
  left.publish(calibrationCloud({{-2.0F, 0.7F, 0.0F}}));
  ASSERT_TRUE(waitUntil([&] { return capture.count(2U); }));
  ASSERT_TRUE(waitUntil([&] { return capture.count(1U) && capture.hasPoint(-2.0F, -0.7F); }, 2200));
  EXPECT_FALSE(capture.hasPoint(-2.0F, 0.7F));
  heartbeat.stop();
  ASSERT_TRUE(waitUntil([&] { return capture.count(0U); }, 2200));
  EXPECT_EQ("base_link", capture.latest->header.frame_id);
  EXPECT_EQ(1U, capture.latest->height);
  EXPECT_TRUE(capture.latest->data.empty());
}

TEST_F(MainWindowModes, CalibrationInvalidMemberDoesNotDiscardOtherFreshMembers) {
  auto* preview = MainWindowTestAccess::preview(*window_);
  CalibrationRuntime config;
  config.apply(*preview);
  IntrusionCapture capture;
  auto left = node_.advertise<sensor_msgs::PointCloud2>(config.topic(0), 1, false);
  auto right = node_.advertise<sensor_msgs::PointCloud2>(config.topic(1), 1, false);
  ASSERT_TRUE(waitUntil([&] { return left.getNumSubscribers() == 1U &&
      right.getNumSubscribers() == 1U && capture.connected(); }));
  QTimer heartbeat;
  auto valid = calibrationCloud({{-2.0F, 0.7F, 0.0F}});
  QObject::connect(&heartbeat, &QTimer::timeout, [&] { left.publish(valid); });
  heartbeat.start(75);
  auto invalid = calibrationCloud({{-2.0F, -0.7F, 0.0F}});
  invalid.header.frame_id = "untransformed_lidar";
  right.publish(invalid);
  ASSERT_TRUE(waitUntil([&] { return capture.count(1U) && capture.hasPoint(-2.0F, 0.7F); }));
  invalid.header.frame_id = "base_link";
  invalid.data.resize(1U);
  right.publish(invalid);
  ASSERT_TRUE(waitUntil([&] { return capture.count(1U) && capture.hasPoint(-2.0F, 0.7F); }));
  heartbeat.stop();
  valid.width = valid.row_step = 0U;
  valid.data.clear();
  left.publish(valid);
  ASSERT_TRUE(waitUntil([&] { return capture.count(0U); }));
}

TEST_F(MainWindowModes, CalibrationDisabledDirectionsGroupsAndBoxesClearTheirPoints) {
  auto* preview = MainWindowTestAccess::preview(*window_);
  CalibrationRuntime config;
  config.apply(*preview);
  IntrusionCapture capture;
  auto source = node_.advertise<sensor_msgs::PointCloud2>(config.topic(0), 1, false);
  ASSERT_TRUE(waitUntil([&] { return source.getNumSubscribers() == 1U && capture.connected(); }));
  const auto input = calibrationCloud({{-2.0F, 0.7F, 0.0F}});
  for (int level = 0; level < 4; ++level) {
    Profile profile = config.profile();
    preview->setBodyZones(profile);
    ASSERT_TRUE(waitUntil([&] { return source.getNumSubscribers() == 1U; }));
    source.publish(input);
    ASSERT_TRUE(waitUntil([&] { return capture.count(1U); }));
    if (level == 0) profile.bodyEnabled = false;
    if (level == 1) profile.directionGroups.front().enabled = false;
    if (level == 2) profile.directionGroups.front().groups.front().zone.enabled = false;
    if (level == 3) profile.directionGroups.front().groups.front().zone.stopBoxes.front().enabled = false;
    preview->setBodyZones(profile);
    ASSERT_TRUE(waitUntil([&] { return capture.count(0U); }));
  }
}

TEST_F(MainWindowModes, CalibrationRuntimeSwitchClearsCacheAndRejectsOldCallbacks) {
  auto* preview = MainWindowTestAccess::preview(*window_);
  CalibrationRuntime config;
  config.apply(*preview);
  IntrusionCapture capture;
  auto oldSource = node_.advertise<sensor_msgs::PointCloud2>(config.topic(0), 1, false);
  ASSERT_TRUE(waitUntil([&] { return oldSource.getNumSubscribers() == 1U && capture.connected(); }));
  const auto input = calibrationCloud({{-2.0F, 0.7F, 0.0F}});
  oldSource.publish(input);
  ASSERT_TRUE(waitUntil([&] { return capture.count(1U); }));
  const auto previous = RvizViewPanelTestAccess::intrusionGeneration(*preview);
  const std::string oldTopic = config.topic(0);
  config.filter.sensors[0].output_topic = "/console_test/replacement/bleft/filtered";
  config.revision(101U);
  config.apply(*preview);
  auto replacement = node_.advertise<sensor_msgs::PointCloud2>(config.topic(0), 1, false);
  ASSERT_TRUE(waitUntil([&] { return oldSource.getNumSubscribers() == 0U &&
      replacement.getNumSubscribers() == 1U && capture.count(0U); }));
  EXPECT_GT(RvizViewPanelTestAccess::intrusionGeneration(*preview), previous);
  RvizViewPanelTestAccess::delayedIntrusion(*preview,
      boost::make_shared<sensor_msgs::PointCloud2>(input), oldTopic, previous);
  EXPECT_FALSE(RvizViewPanelTestAccess::pendingIntrusions(*preview));
  replacement.publish(input);
  ASSERT_TRUE(waitUntil([&] { return capture.count(1U); }));
  const auto beforeExtrinsic = RvizViewPanelTestAccess::intrusionGeneration(*preview);
  config.filter.sensors[0].translation_x = 0.1;
  config.revision(102U);
  config.apply(*preview);
  EXPECT_GT(RvizViewPanelTestAccess::intrusionGeneration(*preview), beforeExtrinsic);
  EXPECT_FALSE(RvizViewPanelTestAccess::pendingIntrusions(*preview));
  ASSERT_TRUE(waitUntil([&] { return capture.count(0U); }));
}

TEST_F(MainWindowModes, CalibrationToggleAndTrainingDropCachedIntrusionsBeforeResuming) {
  window_->show();
  auto* preview = MainWindowTestAccess::preview(*window_);
  CalibrationRuntime config;
  config.apply(*preview);
  IntrusionCapture capture;
  auto source = node_.advertise<sensor_msgs::PointCloud2>(config.topic(0), 1, false);
  ASSERT_TRUE(waitUntil([&] { return source.getNumSubscribers() == 1U && capture.connected(); }));
  auto* scene = RvizViewPanelTestAccess::intrusionCloud(*preview)->getSceneNode();
  const auto input = calibrationCloud({{-2.0F, 0.7F, 0.0F}});
  source.publish(input);
  ASSERT_TRUE(waitUntil([&] { return capture.count(1U) &&
      RvizViewPanelTestAccess::renderedObjects(scene) > 0U; }));
  const auto previous = RvizViewPanelTestAccess::intrusionGeneration(*preview);
  MainWindowTestAccess::intrusionCloud(*window_)->setChecked(false);
  ASSERT_TRUE(waitUntil([&] { return source.getNumSubscribers() == 0U; }));
  MainWindowTestAccess::intrusionCloud(*window_)->setChecked(true);
  ASSERT_TRUE(waitUntil([&] { return source.getNumSubscribers() == 1U && capture.count(0U); }));
  RvizViewPanelTestAccess::delayedIntrusion(*preview,
      boost::make_shared<sensor_msgs::PointCloud2>(input), config.topic(0), previous);
  EXPECT_FALSE(RvizViewPanelTestAccess::pendingIntrusions(*preview));
  source.publish(input);
  ASSERT_TRUE(waitUntil([&] { return capture.count(1U) &&
      RvizViewPanelTestAccess::renderedObjects(scene) > 0U; }));
  ASSERT_TRUE(MainWindowTestAccess::setAdministrator(*window_, true));
  MainWindowTestAccess::enterTraining(*window_);
  ASSERT_TRUE(MainWindowTestAccess::training(*window_));
  ASSERT_TRUE(waitUntil([&] { return source.getNumSubscribers() == 0U &&
      RvizViewPanelTestAccess::renderedObjects(scene) == 0U; }));
  EXPECT_FALSE(RvizViewPanelTestAccess::pendingIntrusions(*preview));
  MainWindowTestAccess::enterFollow(*window_);
  ASSERT_TRUE(waitUntil([&] { return source.getNumSubscribers() == 1U && capture.connected(); }));
  EXPECT_EQ(0U, RvizViewPanelTestAccess::renderedObjects(scene));
  ASSERT_TRUE(waitUntil([&] { return capture.count(0U); }));
  source.publish(input);
  ASSERT_TRUE(waitUntil([&] { return capture.count(1U) &&
      RvizViewPanelTestAccess::renderedObjects(scene) > 0U; }));
}

TEST_F(MainWindowModes, CalibrationEditUsesDraftGeometryAndLatestRuntimeTopics) {
  ASSERT_TRUE(vehicleStatus(1, QStringLiteral("空闲")));
  CalibrationRuntime config;
  auto filter = node_.advertise<forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot>(
      "/forklift_perception/applied_config/filter", 1, true);
  auto protection = node_.advertise<forklift_perception_business::Forklift3DProtectionConfigSnapshot>(
      "/forklift_perception/applied_config/protection", 1, true);
  auto evaluator = node_.advertise<forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot>(
      "/forklift_perception/applied_config/trajectory_evaluator", 1, true);
  ASSERT_TRUE(waitUntil([&] { return filter.getNumSubscribers() > 0U &&
      protection.getNumSubscribers() > 0U && evaluator.getNumSubscribers() > 0U; }));
  filter.publish(config.filter); protection.publish(config.protection); evaluator.publish(config.evaluator);
  ASSERT_TRUE(waitUntil([&] { return MainWindowTestAccess::runtimeRevision(*window_) == 100U; }));
  IntrusionCapture capture;
  auto first = node_.advertise<sensor_msgs::PointCloud2>(config.topic(0), 1, false);
  ASSERT_TRUE(waitUntil([&] { return first.getNumSubscribers() == 1U && capture.connected(); }));
  first.publish(calibrationCloud({{-2.0F, 0.7F, 0.0F}}));
  ASSERT_TRUE(waitUntil([&] { return capture.count(1U); }));

  CalibrationRuntime draft = config;
  draft.filter.sensors[0].output_topic = "/console_test/draft_must_not_subscribe/filtered";
  draft.protection.directions.front().groups.front().stop_boxes.front().center_x = -3.0;
  MainWindowTestAccess::showDraft(*window_, draft.filter, draft.protection, draft.evaluator);
  auto draftSource = node_.advertise<sensor_msgs::PointCloud2>(draft.topic(0), 1, false);
  EXPECT_EQ(0U, draftSource.getNumSubscribers());
  EXPECT_EQ(1U, first.getNumSubscribers());

  config.revision(101U);
  config.filter.sensors[0].output_topic = "/console_test/live_new_filtered/bleft";
  config.protection.directions.front().groups.front().stop_boxes.front().center_x = -1.0;
  config.protection.body_3d.directions = config.protection.directions;
  filter.publish(config.filter); protection.publish(config.protection); evaluator.publish(config.evaluator);
  ASSERT_TRUE(waitUntil([&] { return MainWindowTestAccess::runtimeRevision(*window_) == 101U; }));
  auto replacement = node_.advertise<sensor_msgs::PointCloud2>(config.topic(0), 1, false);
  ASSERT_TRUE(waitUntil([&] { return first.getNumSubscribers() == 0U && replacement.getNumSubscribers() == 1U; }));
  replacement.publish(calibrationCloud({{-1.0F, 0.7F, 0.0F}, {-3.0F, 0.7F, 0.0F}}));
  ASSERT_TRUE(waitUntil([&] { return capture.count(1U) && capture.hasPoint(-3.0F, 0.7F); }));
  EXPECT_FALSE(capture.hasPoint(-1.0F, 0.7F));
  EXPECT_TRUE(MainWindowTestAccess::editing(*window_));
  EXPECT_TRUE(MainWindowTestAccess::dirty(*window_));
  EXPECT_EQ(0U, draftSource.getNumSubscribers());

  MainWindowTestAccess::clearDirty(*window_);
  MainWindowTestAccess::enterFollow(*window_);
  replacement.publish(calibrationCloud({{-1.0F, 0.7F, 0.0F}, {-3.0F, 0.7F, 0.0F}}));
  ASSERT_TRUE(waitUntil([&] { return capture.count(1U) && capture.hasPoint(-1.0F, 0.7F); }));
  EXPECT_FALSE(capture.hasPoint(-3.0F, 0.7F));
}

TEST_F(MainWindowModes, FullCalibrationCloudIsIndependentAndSubscribesOnlyWhenEnabled) {
  auto* preview = MainWindowTestAccess::preview(*window_);
  auto* full = MainWindowTestAccess::fullCloud(*window_);
  auto* intrusion = MainWindowTestAccess::intrusionCloud(*window_);
  const bool dirty = MainWindowTestAccess::dirty(*window_);
  auto cloudPublisher = node_.advertise<sensor_msgs::PointCloud2>(
      fullCalibrationPointCloudTopic().toStdString(), 1, false);
  EXPECT_FALSE(full->isChecked());
  EXPECT_FALSE(RvizViewPanelTestAccess::fullCloud(*preview)->isEnabled());
  EXPECT_EQ(0U, cloudPublisher.getNumSubscribers());
  EXPECT_EQ(QStringLiteral("/forklift_perception_console/display/calibration"),
      RvizViewPanelTestAccess::fullCloud(*preview)->subProp("Topic")->getValue().toString());
  EXPECT_EQ(QStringLiteral("rviz/RobotModel"),
      RvizViewPanelTestAccess::model(*preview)->getClassId());

  full->setChecked(true);
  ASSERT_TRUE(waitUntil([&] { return cloudPublisher.getNumSubscribers() == 1U; }));
  EXPECT_TRUE(intrusion->isChecked());
  EXPECT_TRUE(RvizViewPanelTestAccess::intrusionCloud(*preview)->isEnabled());
  intrusion->setChecked(false);
  EXPECT_TRUE(RvizViewPanelTestAccess::fullCloud(*preview)->isEnabled());
  MainWindowTestAccess::pointSize(*window_)->setValue(6.0);
  EXPECT_DOUBLE_EQ(6.0, RvizViewPanelTestAccess::fullCloud(*preview)
      ->subProp("Size (Pixels)")->getValue().toDouble());
  EXPECT_DOUBLE_EQ(6.0, RvizViewPanelTestAccess::intrusionCloud(*preview)
      ->subProp("Size (Pixels)")->getValue().toDouble());
  full->setChecked(false);
  ASSERT_TRUE(waitUntil([&] { return cloudPublisher.getNumSubscribers() == 0U; }));
  EXPECT_FALSE(RvizViewPanelTestAccess::intrusionCloud(*preview)->isEnabled());
  EXPECT_EQ(dirty, MainWindowTestAccess::dirty(*window_));
}

// 捕获显示输出使用独立队列；输入仍经真实源订阅和后台工作线程。
// Capture the preview using its own queue; source data follows the real worker transport.
TEST_F(MainWindowModes, FullCalibrationBackgroundVoxelsBudgetAndThrottleBeforeRviz) {
  auto* preview = MainWindowTestAccess::preview(*window_);
  ros::CallbackQueue queue;
  ros::NodeHandle captureNode;
  captureNode.setCallbackQueue(&queue);
  sensor_msgs::PointCloud2::ConstPtr displayed;
  unsigned received = 0U;
  auto subscriber = captureNode.subscribe<sensor_msgs::PointCloud2>(
      "/forklift_perception_console/display/calibration", 1,
      [&](const sensor_msgs::PointCloud2::ConstPtr& message) { displayed = message; ++received; });
  auto source = node_.advertise<sensor_msgs::PointCloud2>(
      fullCalibrationPointCloudTopic().toStdString(), 1, false);
  MainWindowTestAccess::fullCloud(*window_)->setChecked(true);
  ASSERT_TRUE(waitUntil([&] { return source.getNumSubscribers() == 1U && subscriber.getNumPublishers() > 0U &&
      RvizViewPanelTestAccess::calibrationDisplaySubscribers(*preview) >= 1U; }));
  pcl::PointCloud<pcl::PointXYZ> points;
  for (int index = 0; index != 12000; ++index) {
    points.push_back(pcl::PointXYZ{8.0F + index * 0.2F, 0.01F, 0.01F});
    points.push_back(pcl::PointXYZ{8.01F + index * 0.2F, 0.02F, 0.02F});
  }
  sensor_msgs::PointCloud2 input, expected;
  pcl::toROSMsg(points, input);
  input.header.frame_id = "base_link";
  input.header.stamp = ros::Time(140, 1);
  std::string error;
  ASSERT_TRUE(downsamplePointCloudForDisplay(input, 0.10, &expected, &error, 5000U));
  source.publish(input);
  ASSERT_TRUE(waitUntil([&] { queue.callAvailable(ros::WallDuration(0)); return displayed && displayed->header.stamp == input.header.stamp; }));
  ASSERT_EQ(5000U, displayed->width);
  EXPECT_EQ(expected.data, displayed->data);
  EXPECT_EQ(input.header, displayed->header);
  pcl::PointCloud<pcl::PointXYZ> result;
  pcl::fromROSMsg(*displayed, result);
  EXPECT_GT(result.front().x, 5.0F);

  const unsigned initial = received;
  QElapsedTimer elapsed;
  elapsed.start();
  while (elapsed.elapsed() < 650) {
    input.header.stamp = ros::Time(141, static_cast<unsigned>(elapsed.elapsed() + 1));
    source.publish(input);
    queue.callAvailable(ros::WallDuration(0));
    QApplication::processEvents(QEventLoop::AllEvents, 5);
    QThread::msleep(10);
  }
  queue.callAvailable(ros::WallDuration(0));
  EXPECT_LE(received - initial, 4U);  // 4Hz 显示，不按源频率绘制。 / Bound rendering independently of source rate.
  input.header.stamp = ros::Time(150, 0);
  source.publish(input);
  ASSERT_TRUE(waitUntil([&] { queue.callAvailable(ros::WallDuration(0)); return displayed && displayed->header.stamp == input.header.stamp; }));
  MainWindowTestAccess::fullCloud(*window_)->setChecked(false);
  ASSERT_TRUE(waitUntil([&] { return source.getNumSubscribers() == 0U; }));
}

TEST_F(MainWindowModes, FullCalibrationEmptyAndInvalidCloudClearTheDisplayStream) {
  auto* preview = MainWindowTestAccess::preview(*window_);
  ros::CallbackQueue queue;
  ros::NodeHandle captureNode;
  captureNode.setCallbackQueue(&queue);
  sensor_msgs::PointCloud2::ConstPtr displayed;
  auto subscriber = captureNode.subscribe<sensor_msgs::PointCloud2>(
      "/forklift_perception_console/display/calibration", 1,
      [&](const sensor_msgs::PointCloud2::ConstPtr& message) { displayed = message; });
  auto source = node_.advertise<sensor_msgs::PointCloud2>(
      fullCalibrationPointCloudTopic().toStdString(), 1, false);
  MainWindowTestAccess::fullCloud(*window_)->setChecked(true);
  ASSERT_TRUE(waitUntil([&] { return source.getNumSubscribers() == 1U && subscriber.getNumPublishers() > 0U &&
      RvizViewPanelTestAccess::calibrationDisplaySubscribers(*preview) >= 1U; }));
  pcl::PointCloud<pcl::PointXYZ> points;
  points.push_back(pcl::PointXYZ{8.0F, 0.0F, 0.0F});
  sensor_msgs::PointCloud2 input;
  pcl::toROSMsg(points, input);
  input.header.frame_id = "base_link";
  input.header.stamp = ros::Time(160, 1);
  source.publish(input);
  ASSERT_TRUE(waitUntil([&] { queue.callAvailable(ros::WallDuration(0)); return displayed && displayed->width == 1U; }));
  input.width = 0U;
  input.row_step = 0U;
  input.data.clear();
  input.header.stamp = ros::Time(160, 2);
  source.publish(input);
  ASSERT_TRUE(waitUntil([&] { queue.callAvailable(ros::WallDuration(0)); return displayed && displayed->header.stamp == input.header.stamp; }));
  EXPECT_EQ(0U, displayed->width);
  EXPECT_EQ(1U, displayed->height);
  EXPECT_EQ("base_link", displayed->header.frame_id);
  EXPECT_TRUE(displayed->data.empty());
  pcl::toROSMsg(points, input);
  input.header.frame_id = "map";
  input.header.stamp = ros::Time(160, 3);
  source.publish(input);
  ASSERT_TRUE(waitUntil([&] { queue.callAvailable(ros::WallDuration(0)); return displayed && displayed->header.stamp == input.header.stamp; }));
  EXPECT_EQ(0U, displayed->width);
  EXPECT_EQ("base_link", displayed->header.frame_id);
}

TEST_F(MainWindowModes, FullCalibrationRejectsDelayedPreviousSubscriptionAfterReenable) {
  auto* preview = MainWindowTestAccess::preview(*window_);
  auto* full = MainWindowTestAccess::fullCloud(*window_);
  full->setChecked(true);
  const auto previous = RvizViewPanelTestAccess::calibrationGeneration(*preview);
  full->setChecked(false);
  full->setChecked(true);
  EXPECT_GT(RvizViewPanelTestAccess::calibrationGeneration(*preview), previous);
  sensor_msgs::PointCloud2::Ptr delayed = boost::make_shared<sensor_msgs::PointCloud2>();
  delayed->header.frame_id = "base_link";
  delayed->header.stamp = ros::Time(170, 1);
  // 模拟已脱离ROS队列、仍持有旧订阅代次的延迟回调。
  // Simulate a delayed callback already removed from the ROS queue.
  RvizViewPanelTestAccess::delayedCalibration(*preview, delayed, previous);
  EXPECT_FALSE(RvizViewPanelTestAccess::pendingCalibration(*preview));
}

TEST_F(MainWindowModes, FullCalibrationReleasesLimitsAndRestoresTopViewAndSelector) {
  auto* preview = MainWindowTestAccess::preview(*window_);
  auto* selector = MainWindowTestAccess::viewMode(*window_);
  auto* full = MainWindowTestAccess::fullCloud(*window_);
  auto* view = RvizViewPanelTestAccess::view(*preview);
  view->subProp("Scale")->setValue(100.0);
  view->subProp("X")->setValue(1.25);
  view->subProp("Y")->setValue(-0.5);
  view->subProp("Angle")->setValue(0.3);
  full->setChecked(true);
  EXPECT_FALSE(RvizViewPanelTestAccess::bounded(*preview));
  // A far orbit camera must survive rendering and button zoom in full mode.
  // 全量模式的远距轨道相机必须不再被绘制或缩放按钮拉回 ±5m。
  selector->setCurrentIndex(selector->findData("3d"));
  view = RvizViewPanelTestAccess::view(*preview);
  view->subProp("Distance")->setValue(1000.0);
  preview->zoomOut();
  QApplication::processEvents();
  EXPECT_GT(view->subProp("Distance")->getValue().toDouble(), 1000.0);
  full->setChecked(false);
  view = RvizViewPanelTestAccess::view(*preview);
  EXPECT_EQ(QStringLiteral("rviz/TopDownOrtho"), view->getClassId());
  EXPECT_EQ(QStringLiteral("topdown"), selector->currentData().toString());
  EXPECT_TRUE(RvizViewPanelTestAccess::bounded(*preview));
  EXPECT_NEAR(100.0, view->subProp("Scale")->getValue().toDouble(), 1e-5);
  EXPECT_NEAR(1.25, view->subProp("X")->getValue().toDouble(), 1e-5);
  EXPECT_NEAR(-0.5, view->subProp("Y")->getValue().toDouble(), 1e-5);
  EXPECT_NEAR(0.3, view->subProp("Angle")->getValue().toDouble(), 1e-5);
}

TEST_F(MainWindowModes, FullCalibrationRestoresOrbitCameraAfterChangingViews) {
  auto* preview = MainWindowTestAccess::preview(*window_);
  auto* selector = MainWindowTestAccess::viewMode(*window_);
  selector->setCurrentIndex(selector->findData("3d"));
  auto* view = RvizViewPanelTestAccess::view(*preview);
  view->subProp("Distance")->setValue(4.0);
  view->subProp("Yaw")->setValue(0.7);
  view->subProp("Pitch")->setValue(0.8);
  view->subProp("Focal Point")->subProp("X")->setValue(1.5);
  MainWindowTestAccess::fullCloud(*window_)->setChecked(true);
  selector->setCurrentIndex(selector->findData("topdown"));
  view = RvizViewPanelTestAccess::view(*preview);
  view->subProp("Scale")->setValue(0.01);
  preview->zoomOut();
  EXPECT_LT(view->subProp("Scale")->getValue().toDouble(), 0.01);
  MainWindowTestAccess::fullCloud(*window_)->setChecked(false);
  view = RvizViewPanelTestAccess::view(*preview);
  EXPECT_EQ(QStringLiteral("rviz/Orbit"), view->getClassId());
  EXPECT_EQ(QStringLiteral("3d"), selector->currentData().toString());
  EXPECT_NEAR(4.0, view->subProp("Distance")->getValue().toDouble(), 1e-5);
  EXPECT_NEAR(0.7, view->subProp("Yaw")->getValue().toDouble(), 1e-5);
  EXPECT_NEAR(0.8, view->subProp("Pitch")->getValue().toDouble(), 1e-5);
  EXPECT_NEAR(1.5, view->subProp("Focal Point")->subProp("X")->getValue().toDouble(), 1e-5);
}

TEST_F(MainWindowModes, TrainingPausesAndRestoresFullCalibrationSubscription) {
  window_->show();
  auto cloudPublisher = node_.advertise<sensor_msgs::PointCloud2>(
      fullCalibrationPointCloudTopic().toStdString(), 1, false);
  auto* preview = MainWindowTestAccess::preview(*window_);
  auto* cloudNode = RvizViewPanelTestAccess::fullCloud(*preview)->getSceneNode();
  auto* full = MainWindowTestAccess::fullCloud(*window_);
  full->setChecked(true);
  ASSERT_TRUE(waitUntil([&] { return cloudPublisher.getNumSubscribers() == 1U; }));
  sensor_msgs::PointCloud2 cloud;
  pcl::PointCloud<pcl::PointXYZ> points;
  points.push_back(pcl::PointXYZ{1.0F, 0.0F, 0.5F});
  pcl::toROSMsg(points, cloud);
  cloud.header.frame_id = "base_link";
  cloud.header.stamp = ros::Time::now();
  cloudPublisher.publish(cloud);
  ASSERT_TRUE(waitUntil([&] {
    return RvizViewPanelTestAccess::renderedObjects(cloudNode) > 0U;
  }));
  ASSERT_TRUE(MainWindowTestAccess::setAdministrator(*window_, true));
  MainWindowTestAccess::enterTraining(*window_);
  ASSERT_TRUE(MainWindowTestAccess::training(*window_));
  ASSERT_TRUE(waitUntil([&] { return cloudPublisher.getNumSubscribers() == 0U; }));
  EXPECT_TRUE(full->isChecked());
  EXPECT_FALSE(RvizViewPanelTestAccess::fullCloud(*preview)->isEnabled());
  ASSERT_TRUE(waitUntil([&] {
    return RvizViewPanelTestAccess::renderedObjects(cloudNode) == 0U;
  }));
  MainWindowTestAccess::enterFollow(*window_);
  ASSERT_TRUE(waitUntil([&] { return cloudPublisher.getNumSubscribers() == 1U; }));
  EXPECT_TRUE(full->isChecked());
  EXPECT_TRUE(RvizViewPanelTestAccess::fullCloud(*preview)->isEnabled());
  EXPECT_EQ(0U, RvizViewPanelTestAccess::renderedObjects(cloudNode));
  cloud.header.stamp = ros::Time::now();
  cloudPublisher.publish(cloud);
  ASSERT_TRUE(waitUntil([&] {
    return RvizViewPanelTestAccess::renderedObjects(cloudNode) > 0U;
  }));
}

TEST_F(MainWindowModes, DebugCloudRendersOutsideBoundsAndEmptyCloudClearsPreviousPoints) {
  auto* preview = MainWindowTestAccess::preview(*window_);
  window_->resize(1366, 768);
  window_->show();
  MainWindowTestAccess::fullCloud(*window_)->setChecked(true);
  MainWindowTestAccess::pointSize(*window_)->setValue(5.0);
  auto* view = RvizViewPanelTestAccess::view(*preview);
  view->subProp("Scale")->setValue(18.0);
  view->subProp("X")->setValue(4.0);

  auto cloudPublisher = node_.advertise<sensor_msgs::PointCloud2>(
      fullCalibrationPointCloudTopic().toStdString(), 1, true);
  ASSERT_TRUE(waitUntil([&] { return cloudPublisher.getNumSubscribers() != 0U; }));
  sensor_msgs::PointCloud2 cloud;
  cloud.header.frame_id = "base_link";
  cloud.header.stamp = ros::Time::now();
  sensor_msgs::PointCloud2Modifier modifier(cloud);
  modifier.setPointCloud2FieldsByString(1, "xyz");
  modifier.resize(40);
  sensor_msgs::PointCloud2Iterator<float> x(cloud, "x"), y(cloud, "y"), z(cloud, "z");
  for (int i = 0; i != 40; ++i, ++x, ++y, ++z) {
    *x = 7.0F + 0.05F * static_cast<float>(i);
    *y = i % 2 ? 0.7F : -0.7F;
    *z = 0.4F;
  }
  cloudPublisher.publish(cloud);
  auto* cloudNode = RvizViewPanelTestAccess::fullCloud(*preview)->getSceneNode();
  ASSERT_TRUE(waitUntil([&] {
    return RvizViewPanelTestAccess::renderedObjects(cloudNode) > 0U;
  }));
  EXPECT_FALSE(RvizViewPanelTestAccess::bounded(*preview));

  // RobotModel 直接读取专用 URDF，无模型 Marker 发布者。
  // RobotModel reads its dedicated URDF without any model Marker publisher.
  auto* model = RvizViewPanelTestAccess::model(*preview);
  ASSERT_TRUE(waitUntil([&] {
    return !RvizViewPanelTestAccess::visibleEntities(model->getSceneNode()).empty();
  }));
  const auto modelEntities = RvizViewPanelTestAccess::visibleEntities(model->getSceneNode());
  const auto modelTriangleCount = RvizViewPanelTestAccess::modelTriangles(modelEntities);
  EXPECT_GT(modelTriangleCount, 0U);
  std::cout << "RobotModel visible entities=" << modelEntities.size()
            << " triangles=" << modelTriangleCount << std::endl;

  const QString screenshot = qEnvironmentVariable("CONSOLE_ACCEPTANCE_SCREENSHOT");
  if (!screenshot.isEmpty()) {
    ASSERT_TRUE(QDir().mkpath(QFileInfo(screenshot).absolutePath()));
    // Allow a render cycle before grabbing this window, never the desktop.
    // 等待一次绘制后仅截取测试窗口，避免捕获整个桌面。
    QElapsedTimer rendered;
    rendered.start();
    ASSERT_TRUE(waitUntil([&] { return rendered.elapsed() > 500; }));
    const QString viewportPath = screenshot + QStringLiteral(".rviz.png");
    RvizViewPanelTestAccess::captureViewport(*preview, viewportPath);
    QPixmap capture = window_->grab();
    // Native OGRE windows are black in QWidget::grab; composite their own pixels.
    // QWidget::grab 不含原生 OGRE 窗口，将同一预览窗口的实际帧像素合成进去。
    QPainter painter(&capture);
    painter.drawImage(RvizViewPanelTestAccess::viewportRect(*preview, window_.get()),
                      QImage(viewportPath));
    painter.end();
    ASSERT_TRUE(capture.save(screenshot));
  }


  modifier.resize(0);
  cloud.header.stamp = ros::Time::now();
  cloudPublisher.publish(cloud);
  ASSERT_TRUE(waitUntil([&] {
    return RvizViewPanelTestAccess::renderedObjects(cloudNode) == 0U;
  }));
  EXPECT_EQ(modelEntities.size(),
      RvizViewPanelTestAccess::visibleEntities(model->getSceneNode()).size());

  for (const QSize size : {QSize(800, 600), QSize(1024, 768)}) {
    window_->resize(size);
    QApplication::processEvents();
    auto* full = MainWindowTestAccess::fullCloud(*window_);
    ASSERT_TRUE(full->isVisible());
    ASSERT_TRUE(full->isEnabled());
    const QRect bounds(full->mapTo(window_.get(), QPoint()), full->size());
    EXPECT_TRUE(window_->rect().contains(bounds));
    // Use the actual widget hit target, not the panel setter. / 点击实际控件切换。
    full->click();
    EXPECT_FALSE(full->isChecked());
    full->click();
    EXPECT_TRUE(full->isChecked());
  }

}

TEST_F(MainWindowModes, RobotModelLoadsConsoleUrdfVisualOriginRotationAndSize) {
  auto* preview = MainWindowTestAccess::preview(*window_);
  auto* model = RvizViewPanelTestAccess::model(*preview);
  EXPECT_EQ(QStringLiteral("base_link"), RvizViewPanelTestAccess::fixedFrame(*preview));
  ASSERT_EQ(QStringLiteral("rviz/RobotModel"), model->getClassId());
  EXPECT_TRUE(model->isEnabled());
  EXPECT_EQ(QStringLiteral("/robot_description_console"),
      model->subProp("Robot Description")->getValue().toString());
  EXPECT_TRUE(model->subProp("Visual Enabled")->getValue().toBool());
  EXPECT_FALSE(model->subProp("Collision Enabled")->getValue().toBool());
  EXPECT_DOUBLE_EQ(1.0, model->subProp("Alpha")->getValue().toDouble());
  ASSERT_TRUE(waitUntil([&] {
    return RvizViewPanelTestAccess::visibleEntities(model->getSceneNode()).size() == 1U;
  }));
  auto* entity = RvizViewPanelTestAccess::visibleEntities(model->getSceneNode()).front();
  auto* visual = entity->getParentSceneNode();
  const auto position = visual->_getDerivedPosition();
  EXPECT_NEAR(0.45, position.x, 1e-5);
  EXPECT_NEAR(-0.25, position.y, 1e-5);
  EXPECT_NEAR(0.6, position.z, 1e-5);
  const Ogre::Quaternion expectedRotation =
      Ogre::Quaternion(Ogre::Radian(0.4), Ogre::Vector3::UNIT_Z) *
      Ogre::Quaternion(Ogre::Radian(-0.3), Ogre::Vector3::UNIT_Y) *
      Ogre::Quaternion(Ogre::Radian(0.2), Ogre::Vector3::UNIT_X);
  EXPECT_NEAR(1.0, std::abs(expectedRotation.Dot(visual->_getDerivedOrientation())), 1e-5);
  // 标准单位 box 的实际缩放就是 URDF 尺寸；OGRE 包围盒另有默认边距。
  // A unit box's actual scale is its URDF size; OGRE bounding boxes add padding.
  const auto dimensions = visual->_getDerivedScale();
  EXPECT_NEAR(1.65, dimensions.x, 1e-5);
  EXPECT_NEAR(0.87, dimensions.y, 1e-5);
  EXPECT_NEAR(0.9, dimensions.z, 1e-5);
  EXPECT_EQ(12U, RvizViewPanelTestAccess::modelTriangles({entity}));
}

TEST_F(MainWindowModes, TrainingIsHiddenAndSlotDeniedWithoutAdministrator) {
  EXPECT_TRUE(MainWindowTestAccess::trainingButton(*window_)->isHidden());
  MainWindowTestAccess::enterTraining(*window_);
  EXPECT_TRUE(MainWindowTestAccess::following(*window_));
  EXPECT_FALSE(MainWindowTestAccess::trainingButton(*window_)->isChecked());
  ASSERT_TRUE(MainWindowTestAccess::setAdministrator(*window_, true));
  EXPECT_FALSE(MainWindowTestAccess::trainingButton(*window_)->isHidden());
  MainWindowTestAccess::enterTraining(*window_);
  EXPECT_TRUE(MainWindowTestAccess::training(*window_));
}

TEST_F(MainWindowModes, NonIdleBlocksEntryAndFreshIdleReenablesEntry) {
  ASSERT_TRUE(vehicleStatus(1, QStringLiteral("空闲")));
  EXPECT_TRUE(MainWindowTestAccess::editButton(*window_)->isEnabled());
  ASSERT_TRUE(vehicleStatus(2, QStringLiteral("任务运行")));
  EXPECT_FALSE(MainWindowTestAccess::editButton(*window_)->isEnabled());
  MainWindowTestAccess::enterEdit(*window_);
  EXPECT_TRUE(MainWindowTestAccess::following(*window_));
  ASSERT_TRUE(vehicleStatus(1, QStringLiteral("空闲")));
  EXPECT_TRUE(MainWindowTestAccess::editButton(*window_)->isEnabled());
  MainWindowTestAccess::enterEdit(*window_);
  EXPECT_TRUE(MainWindowTestAccess::editing(*window_));
}

TEST_F(MainWindowModes, ActiveTaskPreservesDraftAndRejectsDirectActions) {
  seedEdit();
  const QString description = MainWindowTestAccess::description(*window_);
  const double reference = MainWindowTestAccess::reference(*window_)->value();
  ASSERT_TRUE(vehicleStatus(2, QStringLiteral("任务等待")));
  expectLocked();
  MainWindowTestAccess::invokeRestrictedActions(*window_);
  EXPECT_EQ(0U, MainWindowTestAccess::pendingWrites(*window_));
  EXPECT_TRUE(MainWindowTestAccess::dirty(*window_));
  EXPECT_EQ(42U, MainWindowTestAccess::baseline(*window_));
  EXPECT_EQ(description, MainWindowTestAccess::description(*window_));
  EXPECT_DOUBLE_EQ(reference, MainWindowTestAccess::reference(*window_)->value());
  ASSERT_TRUE(vehicleStatus(1, QStringLiteral("空闲")));
  EXPECT_FALSE(MainWindowTestAccess::reference(*window_)->isReadOnly());
  EXPECT_FALSE(MainWindowTestAccess::notes(*window_)->isReadOnly());
  EXPECT_TRUE(MainWindowTestAccess::saveButton(*window_)->isEnabled());
  EXPECT_EQ(description, MainWindowTestAccess::description(*window_));
  EXPECT_EQ(42U, MainWindowTestAccess::baseline(*window_));
}

TEST_F(MainWindowModes, DirectionChangesAndLateApplyCallbacksCannotUnlockDraft) {
  seedEdit();
  ASSERT_TRUE(vehicleStatus(13, QStringLiteral("任务等待确认")));
  for (int direction = 0; direction != 4; ++direction) {
    MainWindowTestAccess::changeDirection(*window_, direction);
    expectLocked();
  }
  MainWindowTestAccess::failApply(*window_);
  expectLocked();
  MainWindowTestAccess::timeoutApply(*window_, false);
  expectLocked();
  MainWindowTestAccess::timeoutApply(*window_, true);
  expectLocked();
}

TEST_F(MainWindowModes, ShortcutCannotBypassTaskLock) {
  seedEdit();
  ASSERT_TRUE(vehicleStatus(2, QStringLiteral("任务运行")));
  bool found = false;
  for (auto* shortcut : window_->findChildren<QShortcut*>()) {
    if (shortcut->key() == QKeySequence(QStringLiteral("Ctrl+Shift+S"))) {
      found = true;
      EXPECT_TRUE(QMetaObject::invokeMethod(shortcut, "activated", Qt::DirectConnection));
    }
  }
  EXPECT_TRUE(found);
  EXPECT_EQ(0U, MainWindowTestAccess::pendingWrites(*window_));
  expectLocked();
}

TEST_F(MainWindowModes, PendingSaveKeepsEditorLockedAndRejectsOtherActions) {
  seedEdit();
  MainWindowTestAccess::setPendingSave(*window_, 12);
  EXPECT_TRUE(MainWindowTestAccess::reference(*window_)->isReadOnly());
  EXPECT_TRUE(MainWindowTestAccess::notes(*window_)->isReadOnly());
  MainWindowTestAccess::invokeRestrictedActions(*window_);
  EXPECT_EQ(12U, MainWindowTestAccess::pendingWrites(*window_));
  EXPECT_TRUE(MainWindowTestAccess::dirty(*window_));
  EXPECT_EQ(42U, MainWindowTestAccess::baseline(*window_));
  MainWindowTestAccess::setPendingSave(*window_, 0);
  EXPECT_FALSE(MainWindowTestAccess::reference(*window_)->isReadOnly());
}

TEST_F(MainWindowModes, TaskEndingDoesNotRebaseOrClearRevisionConflict) {
  seedEdit();
  ASSERT_TRUE(vehicleStatus(2, QStringLiteral("任务运行")));
  MainWindowTestAccess::conflictApply(*window_);
  ASSERT_TRUE(vehicleStatus(1, QStringLiteral("空闲")));
  EXPECT_TRUE(MainWindowTestAccess::stale(*window_));
  EXPECT_EQ(42U, MainWindowTestAccess::baseline(*window_));
  EXPECT_TRUE(MainWindowTestAccess::dirty(*window_));
  forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot filter;
  forklift_perception_business::Forklift3DProtectionConfigSnapshot protection;
  forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot evaluator;
  MainWindowTestAccess::runtimeSnapshots(*window_, &filter, &protection, &evaluator);
  auto filterPublisher = node_.advertise<decltype(filter)>("/forklift_perception/applied_config/filter", 1);
  auto protectionPublisher = node_.advertise<decltype(protection)>("/forklift_perception/applied_config/protection", 1);
  auto evaluatorPublisher = node_.advertise<decltype(evaluator)>("/forklift_perception/applied_config/trajectory_evaluator", 1);
  ASSERT_TRUE(waitUntil([&] {
    return filterPublisher.getNumSubscribers() && protectionPublisher.getNumSubscribers() &&
        evaluatorPublisher.getNumSubscribers();
  }));
  filterPublisher.publish(filter);
  protectionPublisher.publish(protection);
  evaluatorPublisher.publish(evaluator);
  ASSERT_TRUE(waitUntil([&] {
    QString error;
    return MainWindowTestAccess::adapter(*window_)->currentConfig(&filter, &protection, &evaluator, &error);
  }));
  MainWindowTestAccess::apply(*window_);
  EXPECT_EQ(0U, MainWindowTestAccess::pendingWrites(*window_));
  EXPECT_TRUE(resultMessages_.join('\n').contains(QStringLiteral("与当前运行 rev 89 不一致")))
      << resultMessages_.join('\n').toStdString();
}

TEST_F(MainWindowModes, TaskStartingAndEndingInsideConfirmationCannotSendDelete) {
  seedEdit();
  bool sawDialog = false;
  bool receivedActive = false;
  bool receivedTerminal = false;
  QTimer::singleShot(20, [&] {
    auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
    if (!box) return;
    sawDialog = true;
    receivedActive = vehicleStatus(2, QStringLiteral("任务运行"));
    receivedTerminal = vehicleStatus(1, QStringLiteral("空闲"));
    if (box->button(QMessageBox::Yes)) box->button(QMessageBox::Yes)->click();
    else box->reject();
  });
  MainWindowTestAccess::removeSuite(*window_);
  EXPECT_TRUE(sawDialog);
  EXPECT_TRUE(receivedActive);
  EXPECT_TRUE(receivedTerminal);
  EXPECT_EQ(0U, MainWindowTestAccess::pendingWrites(*window_));
  EXPECT_TRUE(MainWindowTestAccess::dirty(*window_));
  EXPECT_TRUE(QFileInfo::exists(QDir(root_).filePath(QStringLiteral("profiles/eight_v2"))));
}

TEST_F(MainWindowModes, IdleTimeoutAndRecoveryInsideConfirmationCannotSendDelete) {
  seedEdit();
  bool sawDialog = false;
  bool timedOut = false;
  bool recovered = false;
  QTimer::singleShot(20, [&] {
    auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
    if (!box) return;
    sawDialog = true;
    heartbeat_.stop();
    timedOut = waitUntil([&] {
      return !MainWindowTestAccess::adapter(*window_)->runtimeEditsAllowed() &&
          MainWindowTestAccess::taskSummary(*window_).contains(QStringLiteral("超时"));
    }, 3500);
    recovered = vehicleStatus(1, QStringLiteral("空闲"));
    if (box->button(QMessageBox::Yes)) box->button(QMessageBox::Yes)->click();
    else box->reject();
  });
  MainWindowTestAccess::removeSuite(*window_);
  EXPECT_TRUE(sawDialog);
  EXPECT_TRUE(timedOut);
  EXPECT_TRUE(recovered);
  EXPECT_EQ(0U, MainWindowTestAccess::pendingWrites(*window_));
  EXPECT_TRUE(MainWindowTestAccess::dirty(*window_));
  EXPECT_TRUE(QFileInfo::exists(QDir(root_).filePath(QStringLiteral("profiles/eight_v2"))));
}

TEST_F(MainWindowModes, MissingAndUnknownVehicleStatesBlockEntryUntilExplicitIdle) {
  EXPECT_FALSE(MainWindowTestAccess::adapter(*window_)->runtimeEditsAllowed());
  EXPECT_FALSE(MainWindowTestAccess::editButton(*window_)->isEnabled());
  EXPECT_TRUE(MainWindowTestAccess::taskSummary(*window_).contains(QStringLiteral("未收到车辆状态")));
  MainWindowTestAccess::enterEdit(*window_);
  EXPECT_TRUE(MainWindowTestAccess::following(*window_));
  ASSERT_TRUE(vehicleStatus(-1, QStringLiteral("空闲")));
  EXPECT_FALSE(MainWindowTestAccess::editButton(*window_)->isEnabled());
  ASSERT_TRUE(vehicleStatus(0, QStringLiteral("空闲")));
  EXPECT_FALSE(MainWindowTestAccess::editButton(*window_)->isEnabled());
  ASSERT_TRUE(vehicleStatus(1, QStringLiteral("与数值相反的任务描述")));
  EXPECT_TRUE(MainWindowTestAccess::editButton(*window_)->isEnabled());
}

TEST_F(MainWindowModes, IdleTimeoutLocksDraftAndFreshIdleRestoresWithoutDiscard) {
  seedEdit();
  const QString description = MainWindowTestAccess::description(*window_);
  const auto token = MainWindowTestAccess::adapter(*window_)->runtimeEditToken();
  heartbeat_.stop();
  ASSERT_TRUE(waitUntil([&] {
    return !MainWindowTestAccess::adapter(*window_)->runtimeEditsAllowed() &&
        MainWindowTestAccess::taskSummary(*window_).contains(QStringLiteral("超时"));
  }, 3500));
  expectLocked();
  EXPECT_FALSE(MainWindowTestAccess::editButton(*window_)->isEnabled());
  EXPECT_EQ(description, MainWindowTestAccess::description(*window_));
  EXPECT_TRUE(MainWindowTestAccess::dirty(*window_));
  ASSERT_TRUE(vehicleStatus(1, QStringLiteral("空闲")));
  EXPECT_FALSE(MainWindowTestAccess::reference(*window_)->isReadOnly());
  EXPECT_TRUE(MainWindowTestAccess::saveButton(*window_)->isEnabled());
  EXPECT_FALSE(MainWindowTestAccess::adapter(*window_)->runtimeEditTokenValid(token));
  EXPECT_EQ(description, MainWindowTestAccess::description(*window_));
  EXPECT_EQ(42U, MainWindowTestAccess::baseline(*window_));
}

TEST_F(MainWindowModes, OfflineTrainingRemainsEditableDuringTask) {
  ASSERT_TRUE(vehicleStatus(2, QStringLiteral("任务运行")));
  loadTraining();
  EXPECT_FALSE(MainWindowTestAccess::reference(*window_)->isReadOnly());
  EXPECT_FALSE(MainWindowTestAccess::notes(*window_)->isReadOnly());
  EXPECT_FALSE(MainWindowTestAccess::applyButton(*window_)->isEnabled());
  EXPECT_FALSE(MainWindowTestAccess::createButton(*window_)->isEnabled());
  EXPECT_FALSE(MainWindowTestAccess::deleteButton(*window_)->isEnabled());
}

TEST_F(MainWindowModes, CancelAdministratorLogoutRetainsTrainingAndDraft) {
  loadTraining();
  MainWindowTestAccess::notes(*window_)->setPlainText(QStringLiteral("unsaved training"));
  ModalAnswer answer(QStringLiteral("取消"));
  MainWindowTestAccess::logout(*window_);
  EXPECT_EQ(1, answer.answers());
  EXPECT_EQ(0, answer.unexpected());
  EXPECT_TRUE(MainWindowTestAccess::administrator(*window_));
  EXPECT_TRUE(MainWindowTestAccess::training(*window_));
  EXPECT_TRUE(MainWindowTestAccess::dirty(*window_));
  EXPECT_FALSE(MainWindowTestAccess::trainingButton(*window_)->isHidden());
}

TEST_F(MainWindowModes, DiscardAdministratorLogoutRestoresFollowingAndTransport) {
  loadTraining();
  MainWindowTestAccess::notes(*window_)->setPlainText(QStringLiteral("discard training"));
  ModalAnswer answer(QStringLiteral("放弃修改"));
  MainWindowTestAccess::logout(*window_);
  EXPECT_EQ(1, answer.answers());
  EXPECT_EQ(0, answer.unexpected());
  EXPECT_FALSE(MainWindowTestAccess::administrator(*window_)) << resultMessages_.join('\n').toStdString();
  EXPECT_TRUE(MainWindowTestAccess::following(*window_));
  EXPECT_TRUE(MainWindowTestAccess::trainingButton(*window_)->isHidden());
  ASSERT_TRUE(waitUntil([&] { return publisher_.getNumSubscribers() != 0; }));
  EXPECT_FALSE(MainWindowTestAccess::editButton(*window_)->isEnabled());
  ASSERT_TRUE(vehicleStatus(2, QStringLiteral("任务运行")));
  EXPECT_FALSE(MainWindowTestAccess::editButton(*window_)->isEnabled());
}

TEST_F(MainWindowModes, SaveAdministratorLogoutPersistsOnlyTemporaryLocalSuite) {
  loadTraining();
  MainWindowTestAccess::notes(*window_)->setPlainText(QStringLiteral("saved on administrator logout"));
  ModalAnswer answer(QStringLiteral("保存参数套件"));
  MainWindowTestAccess::logout(*window_);
  EXPECT_GE(answer.answers(), 1);
  EXPECT_EQ(0, answer.unexpected());
  EXPECT_FALSE(MainWindowTestAccess::administrator(*window_)) << resultMessages_.join('\n').toStdString();
  EXPECT_TRUE(MainWindowTestAccess::following(*window_));
  const auto metadata = YAML::LoadFile(QDir(root_)
      .filePath(QStringLiteral("profiles/eight_v2/profile.yaml")).toStdString());
  EXPECT_EQ("saved on administrator logout", metadata["description"].as<std::string>());
}

TEST_F(MainWindowModes, SaveFailureRetainsAdministratorTrainingAndDraft) {
  loadTraining();
  MainWindowTestAccess::notes(*window_)->setPlainText(QStringLiteral("draft after external edit"));
  QFile file(QDir(root_).filePath(QStringLiteral("profiles/eight_v2/profile.yaml")));
  ASSERT_TRUE(file.open(QIODevice::Append));
  file.write("\n# external edit\n");
  file.close();
  ModalAnswer answer(QStringLiteral("保存参数套件"));
  MainWindowTestAccess::logout(*window_);
  EXPECT_GE(answer.answers(), 1);
  EXPECT_EQ(0, answer.unexpected());
  EXPECT_TRUE(MainWindowTestAccess::administrator(*window_));
  EXPECT_TRUE(MainWindowTestAccess::training(*window_));
  EXPECT_TRUE(MainWindowTestAccess::dirty(*window_));
  EXPECT_EQ(QStringLiteral("draft after external edit"), MainWindowTestAccess::notes(*window_)->toPlainText());
  EXPECT_TRUE(resultMessages_.join('\n').contains(QStringLiteral("外部修改")))
      << resultMessages_.join('\n').toStdString();
}

// 绑定临时环回端口，不连接开发机真实 ROS master。 / Reserve a loopback port; never connect tests to the real ROS master.
int reserveMasterPort() {
  const int socketFd = socket(AF_INET, SOCK_STREAM, 0);
  if (socketFd < 0) return -1;
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  address.sin_port = 0;
  socklen_t size = sizeof(address);
  const bool ok = bind(socketFd, reinterpret_cast<sockaddr*>(&address), size) == 0 &&
      getsockname(socketFd, reinterpret_cast<sockaddr*>(&address), &size) == 0;
  close(socketFd);
  return ok ? ntohs(address.sin_port) : -1;
}

}  // namespace
}  // namespace forklift_perception_console

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  QApplication application(argc, argv);
  QTemporaryDir rosHome;
  const int port = forklift_perception_console::reserveMasterPort();
  if (!rosHome.isValid() || port <= 0 || port == 11311) return 2;
  qputenv("ROS_MASTER_URI", QStringLiteral("http://127.0.0.1:%1").arg(port).toUtf8());
  qputenv("ROS_IP", "127.0.0.1");
  qunsetenv("ROS_HOSTNAME");
  qputenv("ROS_HOME", rosHome.path().toUtf8());
  qputenv("ROS_LOG_DIR", QDir(rosHome.path()).filePath(QStringLiteral("log")).toUtf8());
  QProcess master;
  master.setProcessChannelMode(QProcess::MergedChannels);
  master.start(QStringLiteral("roscore"), {QStringLiteral("-p"), QString::number(port)});
  if (!master.waitForStarted(5000)) return 2;
  ros::init(argc, argv, "console_modes_test", ros::init_options::AnonymousName);
  if (!forklift_perception_console::waitUntil([] { return ros::master::check(); }, 12000)) {
    master.kill(); master.waitForFinished(5000);
    return 2;
  }
  const int result = RUN_ALL_TESTS();
  ros::shutdown();
  // SIGINT 使 roscore 回收其 roslaunch/rosout 子进程。 / SIGINT lets roscore clean up its children.
  kill(static_cast<pid_t>(master.processId()), SIGINT);
  if (!master.waitForFinished(5000)) { master.kill(); master.waitForFinished(3000); }
  return result;
}

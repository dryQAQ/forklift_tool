#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QProcess>
#include <ros/master.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>

#include "forklift_perception_console/ros_topic_adapter.h"

using forklift_perception_console::RosTopicAdapter;

namespace {
// 独立 ROS master 避免影响真实车辆；无外部服务依赖。 / Isolated master never touches a running vehicle.
int unusedPort() {
  const int fd = socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0) return 0;
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  address.sin_port = 0;
  socklen_t length = sizeof(address);
  const bool ok = bind(fd, reinterpret_cast<sockaddr*>(&address), length) == 0 &&
                  getsockname(fd, reinterpret_cast<sockaddr*>(&address), &length) == 0;
  close(fd);
  return ok ? ntohs(address.sin_port) : 0;
}

bool portReady(int port) {
  const int fd = socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0) return false;
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  address.sin_port = htons(port);
  const bool ready = connect(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0;
  close(fd);
  return ready;
}

template <typename Predicate>
bool waitUntil(Predicate predicate, int milliseconds = 3000) {
  const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);
  while (std::chrono::steady_clock::now() < end) {
    if (predicate()) return true;
    QCoreApplication::processEvents();
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  return predicate();
}

class TaskTransport : public ::testing::Test {
 protected:
  static void SetUpTestCase() {
    static int argc = 1;
    static char name[] = "task_transport_test";
    static char* argv[] = {name, nullptr};
    application_ = std::make_shared<QCoreApplication>(argc, argv);
    const int port = unusedPort();
    ASSERT_GT(port, 0);
    qputenv("ROS_MASTER_URI", QString("http://127.0.0.1:%1").arg(port).toUtf8());
    qputenv("ROS_HOSTNAME", "127.0.0.1");
    master_ = std::make_shared<QProcess>();
    master_->start("/opt/ros/noetic/bin/roscore", {"-p", QString::number(port)});
    ASSERT_TRUE(master_->waitForStarted(3000));
    ASSERT_TRUE(waitUntil([port] { return portReady(port); }, 10000))
        << master_->readAllStandardError().toStdString();
    ros::init(argc, argv, "task_transport_test", ros::init_options::NoSigintHandler);
    ASSERT_TRUE(waitUntil([] { return ros::master::check(); }, 10000))
        << master_->readAllStandardError().toStdString();
    keep_alive_ = std::make_shared<ros::NodeHandle>();
  }

  static void TearDownTestCase() {
    keep_alive_.reset();
    ros::shutdown();
    if (master_) {
      master_->terminate();
      if (!master_->waitForFinished(3000)) {
        master_->kill();
        master_->waitForFinished(3000);
      }
    }
    master_.reset();
    application_.reset();
  }

  void SetUp() override {
    ros::NodeHandle private_nh("~");
    private_nh.setParam("vehicle_status_topic", "/console_task_test/state");
    private_nh.setParam("vehicle_status_timeout_ms", 2000);
    spinner_ = std::make_shared<ros::AsyncSpinner>(2);
    spinner_->start();
  }

  void TearDown() override { spinner_->stop(); }

 private:
  static std::shared_ptr<QCoreApplication> application_;
  static std::shared_ptr<QProcess> master_;
  static std::shared_ptr<ros::NodeHandle> keep_alive_;
  std::shared_ptr<ros::AsyncSpinner> spinner_;
};

std::shared_ptr<QCoreApplication> TaskTransport::application_;
std::shared_ptr<QProcess> TaskTransport::master_;
std::shared_ptr<ros::NodeHandle> TaskTransport::keep_alive_;

struct FakeBusiness {
  std::atomic<int> writes{0};
  std::atomic<bool> entered{false};
  std::atomic<bool> release{false};
  bool list(forklift_perception_business::ListPerceptionProfiles::Request&,
            forklift_perception_business::ListPerceptionProfiles::Response&) {
    entered.store(true);
    // 测试失败时仍自动退出服务，避免清理死锁。 / Bound blocking even when an assertion fails.
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(8);
    while (!release.load() && std::chrono::steady_clock::now() < end) {
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return true;
  }
  bool templates(forklift_perception_business::ListPerceptionTemplates::Request&,
                 forklift_perception_business::ListPerceptionTemplates::Response&) { return true; }
  bool apply(forklift_perception_business::ApplyPerceptionConfig::Request&,
             forklift_perception_business::ApplyPerceptionConfig::Response& response) {
    ++writes; response.accepted = true; return true;
  }
  bool create(forklift_perception_business::CreatePerceptionProfile::Request&,
              forklift_perception_business::CreatePerceptionProfile::Response& response) {
    ++writes; response.accepted = true; return true;
  }
  bool save(forklift_perception_business::SavePerceptionSuite::Request&,
            forklift_perception_business::SavePerceptionSuite::Response& response) {
    ++writes; response.accepted = true; return true;
  }
  bool remove(forklift_perception_business::DeletePerceptionProfile::Request&,
              forklift_perception_business::DeletePerceptionProfile::Response& response) {
    ++writes; response.accepted = true; return true;
  }
};

struct ConditionBusiness {
  forklift_perception_business::PerceptionSuiteMetadata saved;
  int baseReads{0};
  bool profile(forklift_perception_business::GetPerceptionProfile::Request& request,
               forklift_perception_business::GetPerceptionProfile::Response& response) {
    response.found = true;
    response.filter.identity.profile_id = request.profile_id;
    response.filter.identity.profile_version = request.version;
    response.metadata.suite_kind = "rotation";
    response.metadata.condition_enabled = true;
    response.metadata.affected_directions = {"rear", "left"};
    response.metadata.pickup_distance_threshold_m = 0.42;
    return true;
  }
  bool base(forklift_perception_business::GetBaseConfig::Request&,
            forklift_perception_business::GetBaseConfig::Response& response) {
    ++baseReads; response.found = true;
    response.filter.identity.profile_id = "unsaved_base";
    response.filter.identity.profile_version = 2;
    response.protection.body_3d.clear_ms = 789;
    return true;
  }
  bool save(forklift_perception_business::SavePerceptionSuite::Request& request,
            forklift_perception_business::SavePerceptionSuite::Response& response) {
    saved = request.metadata; response.accepted = true; return true;
  }
};

TEST_F(TaskTransport, ConditionMetadataAndUncomposedBaseUseNewServices) {
  ros::NodeHandle nh;
  ConditionBusiness business;
  const auto get = nh.advertiseService("/forklift_perception/get_profile", &ConditionBusiness::profile, &business);
  const auto base = nh.advertiseService("/forklift_perception/get_base_config", &ConditionBusiness::base, &business);
  const auto save = nh.advertiseService("/forklift_perception/save_suite", &ConditionBusiness::save, &business);
  const auto publisher = nh.advertise<autoware_msgs::VehicleStatus>("/console_task_test/state", 1, false);
  RosTopicAdapter adapter; adapter.start();
  ASSERT_TRUE(waitUntil([&] { return publisher.getNumSubscribers() > 0; }));
  autoware_msgs::VehicleStatus state; state.Vehicle.vehicle_state = 1; publisher.publish(state);
  ASSERT_TRUE(waitUntil([&] { return adapter.runtimeEditsAllowed(); }));
  RosTopicAdapter::SuiteRef suite; suite.id = "special_rotation"; suite.version = 2;
  forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot filter;
  forklift_perception_business::Forklift3DProtectionConfigSnapshot protection;
  forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot evaluator;
  forklift_perception_business::PerceptionSuiteMetadata metadata;
  QString error;
  ASSERT_TRUE(adapter.loadSuite(suite, &filter, &protection, &evaluator, &error, &metadata));
  EXPECT_EQ("rotation", metadata.suite_kind); EXPECT_TRUE(metadata.condition_enabled);
  EXPECT_EQ((std::vector<std::string>{"rear", "left"}), metadata.affected_directions);
  suite.metadata = metadata;
  ASSERT_TRUE(adapter.saveSuite(suite, filter, protection, evaluator, &error));
  EXPECT_EQ(metadata, business.saved);
  suite.id = "unsaved_base"; suite.useBaseConfig = true;
  ASSERT_TRUE(adapter.loadSuite(suite, &filter, &protection, &evaluator, &error, &metadata));
  EXPECT_EQ(1, business.baseReads);
  EXPECT_EQ(789U, protection.body_3d.clear_ms);
  EXPECT_EQ("base", metadata.suite_kind);
  suite.id = "stale_selection";
  EXPECT_FALSE(adapter.loadSuite(suite, &filter, &protection, &evaluator, &error, &metadata));
  EXPECT_TRUE(error.contains(QStringLiteral("已切换")));
  adapter.stop();
}

TEST_F(TaskTransport, BusinessBlockingDoesNotDelayTaskLockOrQueuedWriteCancellation) {
  ros::NodeHandle nh;
  FakeBusiness business;
  const auto list = nh.advertiseService("/forklift_perception/list_profiles", &FakeBusiness::list, &business);
  const auto templates = nh.advertiseService("/forklift_perception/list_templates", &FakeBusiness::templates, &business);
  const auto apply = nh.advertiseService("/forklift_perception/apply_config", &FakeBusiness::apply, &business);
  const auto create = nh.advertiseService("/forklift_perception/create_profile", &FakeBusiness::create, &business);
  const auto save = nh.advertiseService("/forklift_perception/save_suite", &FakeBusiness::save, &business);
  const auto remove = nh.advertiseService("/forklift_perception/delete_profile", &FakeBusiness::remove, &business);
  const auto publisher = nh.advertise<autoware_msgs::VehicleStatus>("/console_task_test/state", 1, false);
  RosTopicAdapter adapter;
  std::atomic<int> failures{0};
  std::atomic<int> completions{0};
  std::atomic<bool> list_finished{false};
  auto finish = [&](bool success) { ++completions; if (!success) ++failures; };
  QObject::connect(&adapter, &RosTopicAdapter::applyFinished, &adapter,
      [&](qulonglong, bool success, qulonglong, const QString&) { finish(success); }, Qt::DirectConnection);
  QObject::connect(&adapter, &RosTopicAdapter::profileCreateFinished, &adapter,
      [&](qulonglong, bool success, const QString&) { finish(success); }, Qt::DirectConnection);
  QObject::connect(&adapter, &RosTopicAdapter::suiteSaveFinished, &adapter,
      [&](qulonglong, bool success, const QString&) { finish(success); }, Qt::DirectConnection);
  QObject::connect(&adapter, &RosTopicAdapter::profileDeleteFinished, &adapter,
      [&](qulonglong, bool success, uint, const QString&) { finish(success); }, Qt::DirectConnection);
  QObject::connect(&adapter, &RosTopicAdapter::suiteListFinished, &adapter,
      [&](qulonglong, bool, const QString&) { list_finished.store(true); }, Qt::DirectConnection);
  adapter.start();
  ASSERT_TRUE(waitUntil([&] { return publisher.getNumSubscribers() > 0; }));
  EXPECT_FALSE(adapter.runtimeEditsAllowed());
  autoware_msgs::VehicleStatus state;
  state.Vehicle.vehicle_state = 1;
  state.Vehicle.vehicle_descr = "空闲";
  publisher.publish(state);
  ASSERT_TRUE(waitUntil([&] { return adapter.runtimeEditsAllowed(); }));
  const auto token = adapter.runtimeEditToken();
  adapter.requestListSuites(1, true);
  ASSERT_TRUE(waitUntil([&] { return business.entered.load(); }));
  forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot filter;
  forklift_perception_business::Forklift3DProtectionConfigSnapshot protection;
  forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot evaluator;
  RosTopicAdapter::SuiteRef suite;
  suite.id = "test";
  adapter.requestApplyConfig(2, filter, protection, evaluator, 0);
  adapter.requestCreateProfile(3, "test", "Test", filter, protection, evaluator);
  adapter.requestSaveSuite(4, suite, filter, protection, evaluator);
  adapter.requestDeleteProfile(5, suite);
  state.Vehicle.vehicle_state = 2;
  state.Vehicle.vehicle_descr = "任务运行";
  publisher.publish(state);
  EXPECT_TRUE(waitUntil([&] { return !adapter.runtimeEditsAllowed(); }, 1000));
  EXPECT_TRUE(waitUntil([&] { return completions.load() == 4; }, 1000));
  EXPECT_EQ(4, failures.load());
  EXPECT_EQ(0, business.writes.load());
  EXPECT_FALSE(list_finished.load());
  EXPECT_FALSE(adapter.runtimeEditTokenValid(token));
  QString error;
  uint64_t revision = 0;
  EXPECT_FALSE(adapter.applyConfig(filter, protection, evaluator, 0, &revision, &error));
  EXPECT_FALSE(adapter.createProfile("test", "Test", filter, protection, evaluator, &error));
  EXPECT_FALSE(adapter.saveSuite(suite, filter, protection, evaluator, &error));
  state.Vehicle.vehicle_state = 1;
  state.Vehicle.vehicle_descr = "空闲";
  publisher.publish(state);
  ASSERT_TRUE(waitUntil([&] { return adapter.runtimeEditsAllowed(); }));
  EXPECT_FALSE(adapter.runtimeEditTokenValid(token));
  // 弹窗开始前的令牌不能在任务开始并结束后重新生效。 / Dialog tokens cannot revive after a task cycle.
  adapter.requestApplyConfig(6, filter, protection, evaluator, 0, token);
  adapter.requestCreateProfile(7, "test", "Test", filter, protection, evaluator, token);
  adapter.requestSaveSuite(8, suite, filter, protection, evaluator, token);
  adapter.requestDeleteProfile(9, suite, token);
  EXPECT_EQ(8, completions.load());
  EXPECT_EQ(8, failures.load());
  EXPECT_EQ(0, business.writes.load());
  business.release.store(true);
  EXPECT_TRUE(waitUntil([&] { return list_finished.load(); }));
  EXPECT_EQ(0, business.writes.load());
  adapter.stop();
  EXPECT_FALSE(adapter.runtimeEditsAllowed());
  EXPECT_TRUE(adapter.taskStateSummary().contains(QStringLiteral("车辆状态通信已停止")));
  adapter.requestApplyConfig(10, filter, protection, evaluator, 0);
  EXPECT_EQ(9, failures.load());
  EXPECT_EQ(0, business.writes.load());
  adapter.start();
  EXPECT_FALSE(adapter.runtimeEditsAllowed());
  ASSERT_TRUE(waitUntil([&] { return publisher.getNumSubscribers() > 0; }));
  publisher.publish(state);
  ASSERT_TRUE(waitUntil([&] { return adapter.runtimeEditsAllowed(); }));
  EXPECT_FALSE(adapter.runtimeEditTokenValid(token));
  adapter.stop();
}

TEST_F(TaskTransport, IdleTimeoutUsesReceiptClockAndLocksUntilFreshIdle) {
  ros::NodeHandle private_nh("~");
  private_nh.setParam("vehicle_status_timeout_ms", 120);
  ros::NodeHandle nh;
  const auto publisher = nh.advertise<autoware_msgs::VehicleStatus>("/console_task_test/state", 1, true);
  RosTopicAdapter adapter;
  std::atomic<bool> timed_out{false};
  QObject::connect(&adapter, &RosTopicAdapter::taskStateChanged, &adapter,
      [&](const QString&, const QString&, bool active, const QString& summary) {
        if (active && summary.contains(QStringLiteral("车辆状态超时"))) timed_out.store(true);
      }, Qt::DirectConnection);
  adapter.start();
  ASSERT_TRUE(waitUntil([&] { return publisher.getNumSubscribers() > 0; }));
  autoware_msgs::VehicleStatus state;
  state.Vehicle.vehicle_state = 1;
  state.Vehicle.vehicle_descr = "空闲";
  // 消息时间戳无效仍按实际接收时刻判定新鲜度。 / Receipt age ignores an invalid ROS timestamp.
  state.header.stamp = ros::Time(0);
  publisher.publish(state);
  ASSERT_TRUE(waitUntil([&] { return adapter.runtimeEditsAllowed(); }));
  const auto token = adapter.runtimeEditToken();
  EXPECT_TRUE(waitUntil([&] { return timed_out.load(); }));
  EXPECT_FALSE(adapter.runtimeEditsAllowed());
  EXPECT_EQ(QStringLiteral("车辆状态超时，禁止编辑运行配置"), adapter.taskStateSummary());
  publisher.publish(state);
  ASSERT_TRUE(waitUntil([&] { return adapter.runtimeEditsAllowed(); }));
  EXPECT_FALSE(adapter.runtimeEditTokenValid(token));
  adapter.stop();
}

TEST_F(TaskTransport, OnlyNumericIdlePermitsEditingRegardlessOfTaskOrDescription) {
  ros::NodeHandle nh;
  const auto publisher = nh.advertise<autoware_msgs::VehicleStatus>("/console_task_test/state", 1, true);
  RosTopicAdapter adapter;
  adapter.start();
  ASSERT_TRUE(waitUntil([&] { return publisher.getNumSubscribers() > 0; }));
  EXPECT_FALSE(adapter.runtimeEditsAllowed());
  autoware_msgs::VehicleStatus state;
  for (const int value : {0, -1, 13, 1, 2, 1}) {
    state.Vehicle.vehicle_state = value;
    state.Vehicle.vehicle_descr = value == 1 ? "任务运行" : "空闲";
    state.Task.task_id = value == 1 ? "retained-task-id" : "";
    state.Task.task_state = value == 1 ? 2 : 0;
    publisher.publish(state);
    ASSERT_TRUE(waitUntil([&] {
      return adapter.taskStateSummary().contains(QStringLiteral("状态 %1").arg(value)) &&
          adapter.runtimeEditsAllowed() == (value == 1);
    }));
  }
  adapter.stop();
}

TEST_F(TaskTransport, IdleTimeoutCancelsQueuedWritesDuringBlockedBusinessService) {
  ros::NodeHandle private_nh("~");
  private_nh.setParam("vehicle_status_timeout_ms", 150);
  ros::NodeHandle nh;
  FakeBusiness business;
  const auto list = nh.advertiseService("/forklift_perception/list_profiles", &FakeBusiness::list, &business);
  const auto publisher = nh.advertise<autoware_msgs::VehicleStatus>("/console_task_test/state", 1, true);
  RosTopicAdapter adapter;
  std::atomic<bool> cancelled{false};
  QObject::connect(&adapter, &RosTopicAdapter::profileCreateFinished, &adapter,
      [&](qulonglong, bool success, const QString&) { cancelled.store(!success); }, Qt::DirectConnection);
  adapter.start();
  ASSERT_TRUE(waitUntil([&] { return publisher.getNumSubscribers() > 0; }));
  autoware_msgs::VehicleStatus state;
  state.Vehicle.vehicle_state = 1;
  publisher.publish(state);
  ASSERT_TRUE(waitUntil([&] { return adapter.runtimeEditsAllowed(); }));
  const auto token = adapter.runtimeEditToken();
  adapter.requestListSuites(1, false);
  ASSERT_TRUE(waitUntil([&] { return business.entered.load(); }));
  forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot filter;
  forklift_perception_business::Forklift3DProtectionConfigSnapshot protection;
  forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot evaluator;
  adapter.requestCreateProfile(2, "test", "Test", filter, protection, evaluator, token);
  ASSERT_TRUE(waitUntil([&] { return cancelled.load(); }, 1000));
  EXPECT_FALSE(adapter.runtimeEditsAllowed());
  EXPECT_EQ(0, business.writes.load());
  publisher.publish(state);
  ASSERT_TRUE(waitUntil([&] { return adapter.runtimeEditsAllowed(); }));
  EXPECT_FALSE(adapter.runtimeEditTokenValid(token));
  business.release.store(true);
  adapter.stop();
}
}  // namespace

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}

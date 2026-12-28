#include <gtest/gtest.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <yaml-cpp/yaml.h>

#include "forklift_perception_console/local_suite_store.h"

namespace {
bool copyTree(const QString& source, const QString& target) {
  QDir sourceDir(source);
  if (!QDir().mkpath(target)) return false;
  for (const QFileInfo& entry : sourceDir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot)) {
    if (!QFile::copy(entry.filePath(), QDir(target).filePath(entry.fileName()))) return false;
  }
  for (const QFileInfo& entry : sourceDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
    if (!copyTree(entry.filePath(), QDir(target).filePath(entry.fileName()))) return false;
  }
  return true;
}
QByteArray bytes(const QString& path) { QFile file(path); file.open(QIODevice::ReadOnly); return file.readAll(); }
}

TEST(LocalSuiteStore, ListsLoadsAndAtomicallySavesOnlySelectedSuite) {
  const QString source = QDir(QFileInfo(QString::fromUtf8(__FILE__)).absolutePath())
      .filePath("../config/perception");
  QTemporaryDir temporary;
  ASSERT_TRUE(temporary.isValid());
  const QString root = QDir(temporary.path()).filePath("perception");
  ASSERT_TRUE(copyTree(source, root));
  const QByteArray runtimeBefore = bytes(QDir(root).filePath("runtime.yaml"));
  const QByteArray indexBefore = bytes(QDir(root).filePath("profile_index.yaml"));
  const QByteArray calibrationBefore = bytes(QDir(root).filePath("calibration/sensors.yaml"));
  const QString protectionPath = QDir(root).filePath(
      "profiles/default_v2/forklift_3d_protection.yaml");
  YAML::Node protectionNode = YAML::LoadFile(protectionPath.toStdString());
  protectionNode["body_3d"]["directions"]["front"]["groups"]
      ["source_left"]["decel_box"]["unknown_training_field"] = "preserve-me";
  YAML::Emitter protectionEmitter;
  protectionEmitter << protectionNode;
  QFile protectionFile(protectionPath);
  ASSERT_TRUE(protectionFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
  ASSERT_EQ(protectionFile.write(protectionEmitter.c_str()),
            static_cast<qint64>(QByteArray(protectionEmitter.c_str()).size()));
  protectionFile.close();

  forklift_perception_console::LocalSuiteStore store(root);
  QString error;
  const auto suites = store.list(&error);
  ASSERT_TRUE(error.isEmpty()) << error.toStdString();
  ASSERT_EQ(15, suites.size());
  forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot filter;
  forklift_perception_business::Forklift3DProtectionConfigSnapshot protection;
  forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot evaluator;
  forklift_perception_console::Profile profile;
  ASSERT_TRUE(store.load(suites.front(), &filter, &protection, &evaluator, &profile, &error))
      << error.toStdString();
  profile.description = QStringLiteral("training test");
  ASSERT_TRUE(store.save(suites.front(), profile, filter, protection, evaluator, &error))
      << error.toStdString();
  const YAML::Node savedProtection = YAML::LoadFile(protectionPath.toStdString());
  EXPECT_EQ("preserve-me", savedProtection["body_3d"]["directions"]["front"]
      ["groups"]["source_left"]["decel_box"]["unknown_training_field"].as<std::string>());
  EXPECT_EQ(runtimeBefore, bytes(QDir(root).filePath("runtime.yaml")));
  EXPECT_EQ(indexBefore, bytes(QDir(root).filePath("profile_index.yaml")));
  EXPECT_EQ(calibrationBefore, bytes(QDir(root).filePath("calibration/sensors.yaml")));

  QFile external(QDir(suites.front().path).filePath("profile.yaml"));
  ASSERT_TRUE(external.open(QIODevice::Append));
  external.write("\n# external change\n"); external.close();
  EXPECT_FALSE(store.save(suites.front(), profile, filter, protection, evaluator, &error));
  EXPECT_TRUE(error.contains(QStringLiteral("外部修改")));
}

TEST(LocalSuiteStore, IdentityOnlyGuiLoadKeepsMetadataNameAndCanSaveEverySuite) {
  // 模拟 GUI 只传 ID/版本的入口；名称丢失会阻止后续训练保存。
  // Exercise GUI identity-only requests; an empty name would block training saves.
  const QString source = QDir(QFileInfo(QString::fromUtf8(__FILE__)).absolutePath())
      .filePath("../config/perception");
  QTemporaryDir temporary;
  ASSERT_TRUE(temporary.isValid());
  const QString root = QDir(temporary.path()).filePath("perception");
  ASSERT_TRUE(copyTree(source, root));
  forklift_perception_console::LocalSuiteStore store(root);
  QString error;
  const auto suites = store.list(&error);
  ASSERT_TRUE(error.isEmpty()) << error.toStdString();
  ASSERT_EQ(15, suites.size());
  for (auto suite : suites) {
    SCOPED_TRACE(suite.id.toStdString());
    const QString metadataPath = QDir(suite.path).filePath("profile.yaml");
    YAML::Node original = YAML::LoadFile(metadataPath.toStdString());
    original["unknown_training_metadata"]["keep"] = "unchanged";
    YAML::Emitter emitter;
    emitter << original;
    QFile metadataFile(metadataPath);
    ASSERT_TRUE(metadataFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
    ASSERT_EQ(static_cast<qint64>(QByteArray(emitter.c_str()).size()),
              metadataFile.write(emitter.c_str()));
    metadataFile.close();
    suite.displayName.clear();
    suite.path.clear();
    forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot filter;
    forklift_perception_business::Forklift3DProtectionConfigSnapshot protection;
    forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot evaluator;
    forklift_perception_console::Profile profile;
    ASSERT_TRUE(store.load(suite, &filter, &protection, &evaluator, &profile, &error))
        << error.toStdString();
    EXPECT_EQ(QString::fromStdString(original["display_name"].as<std::string>()), profile.name);
    EXPECT_EQ(suite.id, profile.profileId);
    ASSERT_TRUE(forklift_perception_console::ProfileModel::validate(profile, error))
        << error.toStdString();
    profile.description = QStringLiteral("saved from GUI identity-only request");
    ASSERT_TRUE(store.save(suite, profile, filter, protection, evaluator, &error))
        << error.toStdString();
    const YAML::Node saved = YAML::LoadFile(metadataPath.toStdString());
    EXPECT_EQ(profile.description.toStdString(), saved["description"].as<std::string>());
    // 只更新备注，身份、状态、名称及未知元数据全部保留。
    // Only description changes; preserve identity, status, names and unknown metadata.
    for (const auto& field : original) {
      const std::string key = field.first.as<std::string>();
      if (key != "description") EXPECT_EQ(YAML::Dump(field.second), YAML::Dump(saved[key]));
    }
  }
}

// 离线训练可编辑工况，且不损失新增独立区域组。 / Offline condition saves retain distinct groups and metadata.
TEST(LocalSuiteStore, ConditionMetadataAndIndependentGroupsRoundTrip) {
  const QString source = QDir(QFileInfo(QString::fromUtf8(__FILE__)).absolutePath()).filePath("../config/perception");
  QTemporaryDir temporary; ASSERT_TRUE(temporary.isValid());
  ASSERT_TRUE(copyTree(source, temporary.path()));
  forklift_perception_console::LocalSuiteStore store(temporary.path());
  forklift_perception_console::LocalSuiteStore::Suite suite;
  suite.id = "special_rotation"; suite.version = 2;
  forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot filter;
  forklift_perception_business::Forklift3DProtectionConfigSnapshot protection;
  forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot evaluator;
  forklift_perception_console::Profile profile;
  QString error;
  ASSERT_TRUE(store.load(suite, &filter, &protection, &evaluator, &profile, &error)) << error.toStdString();
  EXPECT_EQ(QStringLiteral("自转补充防护"), profile.name);
  EXPECT_EQ("rotation", profile.suiteMetadata.suite_kind);
  EXPECT_FALSE(profile.suiteMetadata.condition_enabled);
  profile.suiteMetadata.condition_enabled = true;
  profile.suiteMetadata.affected_directions = {"rear", "left"};
  for (auto& direction : profile.directionGroups) if (direction.direction == "rear") {
    direction.enabled = true;
    for (auto& group : direction.groups) if (group.id == "rear_left_fork") group.zone.enabled = true;
  }
  for (auto& direction : protection.directions) if (direction.direction == "rear") {
    direction.enabled = true;
    for (auto& group : direction.groups) if (group.group_id == "rear_left_fork") group.enabled = true;
  }
  profile.suiteMetadata.pickup_distance_threshold_m = 0.4;
  auto extra = protection.directions.front().groups.front();
  extra.group_id = "additional_guard";
  extra.cloud_source = "main";
  extra.stop_boxes.front().center_x += 2.5;
  protection.directions.front().groups.push_back(extra);
  protection.body_3d.directions = protection.directions;
  ASSERT_TRUE(store.save(suite, profile, filter, protection, evaluator, &error)) << error.toStdString();
  forklift_perception_console::Profile restored;
  auto reread = protection;
  ASSERT_TRUE(store.load(suite, &filter, &reread, &evaluator, &restored, &error)) << error.toStdString();
  EXPECT_EQ(profile.suiteMetadata, restored.suiteMetadata);
  bool found = false;
  for (const auto& direction : reread.directions) for (const auto& group : direction.groups) if (group.group_id == "additional_guard") {
    found = true;
    EXPECT_EQ(extra.cloud_source, group.cloud_source);
    EXPECT_EQ(extra.enabled, group.enabled);
    ASSERT_EQ(extra.stop_boxes.size(), group.stop_boxes.size());
    EXPECT_EQ(extra.stop_boxes.front().id, group.stop_boxes.front().id);
    EXPECT_DOUBLE_EQ(extra.stop_boxes.front().center_x, group.stop_boxes.front().center_x);
    EXPECT_DOUBLE_EQ(extra.stop_boxes.front().width, group.stop_boxes.front().width);
  }
  EXPECT_TRUE(found);
  reread.directions.front().groups.front().group_id = "rotation__effective_only";
  reread.body_3d.directions = reread.directions;
  EXPECT_FALSE(store.save(suite, restored, filter, reread, evaluator, &error));
  EXPECT_TRUE(error.contains(QStringLiteral("运行合成")));
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}

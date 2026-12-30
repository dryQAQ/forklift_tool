#include "forklift_nav_deploy/ui/ndt_init_pose_writer.h"

#include "forklift_nav_deploy/ui/yaml_source_editor.h"
#include "forklift_nav_deploy/utils/logger.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QTimer>
#include <cmath>
#include <yaml-cpp/yaml.h>

#include <ros/subscribe_options.h>

namespace forklift_nav {
namespace {

constexpr int kPollIntervalMs = 50;

/** 进程内最近创建的 writer，供任意界面读取最新位姿。 */
NdtInitPoseWriter* g_activeWriter = nullptr;

QString formatNumber(double value) {
  if (value == 0.0) value = 0.0;  // 0.0 与 -0.0 数值相同，统一写成 0.0
  if (!std::isfinite(value)) return QStringLiteral("0.0");
  // 取能无损回读的最短表示：不截断精度，也不做任何数值变换
  QString text;
  for (int precision = 15; precision <= 17; ++precision) {
    text = QString::number(value, 'g', precision);
    if (text.toDouble() == value) break;
  }
  const int exponent = text.indexOf(QLatin1Char('e'));
  if (exponent >= 0) {
    if (!text.left(exponent).contains(QLatin1Char('.'))) text.insert(exponent, QStringLiteral(".0"));
  } else if (!text.contains(QLatin1Char('.'))) {
    text += QStringLiteral(".0");
  }
  return text;
}

QString poseDescription(const NdtInitPose& pose) {
  return QStringLiteral("position=(%1, %2, %3) orientation=(%4, %5, %6, %7)")
      .arg(formatNumber(pose.x))
      .arg(formatNumber(pose.y))
      .arg(formatNumber(pose.z))
      .arg(formatNumber(pose.qx))
      .arg(formatNumber(pose.qy))
      .arg(formatNumber(pose.qz))
      .arg(formatNumber(pose.qw));
}

bool readDouble(const YAML::Node& parent, const char* key, double* value) {
  const YAML::Node child = parent[key];
  if (!child || !child.IsScalar()) return false;
  try {
    *value = child.as<double>();
  } catch (const std::exception&) {
    return false;
  }
  return std::isfinite(*value);
}

bool isFinitePose(const NdtInitPose& pose) {
  return std::isfinite(pose.x) && std::isfinite(pose.y) && std::isfinite(pose.z) &&
         std::isfinite(pose.qx) && std::isfinite(pose.qy) && std::isfinite(pose.qz) &&
         std::isfinite(pose.qw);
}

}  // namespace

QString ndtInitPosePath() {
  return QDir(QDir::homePath()).absoluteFilePath(
      QStringLiteral("work/workspace/param/ndt_init_pose.yaml"));
}

QString formatNdtInitPoseScalar(double value) { return formatNumber(value); }

QByteArray formatNdtInitPoseYaml(const NdtInitPose& pose) {
  const QString text =
      QStringLiteral("{position: {x: %1, y: %2, z: %3}, orientation: {x: %4, y: %5, z: %6, w: %7}}\n")
          .arg(formatNumber(pose.x))
          .arg(formatNumber(pose.y))
          .arg(formatNumber(pose.z))
          .arg(formatNumber(pose.qx))
          .arg(formatNumber(pose.qy))
          .arg(formatNumber(pose.qz))
          .arg(formatNumber(pose.qw));
  return text.toUtf8();
}

bool readNdtInitPoseFile(const QString& path, NdtInitPose* pose, QString* error) {
  if (error) error->clear();
  QFile file(path);
  if (!file.exists()) {
    if (error) *error = QStringLiteral("文件不存在：%1").arg(path);
    return false;
  }
  if (!file.open(QIODevice::ReadOnly)) {
    if (error) *error = QStringLiteral("无法读取 %1：%2").arg(path, file.errorString());
    return false;
  }
  const QByteArray bytes = file.readAll();
  if (file.error() != QFile::NoError) {
    if (error) *error = QStringLiteral("读取失败 %1：%2").arg(path, file.errorString());
    return false;
  }

  try {
    const YAML::Node root = YAML::Load(bytes.toStdString());
    if (!root.IsMap() || !root["position"].IsMap() || !root["orientation"].IsMap()) {
      if (error) *error = QStringLiteral("缺少 position/orientation 映射：%1").arg(path);
      return false;
    }
    NdtInitPose result;
    if (!readDouble(root["position"], "x", &result.x) ||
        !readDouble(root["position"], "y", &result.y) ||
        !readDouble(root["position"], "z", &result.z) ||
        !readDouble(root["orientation"], "x", &result.qx) ||
        !readDouble(root["orientation"], "y", &result.qy) ||
        !readDouble(root["orientation"], "z", &result.qz) ||
        !readDouble(root["orientation"], "w", &result.qw)) {
      if (error) *error = QStringLiteral("position/orientation 分量不是有效数值：%1").arg(path);
      return false;
    }
    if (pose) *pose = result;
    return true;
  } catch (const std::exception& exception) {
    if (error) *error = QStringLiteral("解析 YAML 失败 %1：%2")
                            .arg(path, QString::fromUtf8(exception.what()));
    return false;
  }
}

bool updateNdtInitPoseYaml(const QByteArray& source, const NdtInitPose& pose, QByteArray* result,
                           QString* error) {
  if (error) error->clear();
  YAML::Node root;
  try {
    root = YAML::Load(source.toStdString());
  } catch (const std::exception& exception) {
    if (error) *error = QStringLiteral("解析 YAML 失败：%1").arg(QString::fromUtf8(exception.what()));
    return false;
  }
  if (!root.IsMap()) {
    // 空文档（例如仅含注释）没有可保留的数据，按标准格式写入
    if (root.IsNull()) {
      if (result) *result = formatNdtInitPoseYaml(pose);
      return true;
    }
    if (error) *error = QStringLiteral("YAML 根节点不是映射，无法只更新位姿数据");
    return false;
  }

  // 目标节点以原文件为蓝本，只改 7 个位姿数值，其他数据保持不变
  YAML::Node target = YAML::Clone(root);
  if (!target["position"].IsMap()) target["position"] = YAML::Node(YAML::NodeType::Map);
  if (!target["orientation"].IsMap()) target["orientation"] = YAML::Node(YAML::NodeType::Map);
  target["position"]["x"] = formatNumber(pose.x).toStdString();
  target["position"]["y"] = formatNumber(pose.y).toStdString();
  target["position"]["z"] = formatNumber(pose.z).toStdString();
  target["orientation"]["x"] = formatNumber(pose.qx).toStdString();
  target["orientation"]["y"] = formatNumber(pose.qy).toStdString();
  target["orientation"]["z"] = formatNumber(pose.qz).toStdString();
  target["orientation"]["w"] = formatNumber(pose.qw).toStdString();

  QByteArray merged;
  if (!editYamlSource(source, target, &merged, error)) return false;
  if (result) *result = merged;
  return true;
}

bool writeNdtInitPoseFile(const QString& path, const NdtInitPose& pose, QString* error) {
  if (error) error->clear();
  const QFileInfo info(path);
  const QString directory = info.dir().absolutePath();
  if (!QDir(directory).exists() && !QDir().mkpath(directory)) {
    if (error) *error = QStringLiteral("无法创建目录 %1").arg(directory);
    return false;
  }

  QByteArray bytes;
  QFile existing(path);
  if (existing.exists() && existing.size() > 0) {
    if (!existing.open(QIODevice::ReadOnly)) {
      if (error) *error = QStringLiteral("无法读取 %1：%2").arg(path, existing.errorString());
      return false;
    }
    const QByteArray source = existing.readAll();
    existing.close();
    if (!updateNdtInitPoseYaml(source, pose, &bytes, error)) {
      if (error) *error += QStringLiteral("；已保留原文件 %1 不做覆盖").arg(path);
      return false;
    }
  } else {
    bytes = formatNdtInitPoseYaml(pose);
  }

  QSaveFile file(path);
  if (!file.open(QIODevice::WriteOnly)) {
    if (error) *error = QStringLiteral("无法写入 %1：%2").arg(path, file.errorString());
    return false;
  }
  if (file.write(bytes) != bytes.size()) {
    if (error) *error = QStringLiteral("写入 %1 失败：%2").arg(path, file.errorString());
    file.cancelWriting();
    return false;
  }
  if (!file.commit()) {
    if (error) *error = QStringLiteral("提交 %1 失败：%2").arg(path, file.errorString());
    return false;
  }
  return true;
}

NdtInitPoseWriter::NdtInitPoseWriter(QObject* parent)
    : QObject(parent), filePath_(ndtInitPosePath()) {
  NdtInitPose existing;
  QString readError;
  if (readNdtInitPoseFile(filePath_, &existing, &readError)) {
    LOG_INFO("NdtInitPoseWriter: 读取 %s，旧位姿 %s", filePath_.toStdString().c_str(),
             poseDescription(existing).toStdString().c_str());
  } else {
    LOG_WARN("NdtInitPoseWriter: 读取 %s 失败，将直接写入：%s",
             filePath_.toStdString().c_str(), readError.toStdString().c_str());
  }

  if (!ros::isInitialized()) {
    LOG_WARN("NdtInitPoseWriter: ROS 未初始化，跳过 NDT 初始定位自动写入");
    return;
  }

  nodeHandle_.setCallbackQueue(&callbackQueue_);
  ros::SubscribeOptions options = ros::SubscribeOptions::create<geometry_msgs::PoseStamped>(
      "/current_pose", 10,
      [this](const geometry_msgs::PoseStamped::ConstPtr& message) { onPose(message); },
      ros::VoidPtr(), &callbackQueue_);
  subscriber_ = nodeHandle_.subscribe(options);

  g_activeWriter = this;
  pollTimer_ = new QTimer(this);
  pollTimer_->setInterval(kPollIntervalMs);
  connect(pollTimer_, &QTimer::timeout, this, &NdtInitPoseWriter::processRosCallbacks);

  autoWritePending_ = true;
  pollTimer_->start();  // 持续跟踪最新位姿，供“初始化位置”对话框预填
  LOG_INFO("NdtInitPoseWriter: 等待 /current_pose，收到首帧后自动写入 %s",
           filePath_.toStdString().c_str());
}

NdtInitPoseWriter::~NdtInitPoseWriter() {
  if (g_activeWriter == this) g_activeWriter = nullptr;
  if (pollTimer_) pollTimer_->stop();
  subscriber_.shutdown();
  callbackQueue_.clear();
}

bool NdtInitPoseWriter::latestPose(NdtInitPose* pose) const {
  if (!hasLatestPose_) return false;
  if (pose) *pose = latestPose_;
  return true;
}

void NdtInitPoseWriter::processRosCallbacks() {
  callbackQueue_.callAvailable(ros::WallDuration(0));
}

void NdtInitPoseWriter::onPose(const geometry_msgs::PoseStamped::ConstPtr& message) {
  NdtInitPose pose;
  pose.x = message->pose.position.x;
  pose.y = message->pose.position.y;
  pose.z = message->pose.position.z;
  pose.qx = message->pose.orientation.x;
  pose.qy = message->pose.orientation.y;
  pose.qz = message->pose.orientation.z;
  pose.qw = message->pose.orientation.w;
  if (!isFinitePose(pose)) {
    // 非法值既不写文件也不作为预填值，避免污染配置
    LOG_ERROR("NdtInitPoseWriter: /current_pose 含非法数值（nan/inf），忽略该帧");
    return;
  }

  latestPose_ = pose;
  hasLatestPose_ = true;

  if (autoWritePending_) {
    autoWritePending_ = false;
    writePose(pose);
  }
}

void NdtInitPoseWriter::writePose(const NdtInitPose& pose) {
  QString error;
  if (writeNdtInitPoseFile(filePath_, pose, &error)) {
    LOG_INFO("NdtInitPoseWriter: 已用车辆当前位姿更新 %s，%s",
             filePath_.toStdString().c_str(), poseDescription(pose).toStdString().c_str());
  } else {
    LOG_ERROR("NdtInitPoseWriter: 更新 %s 失败：%s", filePath_.toStdString().c_str(),
              error.toStdString().c_str());
  }
}

bool latestNdtInitPose(NdtInitPose* pose) {
  if (g_activeWriter == nullptr) return false;
  return g_activeWriter->latestPose(pose);
}

}  // namespace forklift_nav

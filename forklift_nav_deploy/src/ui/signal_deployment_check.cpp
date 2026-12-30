#include "forklift_nav_deploy/ui/signal_deployment_check.h"
#include "forklift_nav_deploy/ui/signal_config_paths.h"
#include "forklift_nav_deploy/ui/yaml_value_utils.h"
#include "forklift_nav_deploy/utils/path_utils.h"

#include <QDataStream>
#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <ros/node_handle.h>
#include <ros/package.h>
#include <sys/stat.h>

namespace forklift_nav {
namespace {

QByteArray revision(const QString& path) {
  struct stat info;
  if (::stat(QFile::encodeName(path).constData(), &info) != 0 || !S_ISREG(info.st_mode)) return {};
  QByteArray bytes;
  QDataStream stream(&bytes, QIODevice::WriteOnly);
  stream << QFileInfo(path).canonicalFilePath() << quint64(info.st_dev) << quint64(info.st_ino)
         << qint64(info.st_size) << qint64(info.st_mtim.tv_sec) << qint64(info.st_mtim.tv_nsec)
         << qint64(info.st_ctim.tv_sec) << qint64(info.st_ctim.tv_nsec);
  return bytes;
}

QString executable(const QString& component) {
  const QString name = component + "_config_check";
  ros::NodeHandle privateNode("~");
  std::string configured;
  if (privateNode.getParam((component + "_config_checker").toStdString(), configured) && !configured.empty())
    return QStandardPaths::findExecutable(expandHomePath(QString::fromStdString(configured)));
  const QString available = QStandardPaths::findExecutable(name);
  if (!available.isEmpty()) return available;
  const QString package = QString::fromStdString(ros::package::getPath("forklift_nav_deploy"));
  QDir parent(package);
  do {
    const QStringList candidates{
        parent.filePath(component + "/lib/" + component + "/" + name),
        parent.filePath("lib/" + component + "/" + name),
        parent.filePath("install/" + component + "/lib/" + component + "/" + name),
        parent.filePath("devel/lib/" + component + "/" + name)};
    for (const auto& candidate : candidates) {
      const QString found = QStandardPaths::findExecutable(candidate);
      if (!found.isEmpty()) return found;
    }
  } while (parent.cdUp());
  return {};
}

}  // namespace

SignalDeploymentCheck::SignalDeploymentCheck(QObject* parent, const SignalDeploymentPrograms& programs)
    : QObject(parent), overrides_(programs) {
  timeout_.setSingleShot(true);
  timeout_.setInterval(10000);
  watch_.setInterval(1000);
  connect(&timeout_, &QTimer::timeout, this, [this]() { timedOut_ = true; process_.kill(); });
  connect(&watch_, &QTimer::timeout, this, [this]() {
    if (hasResult_ && (!filesCurrent() || this->programs() != programs_)) {
      hasResult_ = false;
      watch_.stop();
      emit resultInvalidated();
    }
  });
  connect(&process_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
    if (running_ && error == QProcess::FailedToStart)
      finish(false, QStringLiteral("部署检查程序启动失败：%1").arg(process_.errorString()));
  });
  connect(&process_, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
      [this](int code, QProcess::ExitStatus status) {
        if (!running_) return;
        timeout_.stop();
        if (timedOut_ || cancelled_) {
          finish(false, timedOut_ ? QStringLiteral("部署校验超时") : QStringLiteral("部署校验已取消"));
          return;
        }
        const QByteArray output = process_.readAllStandardOutput();
        try {
          if (output.size() > 65536) throw std::runtime_error("checker output is too large");
          const YAML::Node report = YAML::Load(output.toStdString());
          const QString component = next_ == 0 ? "business_status" : "signal_controller";
          if (!report.IsMap() || report["schema_version"].as<int>(0) != 1 ||
              QString::fromStdString(report["component"].as<std::string>()) != component)
            throw std::runtime_error("unexpected checker protocol or component");
          const QString version = QString::fromStdString(report["component_version"].as<std::string>());
          const QString build = QString::fromStdString(report["build_id"].as<std::string>());
          if (version.isEmpty() || build.isEmpty() || !report["loader_libraries"].IsSequence())
            throw std::runtime_error("checker build identity is missing");
          if (status != QProcess::NormalExit || code != 0 || !report["valid"].as<bool>()) {
            finish(false, QStringLiteral("%1 配置不兼容：%2").arg(component,
                QString::fromStdString(report["error"].as<std::string>())));
            return;
          }
          for (const auto& library : report["loader_libraries"]) {
            const QString path = QString::fromStdString(library.as<std::string>());
            const QByteArray state = revision(path);
            if (state.isEmpty()) throw std::runtime_error("cannot identify loader library");
            revisions_.insert(path, state);
          }
          reports_ << QStringLiteral("%1 %2 [%3]").arg(component, version, build.left(12));
          ++next_;
          if (next_ == 2) finish(true, QStringLiteral("部署校验通过：%1").arg(reports_.join("；")));
          else runNext();
        } catch (const std::exception& error) {
          finish(false, QStringLiteral("部署检查结果无效：%1；%2").arg(QString::fromUtf8(error.what()),
              QString::fromUtf8(process_.readAllStandardError()).trimmed().left(300)));
        }
      });
}

SignalDeploymentCheck::~SignalDeploymentCheck() {
  process_.disconnect(this);
  if (process_.state() != QProcess::NotRunning) { process_.kill(); process_.waitForFinished(1000); }
}

QStringList SignalDeploymentCheck::programs() const {
  return {overrides_.business.isEmpty() ? executable("business_status") : QStandardPaths::findExecutable(overrides_.business),
          overrides_.signal.isEmpty() ? executable("signal_controller") : QStandardPaths::findExecutable(overrides_.signal)};
}

bool SignalDeploymentCheck::start(const SignalConfigDocument& document, QString* error) {
  error->clear();
  if (running_ || process_.state() != QProcess::NotRunning) { *error = QStringLiteral("部署校验正在运行"); return false; }
  hasResult_ = false;
  watch_.stop();
  programs_ = programs();
  if (programs_[0].isEmpty() || programs_[1].isEmpty()) {
    *error = QStringLiteral("未找到 %1_config_check，尚未进行目标运行版本校验")
        .arg(programs_[0].isEmpty() ? "business_status" : "signal_controller");
    return false;
  }
  snapshot_.reset(new QTemporaryDir());
  if (!snapshot_->isValid()) { *error = QStringLiteral("无法创建部署校验快照"); return false; }
  if (!document.exportFiles(snapshot_->path(), error)) return false;
  signal_.reset(YAML::Clone(document.signal()));
  constraints_.reset(YAML::Clone(document.constraints()));
  outputPath_ = document.signalPath();
  constraintsPath_ = document.constraintsPath();
  revisions_.clear();
  for (const auto& path : QStringList{outputPath_, constraintsPath_, programs_[0], programs_[1]}) {
    const QByteArray state = revision(path);
    if (state.isEmpty()) { *error = QStringLiteral("无法绑定部署校验文件版本：%1").arg(path); return false; }
    revisions_.insert(path, state);
  }
  reports_.clear();
  next_ = 0;
  timedOut_ = cancelled_ = false;
  running_ = true;
  runNext();
  return true;
}

void SignalDeploymentCheck::runNext() {
  QString filename = QStringLiteral("legacy_state_constraints.yaml");
  if (next_ == 1) {
    // 与 SignalConfigDocument::exportFiles 共用命名规则；缺 model 时回退 signal_outputs.yaml 且不抛异常。
    QString model;
    const YAML::Node hardware = signal_ ? signal_["hardware"] : YAML::Node();
    const YAML::Node light = hardware ? hardware["light"] : YAML::Node();
    const YAML::Node modelNode = light ? light["model"] : YAML::Node();
    if (modelNode) model = QString::fromStdString(modelNode.as<std::string>(""));
    filename = SignalConfigDocument::signalOutputsFileName(model);
  }
  process_.start(programs_[next_], QStringList{snapshot_->filePath(filename)});
  timeout_.start();
}

void SignalDeploymentCheck::finish(bool passed, const QString& message) {
  running_ = false;
  timeout_.stop();
  hasResult_ = true;
  message_ = message;
  const bool current = filesCurrent() && programs() == programs_;
  if (passed && !current) message_ = QStringLiteral("部署校验期间文件或工具发生变化，结果已过期");
  watch_.start();
  emit completed(passed && current, message_);
}

bool SignalDeploymentCheck::filesCurrent() const {
  for (auto it = revisions_.cbegin(); it != revisions_.cend(); ++it) if (revision(it.key()) != it.value()) return false;
  return true;
}

bool SignalDeploymentCheck::isCurrent(const SignalConfigDocument& document) const {
  return hasResult_ && outputPath_ == document.signalPath() && constraintsPath_ == document.constraintsPath() &&
      yamlValuesEqual(signal_, document.signal(), YamlConfigKind::SignalOutputs) &&
      yamlValuesEqual(constraints_, document.constraints(), YamlConfigKind::StateConstraints) &&
      filesCurrent() && programs() == programs_;
}

void SignalDeploymentCheck::cancel() {
  if (!running_) return;
  cancelled_ = true;
  process_.kill();
}

}  // namespace forklift_nav

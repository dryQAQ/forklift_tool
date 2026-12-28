#include "forklift_nav_deploy/ui/signal_config_document.h"
#include "forklift_nav_deploy/ui/config_file_transaction.h"
#include "forklift_nav_deploy/ui/signal_config_paths.h"
#include "forklift_nav_deploy/ui/signal_config_validation.h"
#include "forklift_nav_deploy/ui/yaml_source_editor.h"
#include "forklift_nav_deploy/ui/yaml_value_utils.h"
#include "forklift_nav_deploy/utils/path_utils.h"

#include <QDir>
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>

#include <algorithm>
#include <array>

namespace forklift_nav {
namespace {

bool readFile(const QString& path, QByteArray* bytes, QString* error) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) {
    *error = QStringLiteral("无法读取 %1：%2").arg(path, file.errorString());
    return false;
  }
  *bytes = file.readAll();
  if (file.error() != QFile::NoError) {
    *error = QStringLiteral("读取失败 %1：%2").arg(path, file.errorString());
    return false;
  }
  return true;
}

void setValue(YAML::Node root, const QStringList& keys, const YAML::Node& value) {
  if (keys.isEmpty()) return;
  for (int i = 0; i + 1 < keys.size(); ++i) root.reset(root[keys[i].toStdString()]);
  root[keys.back().toStdString()] = YAML::Clone(value);
}

QString lightModelOf(const YAML::Node& signal) {
  const YAML::Node hardware = signal ? signal["hardware"] : YAML::Node();
  if (!hardware) return {};
  const YAML::Node light = hardware["light"];
  if (!light) return {};
  const YAML::Node model = light["model"];
  if (!model) return {};
  try {
    return QString::fromStdString(model.as<std::string>());
  } catch (const std::exception&) {
    return {};
  }
}

}  // namespace

QString SignalConfigDocument::signalOutputsFileName(const QString& lightModel) {
  if (lightModel == QLatin1String("ruibote")) return QStringLiteral("signal_outputs_ruibote.yaml");
  if (lightModel == QLatin1String("light_strip")) return QStringLiteral("signal_outputs_light_strip.yaml");
  return QStringLiteral("signal_outputs.yaml");
}

QString SignalConfigDocument::resolveSignalPath() {
  return resolveSignalConfigPaths().outputs;
}

QString SignalConfigDocument::resolveConstraintsPath() {
  return resolveSignalConfigPaths().constraints;
}

bool SignalConfigDocument::load(const QString& signalPath, const QString& constraintsPath, QString* error) {
  error->clear();
  QString output;
  QString business;
  if (hasFileAccess()) {
    // 车体路径不能走 QFileInfo（Windows 会把 /home/... 当成本机路径）。
    output = signalPath.trimmed();
    business = constraintsPath.trimmed();
  } else {
    output = QFileInfo(signalPath).canonicalFilePath();
    business = QFileInfo(constraintsPath).canonicalFilePath();
  }
  if (output.isEmpty() || business.isEmpty()) {
    *error = QStringLiteral("配置文件不存在：%1").arg(output.isEmpty() ? signalPath : constraintsPath);
    return false;
  }
  if (output == business) {
    *error = QStringLiteral("请选择两份不同且存在的配置文件");
    return false;
  }
  QByteArray outputBytes, businessBytes;
  if (hasFileAccess()) {
    if (!fileAccess_.read(output, &outputBytes, error)) return false;
    if (!fileAccess_.read(business, &businessBytes, error)) return false;
  } else if (!readFile(output, &outputBytes, error) ||
             !readFile(business, &businessBytes, error)) {
    return false;
  }
  try {
    YAML::Node outputRoot = YAML::Load(outputBytes.toStdString());
    YAML::Node businessRoot = YAML::Load(businessBytes.toStdString());
    if (!validateSignalConfiguration(outputRoot, businessRoot, error)) return false;
    signal_.reset(outputRoot);
    constraints_.reset(businessRoot);
  } catch (const std::exception& exception) {
    *error = QString::fromUtf8(exception.what());
    return false;
  }
  signalPath_ = output;
  constraintsPath_ = business;
  signalBytes_ = outputBytes;
  constraintsBytes_ = businessBytes;
  baselineSignal_.reset(YAML::Clone(signal_));
  baselineConstraints_.reset(YAML::Clone(constraints_));
  return true;
}

bool SignalConfigDocument::importFiles(const QString& signalPath, const QString& constraintsPath, QString* error) {
  if (!isLoaded()) {
    *error = QStringLiteral("请先打开目标配置");
    return false;
  }
  SignalConfigDocument imported;
  imported.setFileAccess(fileAccess_);
  if (!imported.load(signalPath, constraintsPath, error)) return false;
  signal_.reset(YAML::Clone(imported.signal_));
  constraints_.reset(YAML::Clone(imported.constraints_));
  return true;
}

bool SignalConfigDocument::isDirty() const {
  return isLoaded() && (!yamlValuesEqual(signal_, baselineSignal_, YamlConfigKind::SignalOutputs) ||
                        !yamlValuesEqual(constraints_, baselineConstraints_, YamlConfigKind::StateConstraints));
}

void SignalConfigDocument::reset() {
  signal_.reset(YAML::Clone(baselineSignal_));
  constraints_.reset(YAML::Clone(baselineConstraints_));
}

bool SignalConfigDocument::validate(QString* error) const {
  error->clear();
  if (!isLoaded()) {
    *error = QStringLiteral("尚未加载配置");
    return false;
  }
  return validateSignalConfiguration(signal_, constraints_, error);
}

bool SignalConfigDocument::save(QString* error) {
  if (!validate(error)) return false;
  const std::array<bool, 2> changed{{!yamlValuesEqual(signal_, baselineSignal_, YamlConfigKind::SignalOutputs),
      !yamlValuesEqual(constraints_, baselineConstraints_, YamlConfigKind::StateConstraints)}};
  if (!changed[0] && !changed[1]) return true;
  std::array<QByteArray, 2> bytes{{signalBytes_, constraintsBytes_}};
  const YAML::Node signal = preserveUnchangedYamlScalars(baselineSignal_, signal_, YamlConfigKind::SignalOutputs);
  const YAML::Node constraints = preserveUnchangedYamlScalars(baselineConstraints_, constraints_, YamlConfigKind::StateConstraints);
  if ((changed[0] && !editYamlSource(signalBytes_, signal, &bytes[0], error)) ||
      (changed[1] && !editYamlSource(constraintsBytes_, constraints, &bytes[1], error))) return false;
  // 车体模式：逐个文件写，带 SHA-256 冲突检测；车体侧负责分块/备份/原子替换。
  // 不做跨文件事务：第二份失败时第一份保留（错误文案会说明），重试只写未成功的一份。
  if (hasFileAccess()) {
    const std::array<QString, 2> paths{{signalPath_, constraintsPath_}};
    const std::array<QByteArray, 2> expected{{
        QCryptographicHash::hash(signalBytes_, QCryptographicHash::Sha256),
        QCryptographicHash::hash(constraintsBytes_, QCryptographicHash::Sha256)}};
    for (int i = 0; i < 2; ++i) {
      if (!changed[i]) continue;
      QString writeError;
      if (!fileAccess_.write(paths[i], bytes[i], expected[i], &writeError)) {
        const QString name = i == 0 ? QStringLiteral("声光输出") : QStringLiteral("业务约束");
        *error = (i == 1 && changed[0])
                     ? QStringLiteral("声光输出已保存到车体，但%1写入失败：%2").arg(name, writeError)
                     : QStringLiteral("%1写入车体失败：%2").arg(name, writeError);
        return false;
      }
      commitSavedFile(i, bytes[i]);
    }
    return true;
  }
  const std::array<ConfigFileVersion, 2> expected{{{true, signalBytes_}, {true, constraintsBytes_}}};
  if (!writeConfigFiles({{signalPath_, constraintsPath_}}, bytes, changed, expected, error)) return false;
  signalBytes_ = bytes[0];
  constraintsBytes_ = bytes[1];
  signal_.reset(YAML::Load(signalBytes_.toStdString()));
  constraints_.reset(YAML::Load(constraintsBytes_.toStdString()));
  baselineSignal_.reset(YAML::Clone(signal_));
  baselineConstraints_.reset(YAML::Clone(constraints_));
  return true;
}

void SignalConfigDocument::commitSavedFile(int index, const QByteArray& bytes) {
  YAML::Node node;
  try {
    node = YAML::Load(bytes.toStdString());
  } catch (const std::exception&) {
    return;
  }
  if (index == 0) {
    signalBytes_ = bytes;
    signal_.reset(node);
    baselineSignal_.reset(YAML::Clone(signal_));
  } else {
    constraintsBytes_ = bytes;
    constraints_.reset(node);
    baselineConstraints_.reset(YAML::Clone(constraints_));
  }
}

bool SignalConfigDocument::exportFiles(const QString& directory, QString* error,
                                       const std::function<bool()>& confirmOverwrite) const {
  if (!validate(error)) return false;
  const QDir target(directory);
  const std::array<QString, 2> paths{{target.filePath(signalOutputsFileName(lightModelOf(signal_))),
                                     target.filePath("legacy_state_constraints.yaml")}};
  for (const auto& path : paths) {
    if (QFileInfo(path).absoluteFilePath() == signalPath_ ||
        QFileInfo(path).absoluteFilePath() == constraintsPath_ ||
        (!QFileInfo(path).canonicalFilePath().isEmpty() &&
         (QFileInfo(path).canonicalFilePath() == signalPath_ ||
          QFileInfo(path).canonicalFilePath() == constraintsPath_))) {
      *error = QStringLiteral("导出目录包含当前配置，请使用保存或选择其他目录");
      return false;
    }
  }
  std::array<ConfigFileVersion, 2> expected;
  for (int i = 0; i < 2; ++i) if (!readConfigFileVersion(paths[i], &expected[i], error)) return false;
  if ((expected[0].exists || expected[1].exists) && confirmOverwrite && !confirmOverwrite()) return false;
  std::array<QByteArray, 2> bytes;
  const YAML::Node signal = preserveUnchangedYamlScalars(baselineSignal_, signal_, YamlConfigKind::SignalOutputs);
  const YAML::Node constraints = preserveUnchangedYamlScalars(baselineConstraints_, constraints_, YamlConfigKind::StateConstraints);
  if (!editYamlSource(signalBytes_, signal, &bytes[0], error) ||
      !editYamlSource(constraintsBytes_, constraints, &bytes[1], error)) return false;
  const std::array<bool, 2> changed{{!expected[0].exists || expected[0].bytes != bytes[0],
                                    !expected[1].exists || expected[1].bytes != bytes[1]}};
  return writeConfigFiles(paths, bytes, changed, expected, error);
}

QStringList SignalConfigDocument::orderedCodes() const {
  QStringList codes;
  if (!isLoaded()) return codes;
  for (const auto& item : signal_["outputs"]) codes.append(QString::fromStdString(item.first.as<std::string>()));
  std::sort(codes.begin(), codes.end(), [this](const QString& a, const QString& b) {
    const int left = signal_["outputs"][a.toStdString()]["rank"].as<int>();
    const int right = signal_["outputs"][b.toStdString()]["rank"].as<int>();
    return left == right ? a < b : left > right;
  });
  return codes;
}

bool SignalConfigDocument::moveCode(const QString& code, int offset) {
  QStringList codes = orderedCodes();
  const int index = codes.indexOf(code);
  const int target = index + offset;
  if ((offset != -1 && offset != 1) || index < 0 || target < 0 || target >= codes.size()) return false;
  std::swap(codes[index], codes[target]);
  for (int i = 0; i < codes.size(); ++i) signal_["outputs"][codes[i].toStdString()]["rank"] = codes.size() - i;
  return true;
}

void SignalConfigDocument::setSignalValue(const QStringList& keys, const YAML::Node& value) {
  setValue(signal_, keys, value);
}

void SignalConfigDocument::setConstraintValue(const QStringList& keys, const YAML::Node& value) {
  setValue(constraints_, keys, value);
}

void SignalConfigDocument::setTopicBehavior(const QString& topic, const QString& behavior, uint32_t holdMs) {
  YAML::Node node = constraints_["topics"][topic.toStdString()];
  node["behavior"] = behavior.toStdString();
  if (behavior == "CONTINUOUS") node.remove("non_continuous_hold_ms");
  else node["non_continuous_hold_ms"] = holdMs;
}

void SignalConfigDocument::setDictionaryDescription(const QString& dictionary, int id, const QString& description) {
  if (dictionary == "light_modes" || dictionary == "horn_sounds")
    signal_[dictionary.toStdString()][id] = description.toStdString();
}

bool SignalConfigDocument::setSound(int id, const QString& description, QString* error) {
  error->clear();
  if (id < 0 || id > 254 || description.trimmed().isEmpty()) {
    *error = QStringLiteral("音频编号须为 0–254，说明不能为空");
    return false;
  }
  signal_["horn_sounds"][id] = description.toStdString();
  return true;
}

bool SignalConfigDocument::removeSound(int id, QString* error) {
  error->clear();
  const auto defaults = signal_["audio"]["default_horn_sound"];
  if (id == 0 || id == 253 || id == 254 || defaults["manual"].as<int>() == id || defaults["auto"].as<int>() == id) {
    *error = QStringLiteral("静音、继承标记、背景音乐和默认音频不能删除");
    return false;
  }
  for (const auto& output : signal_["outputs"]) {
    if (output.second["horn_sound"].as<int>() == id) {
      *error = QStringLiteral("音频仍被状态 %1 使用").arg(QString::fromStdString(output.first.as<std::string>()));
      return false;
    }
  }
  return signal_["horn_sounds"].remove(id);
}

}  // namespace forklift_nav

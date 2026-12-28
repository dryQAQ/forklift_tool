#ifndef FORKLIFT_NAV_DEPLOY_SIGNAL_CONFIG_DOCUMENT_H
#define FORKLIFT_NAV_DEPLOY_SIGNAL_CONFIG_DOCUMENT_H

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <cstdint>
#include <functional>
#include <utility>
#include <yaml-cpp/yaml.h>

namespace forklift_nav {

/**
 * @brief 可替换的文件访问层（ant_ui 走车体文件服务；默认为空 = 本机 QFile）。
 *
 * `load()`/`importFiles()` 只用 `read`；`save()` 用 `write` 并传入加载时内容的
 * SHA-256 作为冲突检测条件（车体侧据此拒绝覆盖别人刚改过的文件）。
 */
struct SignalConfigFileAccess {
  std::function<bool(const QString& path, QByteArray* bytes, QString* error)> read;
  std::function<bool(const QString& path, const QByteArray& bytes,
                     const QByteArray& expectedSha256, QString* error)> write;
  bool valid() const { return static_cast<bool>(read) && static_cast<bool>(write); }
};

// Owns both editable documents; optional deployment checks use runtime loaders.
class SignalConfigDocument {
public:
  SignalConfigDocument() = default;
  SignalConfigDocument(const SignalConfigDocument&) = delete;
  SignalConfigDocument& operator=(const SignalConfigDocument&) = delete;
  bool load(const QString& signalPath, const QString& constraintsPath, QString* error);
  bool importFiles(const QString& signalPath, const QString& constraintsPath, QString* error);
  bool save(QString* error);
  bool exportFiles(const QString& directory, QString* error,
                   const std::function<bool()>& confirmOverwrite = {}) const;
  bool validate(QString* error) const;
  void reset();

  bool isLoaded() const { return !signalPath_.isEmpty(); }
  bool isDirty() const;
  const QString& signalPath() const { return signalPath_; }
  const QString& constraintsPath() const { return constraintsPath_; }
  const YAML::Node& signal() const { return signal_; }
  const YAML::Node& constraints() const { return constraints_; }
  QStringList orderedCodes() const;
  bool moveCode(const QString& code, int offset);

  void setSignalValue(const QStringList& keys, const YAML::Node& value);
  void setConstraintValue(const QStringList& keys, const YAML::Node& value);
  void setTopicBehavior(const QString& topic, const QString& behavior, uint32_t holdMs);
  void setDictionaryDescription(const QString& dictionary, int id, const QString& description);
  bool setSound(int id, const QString& description, QString* error);
  bool removeSound(int id, QString* error);

  static QString resolveSignalPath();
  static QString resolveConstraintsPath();
  // 导出文件名按 hardware.light.model 区分，缺省（旧配置无 model）使用 signal_outputs.yaml。
  static QString signalOutputsFileName(const QString& lightModel = QString());

  /** @brief 注入车体文件访问（必须在 load() 之前调用）；空 = 本机文件。 */
  void setFileAccess(SignalConfigFileAccess access) { fileAccess_ = std::move(access); }
  bool hasFileAccess() const { return fileAccess_.valid(); }

private:
  /** @brief 远程保存时按文件提交：更新原始字节、文档节点与基线。 */
  void commitSavedFile(int index, const QByteArray& bytes);
  YAML::Node signal_;
  YAML::Node constraints_;
  YAML::Node baselineSignal_;
  YAML::Node baselineConstraints_;
  QString signalPath_;
  QString constraintsPath_;
  QByteArray signalBytes_;
  QByteArray constraintsBytes_;
  SignalConfigFileAccess fileAccess_;
};

}  // namespace forklift_nav

#endif

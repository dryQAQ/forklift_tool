/**
 * @file perception_profile_store.h
 * @brief 读取/回写 perception/profiles/<suite>/ 下的 YAML 套件文件。
 *
 * 完整套件目录对应原感知控制台的一个 Profile：
 *   profile.yaml
 *   forklift_perception_filter.yaml
 *   forklift_3d_protection.yaml
 *   op_trajectory_evaluator_v2.yaml
 * 工况套件可以只落盘 `profile.yaml` 与其中一个组件文件；读取/写回只处理实际存在
 * 的文件，不清空或伪造缺席组件。
 *
 * 读取时把其中属性栏可编辑的字段投影成 PerceptionConfig；保存时只改这些字段，
 * 其它 YAML 字段与注释之外的语义内容保持原样，并通过临时目录 + rename 整体替换。
 * 另存为时在 runtime.yaml 中注册套件的路线映射。
 */
#ifndef ANT_UI_PERCEPTION_PERCEPTION_PROFILE_STORE_H
#define ANT_UI_PERCEPTION_PERCEPTION_PROFILE_STORE_H

#include "ant_ui/perception/perception_types.h"

#include <QByteArray>
#include <QHash>
#include <QMap>
#include <QString>
#include <QVector>

#include <functional>

class QObject;

namespace ant_ui
{
namespace view
{
class IRemoteFs;
}
namespace perception
{

// 预览同时保留原文件中实际存在的字段。运行协议和可写草稿只使用 PerceptionConfig。
struct ProfilePreview
{
  using Fields = QMap<QString, QString>;
  PerceptionConfig config;
  Fields metadata;
  Fields filter;
  Fields protection;
  bool protectionEnabled{true};
  Fields evaluator;
};

class PerceptionProfileStore
{
public:
  /** @brief perceptionRoot 指向 perception 配置目录（其下是 profiles/、calibration/）。 */
  PerceptionProfileStore(view::IRemoteFs* fs, const QString& perceptionRoot);

  QString perceptionRoot() const { return root_; }
  QString profilesRoot() const;

  /**
   * @brief 列出 profiles/ 下所有含 profile.yaml 的目录；坏条目写入 error 但继续列出其它条目。
   *
   * 条目名来自 profiles/ 下的目录名（写入 SuiteInfo::sourceName），身份仍取 profile.yaml。
   * 工况套件可以只有部分 YAML（例如仅 filtering 或仅 protection），缺少的可选文件
   * 不阻止列出。
   */
  bool list(QVector<SuiteInfo>* suites, QString* error = nullptr) const;
  /**
   * @brief 按 profile.yaml 的 profile_id 读取套件并转换为属性栏使用的模型。
   *
   * 四份规范文件中只有 profile.yaml 必须存在；filter/protection/evaluator 存在哪份
   * 就投影哪份到属性栏，缺失的组件保持空，不伪造未落盘的配置。route 文件缺失时
   * 路线开关回退为关闭。
   */
  bool load(const QString& suiteId, PerceptionConfig* config, QString* error = nullptr) const;
  /**
   * @brief 保存套件；已有目录整体替换，否则在 profiles/ 下新建 <id>_v<version>/。
   *
   * templateFiles 用于另存新套件：通常是当前已载入套件的四份原始 YAML，键为文件名。
   * 保存只覆盖属性栏涉及的字段，未建模的字段仍来自目标已有文件或 templateFiles。
   */
  bool save(const PerceptionConfig& config,
            const QHash<QString, QByteArray>& templateFiles = QHash<QString, QByteArray>(),
            QString* error = nullptr) const;
  bool saveAs(const PerceptionConfig& config, const QHash<QString, QByteArray>& templateFiles,
              QString* error = nullptr) const;
  /** @brief 注册由车端保存服务创建的套件。 */
  bool registerRuntimeProfile(const SuiteInfo& suite, QString* error = nullptr) const;
  /** @brief 删除整个 profiles/<dir> 目录。 */
  bool remove(const QString& suiteId, QString* error = nullptr) const;
  /** @brief 读取套件目录中实际存在的规范 YAML（另存新套件时原样作为模板）。 */
  bool readSuiteFiles(const QString& suiteId, QHash<QString, QByteArray>* files,
                      QString* error = nullptr) const;
  /** @brief 定位套件目录（相对 profilesRoot 的完整路径）；找不到返回空。 */
  QString suiteDirectory(const QString& suiteId) const;

  // 预览按目录读取，允许同一 ID 下存在多个版本。取消上下文后不再发起后续读取。
  using CatalogCallback = std::function<void(const QVector<SuiteInfo>&, int, const QString&)>;
  using PreviewCallback = std::function<void(const ProfilePreview&, const QString&)>;
  void listPreviewAsync(QObject* context, CatalogCallback done) const;
  void loadPreviewAsync(QObject* context, const SuiteInfo& suite, PreviewCallback done) const;

  /** @brief 四个配置文件名（顺序固定）。 */
  static QStringList fileNames();
  /** @brief profiles 下的标准目录名：<id>_v<version>。 */
  static QString suiteFolderName(const QString& suiteId, quint32 version);

private:
  bool saveFiles(const PerceptionConfig& config, const QHash<QString, QByteArray>& templateFiles,
                 bool create, QString* error) const;

  view::IRemoteFs* fs_{nullptr};
  QString root_;
};

}  // namespace perception
}  // namespace ant_ui

#endif  // ANT_UI_PERCEPTION_PERCEPTION_PROFILE_STORE_H

/**
 * @file file_service.h
 * @brief 网关侧文件服务（协议 v1.2 §5.5）
 *
 * 安全第一：默认所有路径都必须落在 `fs_root` 之下。`..`、符号链接逃逸一律拒绝；
 * 绝对路径允许，但 canonical 后必须仍在 `fs_root` 内，否则 `sandbox-violation`。
 * 例外：`setAllowedFiles()` 声明的文件（如车体配置）可按绝对路径 read/stat/write。
 *
 * 写入语义：临时文件 + rename；覆盖前备份到 `backups/<name>-<ts>`；
 * 带 `expect_sha256` 时先比对方可写入（冲突检测）。
 */
#ifndef FORKLIFT_NAV_DEPLOY_BUS_FILE_SERVICE_H
#define FORKLIFT_NAV_DEPLOY_BUS_FILE_SERVICE_H

#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <cstdint>

namespace forklift_nav {
namespace bus {

class FileService {
 public:
  /**
   * @param root 沙箱根目录（绝对路径）。空则从 `~` 兜底，但会拒绝所有请求。
   */
  explicit FileService(QString root = QString());

  /** @brief 设置/读取沙箱根。 */
  void setRoot(const QString& root) { root_ = root; }
  const QString& root() const { return root_; }
  bool ready() const;

  /**
   * @brief 额外允许按绝对路径读/写/stat 的文件（可在 fs_root 之外）。
   *
   * 只放行这些文件本身：不会让客户端列举其目录，也不允许 remove/rename。
   * 典型用途：bus.yaml 的 signal_config 声明的声光输出/业务约束配置，以及
   * perception_config 声明的感知配置模板 runtime.yaml。
   */
  void setAllowedFiles(const QStringList& absolutePaths);
  const QStringList& allowedFiles() const { return allowedFiles_; }

  /**
   * @brief 处理一条 `op:"fs"` 请求。
   * @param content 请求的 content 对象
   * @return 响应 content（含 request_id / ok / 结果或 error）
   */
  QJsonObject handle(const QJsonObject& content);

 private:
  QJsonObject handleList(const QJsonObject& request, const QString& path);
  QJsonObject handleStat(const QJsonObject& request, const QString& path);
  QJsonObject handleRead(const QJsonObject& request, const QString& path);
  QJsonObject handleWrite(const QJsonObject& request, const QString& path);
  QJsonObject handleMkdir(const QJsonObject& request, const QString& path);
  QJsonObject handleRemove(const QJsonObject& request, const QString& path);
  QJsonObject handleRename(const QJsonObject& request, const QString& from);

  /** @brief 把请求里的相对路径解析到沙箱内；越界返回空。 */
  QString resolve(const QString& relative, bool* outside, bool allowExtraFiles = false) const;
  /** @brief 覆盖前备份到 backups/。 */
  bool backupExisting(const QString& absolutePath, QString* error);
  /** @brief 未完成的写入（offset 分块重组）。 */
  QString temporaryPathFor(const QString& absolutePath) const;

  QString root_;
  QStringList allowedFiles_;
  qint64 backupKeep_{10};
};

}  // namespace bus
}  // namespace forklift_nav

#endif  // FORKLIFT_NAV_DEPLOY_BUS_FILE_SERVICE_H

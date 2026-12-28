/**
 * @file file_service.h
 * @brief 网关侧文件服务（协议 v1.2 §5.5）
 *
 * 安全第一：所有路径都必须落在 `fs_root` 之下。`..` 与符号链接逃逸一律拒绝；
 * 绝对路径**允许**，但必须 canonical 之后仍在 `fs_root` 内（车体话题里的路径
 * 通常是 /home/robot/... 形式），越界返回 `sandbox-violation`。
 *
 * 例外只有一处：`setAllowedFiles()` 登记的车体配置文件（声光输出、业务约束）
 * 可以在 `fs_root` 之外被 `read` / `stat` / `write`——它们由 bus.yaml 显式
 * 指定，不是客户端可以自由延伸的沙箱。
 *
 * 写入语义：临时文件 + rename；覆盖前备份到 `backups/<name>-<ts>`；
 * 带 `expect_sha256` 时先比对方可写入（冲突检测）。
 */
#ifndef WINDOWS_BUS_GATEWAY_FILE_SERVICE_H
#define WINDOWS_BUS_GATEWAY_FILE_SERVICE_H

#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <cstdint>

namespace busgw {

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
   * @brief 额外放行的绝对文件路径（bus.yaml 顶层 `signal_config` 的两份 YAML）。
   *
   * 车体配置不一定落在地图沙箱里，所以这两个文件允许在 `fs_root` 之外
   * `read` / `stat` / `write`；`list` / `mkdir` / `remove` / `rename` 仍只
   * 允许 `fs_root` 之内，避免白名单被当成"任意目录放行"。
   */
  void setAllowedFiles(const QStringList& files);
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

  /**
   * @brief 把请求里的路径解析到沙箱内；越界返回空。
   * @param allowWhitelist true 时额外接受 `setAllowedFiles()` 里的绝对路径
   *                       （只用于 read / stat / write）
   */
  QString resolve(const QString& relative, bool* outside, bool allowWhitelist = false) const;
  /** @brief 该绝对路径是否在白名单里（按 cleanPath 与 canonical 两种形式比对）。 */
  bool isAllowedFile(const QString& absolute) const;
  /** @brief 覆盖前备份到 backups/。 */
  bool backupExisting(const QString& absolutePath, QString* error);
  /** @brief 未完成的写入（offset 分块重组）。 */
  QString temporaryPathFor(const QString& absolutePath) const;

  QString root_;
  QStringList allowedFiles_;
  qint64 backupKeep_{10};
};

}  // namespace busgw

#endif  // WINDOWS_BUS_GATEWAY_FILE_SERVICE_H

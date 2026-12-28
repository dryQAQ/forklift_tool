/**
 * @file remote_vehicle_fs.h
 * @brief 车体文件系统（协议 v1.2 §5.5）：跨机器浏览/打开/保存文件
 *
 * 走已有的 `VehicleClient`，按 `request_id` 关联请求与响应。
 * 所有调用都是**同步阻塞**（带超时）：文件浏览与地图读写是低频操作，
 * 同步实现让调用方（页面、文件对话框）代码保持线性，不必引入状态机。
 *
 * 网关侧有沙箱根：越界会返回 `sandbox-violation`，这里原样上抛为错误文本。
 */
#ifndef ANT_UI_VIEW_REMOTE_VEHICLE_FS_H
#define ANT_UI_VIEW_REMOTE_VEHICLE_FS_H

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

#include <functional>
#include <memory>

#include "ant_ui/storage/remote_fs.h"

namespace ant_ui
{
namespace protocol
{
class VehicleClient;
class FileServiceClient;
}  // namespace protocol

namespace view
{

class RemoteVehicleFs : public IRemoteFs
{
public:
  /** @param client 已连接的客户端（不接管所有权）。 */
  explicit RemoteVehicleFs(protocol::VehicleClient* client);
  ~RemoteVehicleFs() override;

  bool isLocal() const override { return false; }
  QString root() const override { return QStringLiteral("vehicle:/"); }

  bool exists(const QString& path) const override;
  bool stat(const QString& path, FileEntry* entry) const override;
  QStringList list(const QString& directory) const override;
  QByteArray read(const QString& path, QString* error = nullptr) const override;
  bool writeAtomically(const QString& path, const QByteArray& content,
                       const QByteArray& expectedHash, QString* error = nullptr) override;
  bool remove(const QString& path, QString* error = nullptr) override;
  bool removeTree(const QString& path, QString* error = nullptr) override;
  bool makeDirectory(const QString& path, QString* error = nullptr) override;
  bool renamePath(const QString& from, const QString& to, QString* error = nullptr) override;
  bool backupDirectory(const QString& directory, const QString& backupPath,
                       QString* error = nullptr) override;


  /** @brief 单块大小（原始字节）。384 KiB → base64 约 512 KiB，稳在 1 MiB 内。 */
  static constexpr int kChunkSize = 384 * 1024;

  /** @brief 最近一次操作的错误（空表示成功）。 */
  QString lastError() const { return lastError_; }

  /**
   * @brief 投递一条已由 FrameDispatcher 解码的 fs 响应。
   *
   * 生产路径使用本方法：GUI 线程不再解析 JSON/base64。
   */
  void deliverDecodedResponse(const QJsonObject& content, const QByteArray& binary);

  /**
   * @brief 异步列目录；回调在对象线程触发一次。
   *
   * 生产 UI 应使用本方法，避免 QEventLoop 阻塞 GUI。
   */
  void listEntriesAsync(const QString& directory, ListCallback callback) override;

  /** @brief 异步 stat；entry 仅在 ok 时有效。 */
  void statAsync(const QString& path,
                 std::function<void(bool ok, const FileEntry& entry, const QString& error)> callback);

  /**
   * @brief 异步读整个文件（4 块窗口）。
   *
   * 失败时 data 为空，error 带 4 位错误码。
   */
  void readAsync(const QString& path, ReadCallback callback) override;

  /**
   * @brief 异步原子写；分块顺序发送，完成后由网关校验 SHA-256。
   */
  void writeAtomicallyAsync(const QString& path, const QByteArray& content,
                            const QByteArray& expectedHash, WriteCallback callback) override;

  /**
   * @brief 列出目录项（名称/类型/大小/修改时间；不读文件内容）。
   *
   * `entries[i].path` 是相对 `fs_root` 的完整路径，始终用 `/` 分隔：
   * 根目录下的项是 `name`，子目录下是 `dir/name`。空目录返回 true + 空列表。
   */
  bool listEntries(const QString& directory, QList<FileEntry>* entries,
                   QString* error = nullptr) const override;

  /**
   * @brief 解析 `op:"fs"` 的 list 响应（不发起请求）。
   *
   * 供 `listEntries()`、测试与诊断复用；会过滤 `.`、`..`、含 `/` 或 `\` 的
   * 非法名称，避免服务端返回的名称被拼成越界路径。
   */
  static QList<FileEntry> parseListResponse(const QJsonObject& response,
                                            const QString& directory);

  /**
   * @brief 校验写请求末块响应：不允许 `partial=true`，带 `sha256` 时必须与提交内容一致。
   *
   * 旧网关（或精简实现）可能不返回 `partial` / `sha256` 字段：缺失时放行，保持兼容。
   * 有该字段却对不上，说明车体上的文件内容不是刚提交的内容，必须按失败处理，
   * 否则「保存成功」会掩盖未落盘/写错目标。
   */
  static bool verifyWriteResponse(const QJsonObject& finalResponse,
                                  const QByteArray& expectedSha256, QString* error);

  /** @brief 读整个目录的文件（地图目录通常是 6 个小文件）。 */
  bool readDirectory(const QString& directory, QHash<QString, QByteArray>* files,
                     QString* error = nullptr) const;

private:
  /**
   * @brief 同步发一条 fs 请求并等待响应。
   *
   * 生产路径设置了收帧队列后 VehicleClient::frameReceived 不再发射，响应只会由
   * FrameDispatcher 解码、经 MainWindow::onDecodedFsResponse 投递到
   * deliverDecodedResponse()。因此这里必须复用 FileServiceClient 的请求表，
   * 不能再直接监听 frameReceived。
   *
   * @param binary 可选：read 应答的 data 已由 dispatcher 解码，单独返回原始字节。
   */
  QJsonObject request(const QJsonObject& content, int timeoutMs,
                      QByteArray* binary = nullptr) const;
  static QString encodeError(const QJsonObject& response);

  protocol::VehicleClient* client_{nullptr};
  std::unique_ptr<protocol::FileServiceClient> service_;
  mutable QString lastError_;
};

}  // namespace view
}  // namespace ant_ui

#endif  // ANT_UI_VIEW_REMOTE_VEHICLE_FS_H

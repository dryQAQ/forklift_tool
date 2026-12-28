/**
 * @file remote_fs.h
 * @brief 地图文件的读写抽象：单机走本地，联网走车体
 *
 * 工具原来是「绝对路径 + tar 备份」。单进程形态下必须经过一层，
 * 否则同一段代码在单机与联网下行为不一致。
 *
 * 本期只实现 LocalFs（单机），RemoteFs 留接口：
 * 跨机器文件传输属于 W5 的后续部分（需要协议分块），在此之前
 * 明确返回「未连接」，不要假装成功。
 */
#ifndef ANT_UI_VIEW_REMOTE_FS_H
#define ANT_UI_VIEW_REMOTE_FS_H

#include <QByteArray>
#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

#include <functional>
#include <memory>

namespace ant_ui
{
namespace view
{

struct FileEntry
{
  QString path;
  bool isDirectory{false};
  qint64 size{0};
  QDateTime modified;
  QByteArray sha256;  // 可为空（按需计算）
};

/** @brief 原子写的结果：写过哪些文件、有没有产生备份。 */
struct WriteResult
{
  bool ok{false};
  QString error;
  QString backupPath;
  int filesWritten{0};
};

/**
 * @brief 判断一次写入失败是否属于“冲突”（车体文件已被别人改过）。
 *
 * 两种实现的错误文本不同：网关回 `conflict：车体文件已被改动`，
 * `LocalFs` 回 `文件已被改动（hash 不一致），未写入`。调用方据此决定
 * 是“提示后放弃”还是“当作普通失败”。
 */
inline bool isConflictError(const QString& error)
{
  return error.contains(QStringLiteral("conflict")) ||
         error.contains(QStringLiteral("已被改动"));
}

/**
 * @brief 文件不存在：车体文件服务回 `not-found`，本机适配层也统一用这个标记。
 *
 * 「初始化位置」弹窗与启动时的位姿初始化共用：缺文件是正常状态（保存时新建、
 * 启动时不设位姿），不能当成读取失败处理。
 */
inline bool isNotFoundError(const QString& error)
{
  return error.contains(QStringLiteral("not-found")) ||
         error.contains(QStringLiteral("文件不存在")) ||
         error.contains(QStringLiteral("No such file"));
}

/** @brief 车体文件服务沙箱越界：`bus.yaml` 的 `fs_root` 没有覆盖目标文件。 */
inline bool isSandboxError(const QString& error)
{
  return error.contains(QStringLiteral("sandbox-violation"));
}

class IRemoteFs
{
public:
  virtual ~IRemoteFs() = default;

  virtual bool isLocal() const = 0;
  virtual QString root() const = 0;

  virtual bool exists(const QString& path) const = 0;
  virtual bool stat(const QString& path, FileEntry* entry) const = 0;
  virtual QStringList list(const QString& directory) const = 0;
  /**
   * @brief 带类型与错误的目录项列表（新代码应优先用它而不是 list）。
   *
   * 默认实现基于 list + stat，兼容只实现旧接口的测试替身；本机与车体
   * 实现都提供更直接、能报告真实错误的版本。
   */
  virtual bool listEntries(const QString& directory, QList<FileEntry>* entries,
                           QString* error = nullptr) const;
  virtual QByteArray read(const QString& path, QString* error = nullptr) const = 0;

  // 车体实现走文件通道异步请求。本机和测试文件系统允许立即完成回调。
  using ListCallback =
      std::function<void(bool, const QList<FileEntry>&, const QString&)>;
  using ReadCallback =
      std::function<void(bool, const QByteArray&, const QString&)>;
  virtual void listEntriesAsync(const QString& directory, ListCallback callback)
  {
    QList<FileEntry> entries;
    QString error;
    const bool ok = listEntries(directory, &entries, &error);
    callback(ok, entries, error);
  }
  virtual void readAsync(const QString& path, ReadCallback callback)
  {
    QString error;
    const QByteArray data = read(path, &error);
    callback(error.isEmpty(), data, error);
  }

  using WriteCallback = std::function<void(bool, const QString&)>;
  virtual void writeAtomicallyAsync(const QString& path, const QByteArray& content,
                                    const QByteArray& expectedHash, WriteCallback callback)
  {
    QString error;
    const bool ok = writeAtomically(path, content, expectedHash, &error);
    callback(ok, error);
  }

  /**
   * @brief 原子写单个文件：先写临时文件再 rename，失败不破坏原文件。
   * @param expectedHash 非空时先校验当前内容，不一致则拒绝（冲突检测）。
   */
  virtual bool writeAtomically(const QString& path, const QByteArray& content,
                               const QByteArray& expectedHash, QString* error = nullptr) = 0;

  /**
   * @brief 删除单个文件。
   *
   * 默认返回“不支持”，方便只读的测试替身继续编译；本地和车体实现均提供
   * 真正的删除。删除不存在或越界的路径必须失败，不得静默成功。
   */
  virtual bool remove(const QString& path, QString* error = nullptr)
  {
    Q_UNUSED(path)
    if (error != nullptr)
    {
      *error = QStringLiteral("当前文件系统不支持删除");
    }
    return false;
  }

  /** @brief 创建目录（含父目录）；目标已是目录时成功。默认不支持。 */
  virtual bool makeDirectory(const QString& path, QString* error = nullptr)
  {
    Q_UNUSED(path)
    if (error != nullptr)
    {
      *error = QStringLiteral("当前文件系统不支持创建目录");
    }
    return false;
  }

  /** @brief 重命名文件或目录；目标已存在时失败，不覆盖。默认不支持。 */
  virtual bool renamePath(const QString& from, const QString& to, QString* error = nullptr)
  {
    Q_UNUSED(from)
    Q_UNUSED(to)
    if (error != nullptr)
    {
      *error = QStringLiteral("当前文件系统不支持重命名");
    }
    return false;
  }

  /**
   * @brief 删除文件或整个目录树（不跟随符号链接）。
   *
   * 默认退回 remove（只能删单文件）；本机实现覆盖为递归删除，
   * 车体的 remove action 本身已支持递归目录。
   */
  virtual bool removeTree(const QString& path, QString* error = nullptr)
  {
    return remove(path, error);
  }

  /** @brief 备份目录为 zip（替代原来的 tar 命令）。 */
  virtual bool backupDirectory(const QString& directory, const QString& backupPath,
                               QString* error = nullptr) = 0;
};

/** @brief 本机文件系统（单机模式的实现）。 */
class LocalFs : public IRemoteFs
{
public:
  explicit LocalFs(QString root = QString());

  bool isLocal() const override { return true; }
  QString root() const override { return root_; }

  bool exists(const QString& path) const override;
  bool stat(const QString& path, FileEntry* entry) const override;
  QStringList list(const QString& directory) const override;
  bool listEntries(const QString& directory, QList<FileEntry>* entries,
                   QString* error = nullptr) const override;
  QByteArray read(const QString& path, QString* error = nullptr) const override;
  bool writeAtomically(const QString& path, const QByteArray& content,
                       const QByteArray& expectedHash, QString* error = nullptr) override;
  bool remove(const QString& path, QString* error = nullptr) override;
  bool makeDirectory(const QString& path, QString* error = nullptr) override;
  bool renamePath(const QString& from, const QString& to, QString* error = nullptr) override;
  bool removeTree(const QString& path, QString* error = nullptr) override;
  bool backupDirectory(const QString& directory, const QString& backupPath,
                       QString* error = nullptr) override;

  /** @brief 计算内容 SHA-256（冲突检测用）。 */
  static QByteArray sha256Of(const QByteArray& content);
  static QByteArray sha256OfFile(const QString& path);

private:
  QString resolve(const QString& path) const;

  QString root_;
};

/** @brief 按配置创建实现：目前始终返回 LocalFs。 */
std::unique_ptr<IRemoteFs> createFileSystem(const QString& root = QString());

}  // namespace view
}  // namespace ant_ui

#endif  // ANT_UI_VIEW_REMOTE_FS_H

/**
 * @file log_export.h
 * @brief 日志导出：配置、文件名格式、后台输出采集与 ZIP 落盘。
 *
 * 全局菜单「日志 → 导出日志」把一个 UTF-8 文本文件压进 ZIP：
 *   - 后台输出：本次运行期间采集的 Qt 日志、通信日志与外部编辑器 stdout/stderr；
 *   - 操作日志：导出时部署工具页当前保留的全部操作日志（不受搜索/类型筛选影响）。
 *
 * 默认文件名由 ant_ui.json 的 logging.file_name_format 决定：
 *   "log%Y%m%d-%H%M%S" → log20261218-091806.zip
 * 保存对话框里仍可改本次文件名；格式为空/非法时回退默认值。
 *
 * 配置查找顺序：--config > 程序目录/当前目录/用户配置目录的 ant_ui.json。
 * 没有 logging 段或没有配置文件时，日志功能默认开启、使用内置命名格式。
 */
#ifndef ANT_UI_STORAGE_LOG_EXPORT_H
#define ANT_UI_STORAGE_LOG_EXPORT_H

#include <QCoreApplication>
#include <QDateTime>
#include <QMutex>
#include <QString>
#include <QStringList>

namespace ant_ui
{
namespace storage
{

/** @brief 日志功能设置（ant_ui.json 的 logging 段）。 */
struct LogExportSettings
{
  /** @brief 是否启用日志采集与导出；缺省 true。 */
  bool enabled{true};
  /** @brief ZIP 默认文件名模板（不含目录；不带 .zip 时自动补）。 */
  QString fileNameFormat{QStringLiteral("log%Y%m%d-%H%M%S")};
};

/** @brief 日志配置所属的统一配置文件路径；都没有时返回空（使用内置默认）。 */
QString logExportConfigPath(const QStringList& arguments = QCoreApplication::arguments());

/**
 * @brief 解析 logging 段；缺省时返回 enabled=true、fileNameFormat=log%Y%m%d-%H%M%S。
 *
 * 兼容别名：段名也可写 log；命名格式键也接受 name_format / filename_format。
 * 非法值只告警并回退默认，不阻断启动。
 */
LogExportSettings resolveLogExportSettings(
    const QStringList& arguments = QCoreApplication::arguments());

/**
 * @brief 把命名格式渲染成不含目录的日志文件名主干。
 *
 * 含 `%` 时按 strftime 风格替换：%Y %y %m %d %H %I %M %S %f %j %s %p %%；
 * 不含 `%` 时按 Qt QDateTime::toString() 格式渲染（如 logyyyyMMdd-HHmmss）。
 * 随后清理 Windows 文件名非法字符与尾随的点/空格，并避开设备保留名。
 * 空格式回退内置默认；无效时间返回 "log"。
 */
QString formatLogExportStem(const QString& fileNameFormat, const QDateTime& localTime);

/** @brief 指定时刻的默认 ZIP 文件名，例如 log20261218-091806.zip。 */
QString defaultLogExportFileName(
    const QDateTime& localTime, const LogExportSettings& settings = LogExportSettings());

/** @brief 用户可改名的保存路径补全：未以 .zip（不区分大小写）结尾时自动追加。 */
QString ensureLogArchiveSuffix(const QString& filePath);

/**
 * @brief 生成导出 TXT 的完整正文（UTF-8 文本；不含 BOM）。
 *
 * 两个来源分别带“后台输出”“操作日志”小节；来源为空时写明“暂无”。
 * 正文统一用 CRLF，方便 Windows 记事本直接打开。
 */
QString buildLogExportText(const QString& backendOutput, const QString& operationLogText,
                           const QDateTime& exportedAt, const QString& toolPage);

/** @brief 生成日志 ZIP 内容，包内 TXT 按目标 ZIP 的文件名命名。 */
bool buildLogExportArchive(const QString& archiveName, const QString& backendOutput,
                           const QString& operationLogText, const QDateTime& exportedAt,
                           const QString& toolPage, QByteArray* archive, QString* error = nullptr);

/**
 * @brief 生成一个 ZIP，内含与 ZIP 同名的 UTF-8 TXT（带 BOM）。
 *
 * 落盘使用 QSaveFile 原子替换；目录不存在时自动创建。
 * @return false 时 error 给出中文原因。
 */
bool writeLogExportArchive(const QString& filePath, const QString& backendOutput,
                           const QString& operationLogText, const QDateTime& exportedAt,
                           const QString& toolPage, QString* error = nullptr);

/**
 * @brief 本次运行的后台输出缓冲（线程安全，默认开启）。
 *
 * 由 main/MainWindow 安装 Qt 消息处理器，并接收 ProcessLauncher 原始输出、
 * MainWindow 的通信/状态日志和操作记录。每个缓冲上限为 4M 字符，超限时保留最近部分。
 * 导出时只读取缓冲，不清空，因此同一份日志可以反复导出。
 */
class RuntimeLog final
{
public:
  static RuntimeLog& instance();

  void setEnabled(bool enabled);
  bool isEnabled() const;

  /** @brief 安装全局 Qt 消息处理器（幂等）；原处理器会被保留并继续转发。 */
  void installQtMessageHandler();

  /** @brief 追加一条带本地时间戳的后台日志（通信日志、状态日志等）。 */
  void appendLogLine(const QString& level, const QString& text,
                     const QDateTime& localTime = QDateTime::currentDateTime());
  /** @brief 追加一条带时间戳的操作记录。 */
  void appendOperationLogLine(const QString& operation, const QString& text,
                              const QDateTime& localTime = QDateTime::currentDateTime());
  /** @brief 原样追加外部进程的合并 stdout/stderr 输出。 */
  void appendRawOutput(const QString& text);

  /** @brief 取当前后台输出文本；不修改缓冲。 */
  QString backendText() const;
  QString operationText() const;
  /** @brief 清空后台输出缓冲（测试/显式清理用）。 */
  void clear();

  static constexpr int kMaxCharacters = 4 * 1024 * 1024;

private:
  RuntimeLog() = default;
  Q_DISABLE_COPY(RuntimeLog)
  struct LogBuffer
  {
    QString text;
    bool truncated{false};
  };
  void appendLocked(LogBuffer& buffer, const QString& text);

  mutable QMutex mutex_;
  LogBuffer backend_;
  LogBuffer operations_;
  bool enabled_{true};
};

}  // namespace storage
}  // namespace ant_ui

#endif  // ANT_UI_STORAGE_LOG_EXPORT_H

/**
 * @file log_service_api.h
 * @brief 行车日志 HTTP 服务（下载 / 留存配置）的纯数据层。
 *
 * 依据：D:/ui/日志下载接口.pdf、D:/ui/日志留存配置接口.pdf（2026.12.18）。
 * 本文件不依赖 QtNetwork / QtWidgets，只做字段解析、请求体构造与规则校验，
 * 方便在不启动真实日志服务的情况下单测。
 *
 * 约定：
 *  - 所有示例值都只出现在测试数据里；生产代码只使用接口实际返回值。
 *  - 下载使用 prepare 流程，不调用会阻塞直传的旧 /api/download 接口。
 *  - 留存 POST 的 revision 必须来自当次 state.configured.revision；成功后
 *    的轮询目标版本必须来自己方 POST 响应，不能拿 GET 到的新版本凑数。
 */
#ifndef ANT_UI_PROTOCOL_LOG_SERVICE_API_H
#define ANT_UI_PROTOCOL_LOG_SERVICE_API_H

#include <QByteArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVector>
#include <QtGlobal>

namespace ant_ui
{
namespace protocol
{

enum class LogServiceEntry
{
  Central = 0,     //!< 中央服务器，默认端口 32180
  VehicleLan = 1,  //!< 车端局域网直连，默认端口 32181
  VehicleLanWired = 2,  //!< 网线传输：车端直连，使用同一车端接口，默认端口 32181
};

/** @brief 是否为车端入口（局域网或网线传输）；两者使用相同的本车日志接口与协议。 */
inline bool logServiceEntryUsesVehicleLan(LogServiceEntry entry)
{
  return entry == LogServiceEntry::VehicleLan || entry == LogServiceEntry::VehicleLanWired;
}

QString logServiceEntryName(LogServiceEntry entry);
int logServiceDefaultPort(LogServiceEntry entry);

/** @brief 把用户输入的入口规范化为不带末尾斜杠的 Base URL。 */
bool normalizeLogServiceBaseUrl(const QString& text, LogServiceEntry entry, QUrl* out,
                                QString* error = nullptr);

/** @brief 把接口返回的相对地址（如 /api/download/file/x）拼到入口 Base URL 的路径前缀下。 */
QUrl resolveLogServiceUrl(const QUrl& baseUrl, const QString& relativeOrAbsolute);

// ------------------------------------------------------------------ 登录 / 车辆
struct LogLoginInfo
{
  QString name;
  bool admin{false};
};

bool parseLogLoginResponse(const QJsonDocument& doc, LogLoginInfo* out,
                           QString* error = nullptr);

struct LogDevice
{
  QString id;
  QString name;
};

/** @brief 解析 GET /api/devices：顶层数组；兼容 {"devices": [...]}。 */
bool parseLogDevicesResponse(const QJsonDocument& doc, QVector<LogDevice>* out,
                             QString* error = nullptr);

// ------------------------------------------------------------------ 目录 / prepare
struct LogPackageModule
{
  QString name;
  qint64 bytes{-1};  //!< -1 = 旧目录只给了模块名数组，没有大小
};

struct LogPackage
{
  qint64 bucket{0};
  qint64 start{0};
  qint64 end{0};
  QVector<LogPackageModule> modules;
};

struct LogCatalog
{
  QString deviceId;
  bool online{false};
  bool serverArchiveSaving{false};
  QVector<LogPackage> packages;
};

/** @brief 解析 GET /api/catalog?device=...；modules 兼容对象（名→字节数）与旧数组。 */
bool parseLogCatalogResponse(const QJsonDocument& doc, LogCatalog* out,
                             QString* error = nullptr);

struct LogSelectedFile
{
  qint64 bucket{0};
  QString module;
};

inline bool operator==(const LogSelectedFile& a, const LogSelectedFile& b)
{
  return a.bucket == b.bucket && a.module == b.module;
}

struct LogPrepareOptions
{
  bool saveToServer{false};
  bool preferClosedZip{false};
};

/** @brief 生成 32 位小写十六进制的 request_id。 */
QString generateLogRequestId();
bool isValidLogRequestId(const QString& requestId);

/**
 * @brief 构造 POST /api/download/prepare 的请求体。
 * @param requestId 为空时省略（接口可选）；非空必须是 32 位小写十六进制。
 */
bool buildLogPreparePayload(const QString& deviceId, const QVector<LogSelectedFile>& files,
                            const LogPrepareOptions& options, const QString& requestId,
                            QJsonObject* out, QString* error = nullptr);

struct LogPrepareResult
{
  QString id;
  QString url;          //!< 原样保存服务端返回的 url（直存时为 null）
  bool hasUrl{false};
  bool deferred{false};
};

bool parseLogPrepareResponse(const QJsonDocument& doc, LogPrepareResult* out,
                             QString* error = nullptr);

// ------------------------------------------------------------------ 状态 / 直存 saved
struct LogTaskProgress
{
  QString phase;
  qint64 filesTotal{-1};
  double elapsedSeconds{-1.0};
  double idleSeconds{-1.0};
  qint64 sentBytes{-1};
  qint64 totalBytes{-1};
};

struct LogSavedFile
{
  QString path;
  qint64 bytes{-1};
  QString sha256;
};

struct LogTaskStatus
{
  QString state;
  bool ready{false};
  bool hasError{false};
  QString error;
  LogTaskProgress progress;
  bool hasSaved{false};
  LogSavedFile saved;
};

bool parseLogTaskStatusResponse(const QJsonDocument& doc, LogTaskStatus* out,
                                QString* error = nullptr);

/** @brief failed / interrupted（以及服务端可能使用的 cancelled 拼写）。 */
bool logTaskStateIsFailure(const QString& state);
QString logTaskStateDisplayName(const QString& state);

bool isValidLogSha256(const QString& value);

/** @brief 验证 saved.path / saved.bytes / saved.sha256 字段（不访问服务器文件系统）。 */
bool validateLogSavedFile(const LogSavedFile& saved, QString* error = nullptr);

/** @brief 对直存结果做字段级核对；actualBytes/actualSha 仅在调用方拿得到时传入。 */
bool verifyLogSavedFile(const LogSavedFile& saved, qint64 actualBytes,
                        const QString& actualSha256, QString* error = nullptr);

// ------------------------------------------------------------------ 文件响应 / 完整性
/** @brief Accept-Ranges 是否包含 bytes；ETag 非空。两者同时成立才允许尝试续传。 */
bool logCanAttemptResume(const QByteArray& acceptRangesHeader, const QByteArray& etagHeader);

/** @brief ETag 去掉引号后若为 64 位十六进制，返回小写摘要；否则返回空。 */
QString logEtagSha256Candidate(const QByteArray& etagHeader);

/** @brief 解析 Content-Range: bytes N-M/T 的起点与总长；不是 bytes 范围时返回 false。 */
bool parseLogContentRange(const QByteArray& header, qint64* start, qint64* end = nullptr,
                          qint64* total = nullptr);

/** @brief 解析 Content-Disposition 的 filename* / filename。 */
QString parseLogContentDispositionFileName(const QByteArray& header);

/** @brief 只取文件名部分并替换 Windows 非法字符，不改变扩展名。 */
QString sanitizeLogDownloadFileName(const QString& suggested);

/** @brief 在 directory 中为一文件生成不覆盖已有文件的路径（重名时追加 (1)/(2)…）。 */
QString uniqueLogDownloadPath(const QString& directory, const QString& suggestedName);

/** @brief 从 JSON 错误响应里取 error/message（字符串或对象里的 message）。 */
QString extractLogServiceError(const QJsonDocument& doc);

// ------------------------------------------------------------------ 留存配置
constexpr qint64 kLogRetentionMaxBytes = 53687091200LL;  //!< 50 GiB
constexpr double kLogRetentionMaxDays = 365.0;
constexpr int kLogRetentionFreshWindowSeconds = 30;

struct LogRetentionPolicy
{
  bool valid{false};
  double days{0.0};
  qint64 maxBytes{0};
  QString revision;
  QJsonObject raw;
};

struct LogRetentionSnapshot
{
  bool available{false};
  bool hasState{false};
  LogRetentionPolicy configured;
  LogRetentionPolicy applied;
  QJsonObject stateRaw;
  QJsonObject rootRaw;

  bool hasAppliedAt{false};
  qint64 appliedAt{0};
  /** @brief 最近一次状态上报时间；优先接口里的 reported_at/last_*，回退 applied_at。 */
  bool hasReportTime{false};
  qint64 reportTime{0};

  bool pendingPresent{false};
  QJsonObject pendingRaw;
  QString pendingBase;
  QString pendingPolicyRevision;
  QString pendingResult;
  QString pendingError;
  bool hasPendingExpires{false};
  qint64 pendingExpires{0};

  QJsonObject cpuRaw;            //!< state.cpu
  QJsonValue recordingTopics;    //!< state.recording_topics（未返回时 Undefined）
};

/** @brief 解析 GET /api/admin/retention?device=...。JSON 可解析即返回 true。 */
bool parseLogRetentionResponse(const QJsonDocument& doc, LogRetentionSnapshot* out,
                               QString* error = nullptr);

/** @brief 空串（初始版本）或 32 位小写十六进制。 */
bool isValidLogRetentionRevision(const QString& revision);

/** @brief 距离最近一次状态上报的秒数；时间缺失返回 -1。 */
qint64 logRetentionReportAgeSeconds(const LogRetentionSnapshot& snapshot, qint64 nowSec);

bool logRetentionIsFresh(const LogRetentionSnapshot& snapshot, LogServiceEntry entry,
                         qint64 nowSec);

struct LogRetentionReadiness
{
  bool ready{false};
  QStringList reasons;
};

/** @brief 提交前必须同时满足的全部条件（含中央 30 秒新鲜度）。 */
LogRetentionReadiness evaluateLogRetentionReadiness(const LogRetentionSnapshot& snapshot,
                                                    LogServiceEntry entry, qint64 nowSec);

struct LogRetentionRecordingSettings
{
  bool supported{false};
  bool complete{false};
  QStringList disabledTopics;
  bool idleEnabled{false};
  double idleGraceMinutes{0.0};
  double idleSpeedThresholdMps{0.0};
  QStringList idleTopics;
};

/** @brief 从 state.recording_topics 及 state.configured/applied 提取当前录制话题策略。 */
LogRetentionRecordingSettings
logRetentionRecordingSettings(const LogRetentionSnapshot& snapshot);

struct LogRetentionCpuSettings
{
  bool present{false};
  qint64 maximum{-1};
  bool writable{false};
  bool busy{false};
  bool hasActual{false};
  qint64 actual{-1};
  bool canModify{false};
};

/** @brief 解析 state.cpu：maximum / writable / busy / actual。 */
LogRetentionCpuSettings logRetentionCpuSettings(const LogRetentionSnapshot& snapshot);

/** @brief 当前 state.applied 是否已含 protection_min_free_bytes（0..max 的整数）。 */
bool logRetentionHasProtectionField(const LogRetentionSnapshot& snapshot, qint64* value = nullptr);

/** @brief 从 state.configured.module_retention 取出现有模块表（无效则返回空对象）。 */
QJsonObject logRetentionModuleRetention(const LogRetentionSnapshot& snapshot);

/** @brief 中央写排队响应 / 局域网直接保存响应的本次目标 revision。 */
bool parseLogRetentionUpdateResponse(const QJsonDocument& doc, LogServiceEntry entry,
                                     QString* targetRevision, QString* error = nullptr);

/** @brief 从轮询状态取 pending.result（saved/conflict/expired/cpu_rejected）。 */
QString logRetentionPendingResult(const LogRetentionSnapshot& snapshot);

/**
 * @brief 确认一次留存提交是否已生效。
 *
 * 条件：available=true、pending=null、configured.revision 与 applied.revision
 * 都等于本次 POST 响应给出的 targetRevision。cpuWasChanged 时还核对
 * state.cpu.actual == cpuTarget。
 */
bool logRetentionIsConfirmed(const LogRetentionSnapshot& snapshot, const QString& targetRevision,
                             bool cpuWasChanged = false, qint64 cpuTarget = 0,
                             QString* blockedReason = nullptr);

struct LogRetentionUpdatePlan
{
  QString deviceId;
  QString revision;             //!< state.configured.revision 原值
  double days{0.0};             //!< 0..365，允许小数；0 关闭按天数清理
  qint64 maxBytes{0};           //!< 0..50 GiB 整数；0 实际按 50 GiB

  bool includeModuleRetention{false};
  QJsonObject moduleRetention;  //!< 整体替换；{} 清空

  bool includeProtectionMinFreeBytes{false};
  qint64 protectionMinFreeBytes{0};

  bool includeRecordingTopics{false};
  QStringList disabledTopics;
  bool idleEnabled{false};
  double idleGraceMinutes{0.0};
  double idleSpeedThresholdMps{0.0};
  QStringList idleTopics;

  bool includeCpuLimit{false};
  int cpuLimitPercent{0};       //!< 0 或 [2, state.cpu.maximum]
};

/**
 * @brief 校验并构造 POST /api/admin/retention 请求体。
 *
 * 核心四项 device_id/revision/days/max_bytes 始终携带；可选字段只在 plan 的
 * include* 为 true 时提交，且受 snapshot 的当前能力状态约束。
 */
bool validateLogRetentionUpdatePlan(const LogRetentionUpdatePlan& plan,
                                    const LogRetentionSnapshot& snapshot,
                                    LogServiceEntry entry, qint64 nowSec,
                                    QStringList* errors, QJsonObject* payload = nullptr);

}  // namespace protocol
}  // namespace ant_ui

#endif  // ANT_UI_PROTOCOL_LOG_SERVICE_API_H

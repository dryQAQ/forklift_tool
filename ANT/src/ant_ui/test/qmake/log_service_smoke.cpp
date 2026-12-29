// 行车日志 HTTP 接口纯逻辑冒烟：验证字段解析、请求体、留存前置条件与文件响应规则。
#include "ant_ui/protocol/log_service_api.h"
#include "ant_ui/ui/log_server_settings.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QTemporaryDir>

#include <cstdio>

using namespace ant_ui::protocol;

namespace
{
int failures = 0;
int checks = 0;

void check(bool condition, const QString& what)
{
  ++checks;
  if (!condition)
  {
    ++failures;
    std::fprintf(stderr, "FAIL: %s\n", what.toUtf8().constData());
  }
}

QJsonDocument json(const char* text)
{
  return QJsonDocument::fromJson(QByteArray(text));
}

QJsonDocument json(const QJsonObject& object)
{
  return QJsonDocument(object);
}

const QString kTarget = QStringLiteral("0123456789abcdef0123456789abcdef");
const QString kOther = QStringLiteral("fedcba9876543210fedcba9876543210");
const QString kSha = kTarget + kOther;

QStringList reasonsText(const QStringList& list)
{
  return list;
}

LogRetentionSnapshot retention(const QByteArray& extraState = QByteArray(),
                               const QByteArray& prefix = QByteArray(),
                               const QByteArray& suffix = QByteArray())
{
  QByteArray text = "{";
  text += prefix;
  if (!prefix.isEmpty())
  {
    text += ",";
  }
  text += "\"available\":true,\"state\":{\"configured\":{\"days\":3,\"max_bytes\":53687091200,\"revision\":\"\"},\"applied\":{\"days\":3,\"max_bytes\":53687091200,\"revision\":\"\"},\"applied_at\":1000";
  text += extraState;
  text += "},\"pending\":null";
  text += suffix;
  text += "}";
  LogRetentionSnapshot out;
  QString error;
  if (!parseLogRetentionResponse(QJsonDocument::fromJson(text), &out, &error))
  {
    std::fprintf(stderr, "internal: parse retention fixture failed: %s\n", error.toUtf8().constData());
  }
  return out;
}

void testUrl()
{
  QUrl url;
  QString error;
  check(normalizeLogServiceBaseUrl(QStringLiteral(" 192.168.1.20 "),
                                   LogServiceEntry::Central, &url, &error),
        QStringLiteral("裸 IP 规范化为中央入口"));
  check(url.toString() == QStringLiteral("http://192.168.1.20:32180"), QStringLiteral("中央默认端口 32180"));
  check(normalizeLogServiceBaseUrl(QStringLiteral("192.168.1.20"),
                                   LogServiceEntry::VehicleLan, &url, &error),
        QStringLiteral("裸 IP 规范化为车端入口"));
  check(url.toString() == QStringLiteral("http://192.168.1.20:32181"), QStringLiteral("车端默认端口 32181"));
  check(normalizeLogServiceBaseUrl(QStringLiteral("192.168.124.89"),
                                   LogServiceEntry::VehicleLanWired, &url, &error),
        QStringLiteral("网线传输入口接受裸车体 IP"));
  check(url.toString() == QStringLiteral("http://192.168.124.89:32181") &&
            logServiceDefaultPort(LogServiceEntry::VehicleLanWired) == 32181,
        QStringLiteral("网线传输走车端同一接口，默认端口 32181"));
  check(logServiceEntryName(LogServiceEntry::VehicleLanWired) == QStringLiteral("网线传输") &&
            logServiceEntryUsesVehicleLan(LogServiceEntry::VehicleLanWired) &&
            logServiceEntryUsesVehicleLan(LogServiceEntry::VehicleLan) &&
            !logServiceEntryUsesVehicleLan(LogServiceEntry::Central),
        QStringLiteral("网线传输属于车端入口（只能操作本车、不可中央直存）"));
  check(normalizeLogServiceBaseUrl(QStringLiteral("https://logs.example.test/proxy/logs/"),
                                   LogServiceEntry::Central, &url, &error),
        QStringLiteral("代理 HTTPS 完整地址允许"));
  check(url.toString() == QStringLiteral("https://logs.example.test/proxy/logs"),
        QStringLiteral("HTTPS 不补默认端口、去末尾斜杠"));
  check(normalizeLogServiceBaseUrl(QStringLiteral("http://host:8080"), LogServiceEntry::Central,
                                   &url, &error),
        QStringLiteral("显式 http 端口保留"));
  check(url.port() == 8080, QStringLiteral("代理端口不变"));
  check(!normalizeLogServiceBaseUrl(QStringLiteral("ftp://host"), LogServiceEntry::Central, &url,
                                    &error) &&
            !error.isEmpty(),
        QStringLiteral("非 HTTP 协议拒绝"));
  check(!normalizeLogServiceBaseUrl(QStringLiteral("http://u:p@host"), LogServiceEntry::Central,
                                    &url, &error),
        QStringLiteral("URL 内嵌凭据拒绝"));
  check(!normalizeLogServiceBaseUrl(QStringLiteral("http://host?x=1"), LogServiceEntry::Central,
                                    &url, &error),
        QStringLiteral("Base URL 查询串拒绝"));
  check(!normalizeLogServiceBaseUrl(QStringLiteral("   "), LogServiceEntry::Central, &url, &error),
        QStringLiteral("空地址拒绝"));

  const QUrl prefix(QStringLiteral("https://proxy.example.test/logs/api"));
  check(resolveLogServiceUrl(prefix, QStringLiteral("/api/download/file/abc")).toString() ==
            QStringLiteral("https://proxy.example.test/logs/api/api/download/file/abc"),
        QStringLiteral("相对地址保留入口路径前缀"));
  check(resolveLogServiceUrl(prefix, QStringLiteral("api/catalog?device=a%2Fb")).toString() ==
            QStringLiteral("https://proxy.example.test/logs/api/api/catalog?device=a%2Fb"),
        QStringLiteral("相对查询串保留"));
  check(resolveLogServiceUrl(prefix, QStringLiteral("https://other/x")).toString() ==
            QStringLiteral("https://other/x"),
        QStringLiteral("绝对地址原样支持"));
}

void testLoginDevicesCatalog()
{
  LogLoginInfo login;
  QString error;
  check(parseLogLoginResponse(json("{\"name\":\"reader\",\"admin\":false}"), &login, &error),
        QStringLiteral("登录响应解析"));
  check(login.name == QStringLiteral("reader") && !login.admin, QStringLiteral("登录字段"));
  check(!parseLogLoginResponse(json("[]"), &login, &error), QStringLiteral("登录响应必须是对象"));

  QVector<LogDevice> devices;
  check(parseLogDevicesResponse(json("[{\"id\":\"vehicle-03\",\"name\":\"三号车\"},{\"id\":\"v2\"}]"),
                                &devices, &error),
        QStringLiteral("车辆数组解析"));
  check(devices.size() == 2 && devices.at(0).id == QStringLiteral("vehicle-03") &&
            devices.at(0).name == QStringLiteral("三号车") &&
            devices.at(1).name == QStringLiteral("v2"),
        QStringLiteral("车辆 id/name 来自响应"));
  check(parseLogDevicesResponse(json("{\"devices\":[{\"id\":\"a\"}]}"), &devices, &error),
        QStringLiteral("兼容 devices 包装"));
  check(!parseLogDevicesResponse(json("{\"x\":1}"), &devices, &error),
        QStringLiteral("车辆列表非数组拒绝"));
  check(!parseLogDevicesResponse(json("[{\"id\":3}]"), &devices, &error),
        QStringLiteral("车辆 id 非字符串拒绝"));

  const char* catalogText =
      "{\"device_id\":\"vehicle-03\",\"online\":true,\"server_archive_saving\":true,"
      "\"packages\":[{\"bucket\":1795151400,\"start\":1795151340,\"end\":1795151700,"
      "\"modules\":{\"control\":131072,\"system\":65536}},"
      "{\"bucket\":1795152000,\"start\":1795151700,\"end\":1795152300,"
      "\"modules\":[\"system\",\"perception\"]}]}";
  LogCatalog catalog;
  check(parseLogCatalogResponse(json(catalogText), &catalog, &error), QStringLiteral("目录解析"));
  check(catalog.online && catalog.serverArchiveSaving &&
            catalog.deviceId == QStringLiteral("vehicle-03"),
        QStringLiteral("目录能力字段"));
  check(catalog.packages.size() == 2, QStringLiteral("两个时间包"));
  check(catalog.packages.at(0).bucket == 1795151400LL &&
            catalog.packages.at(0).start == 1795151340LL &&
            catalog.packages.at(0).end == 1795151700LL,
        QStringLiteral("bucket/start/end 保持原值"));
  check(catalog.packages.at(0).modules.size() == 2 &&
            catalog.packages.at(0).modules.at(0).name == QStringLiteral("control") &&
            catalog.packages.at(0).modules.at(0).bytes == 131072,
        QStringLiteral("新目录对象模块含字节数"));
  check(catalog.packages.at(1).modules.size() == 2 &&
            catalog.packages.at(1).modules.at(0).bytes == -1,
        QStringLiteral("旧目录数组模块无大小"));
  check(!parseLogCatalogResponse(json("{\"packages\":[{\"bucket\":\"x\"}]}"), &catalog, &error),
        QStringLiteral("bucket 非整数拒绝"));
  check(!parseLogCatalogResponse(json("{\"packages\":[{\"bucket\":1,\"modules\":{\"system\":\"x\"}}]}"),
                                 &catalog, &error),
        QStringLiteral("模块大小非数字拒绝"));
}

void testPrepareAndStatus()
{
  const QString requestId = generateLogRequestId();
  check(requestId.size() == 32 && isValidLogRequestId(requestId),
        QStringLiteral("request_id 32 位小写十六进制"));
  check(requestId != generateLogRequestId(), QStringLiteral("request_id 每次新生成"));
  check(!isValidLogRequestId(QStringLiteral("0123456789ABCDEF0123456789ABCDEF")),
        QStringLiteral("request_id 大写拒绝"));
  check(!isValidLogRequestId(QStringLiteral("abc")), QStringLiteral("request_id 长度不足拒绝"));

  QVector<LogSelectedFile> files;
  files.append(LogSelectedFile{1795151400LL, QStringLiteral("system")});
  files.append(LogSelectedFile{1795151400LL, QStringLiteral("control")});
  files.append(LogSelectedFile{1795151420LL, QStringLiteral("system")});
  QJsonObject payload;
  QString error;
  LogPrepareOptions options;
  check(buildLogPreparePayload(QStringLiteral("vehicle-03"), files, options, requestId,
                               &payload, &error),
        QStringLiteral("普通下载 payload"));
  check(payload.value(QStringLiteral("device_id")).toString() == QStringLiteral("vehicle-03"),
        QStringLiteral("device_id 原值"));
  check(payload.value(QStringLiteral("request_id")).toString() == requestId,
        QStringLiteral("request_id 携带"));
  check(!payload.contains(QStringLiteral("save_to_server")) &&
            !payload.contains(QStringLiteral("prefer_closed_zip")),
        QStringLiteral("普通下载不带直存开关"));
  check(!payload.contains(QStringLiteral("api_key")) &&
            !payload.contains(QStringLiteral("callback")),
        QStringLiteral("不增加文档外鉴权/回调字段"));
  const QJsonArray fileArray = payload.value(QStringLiteral("files")).toArray();
  check(fileArray.size() == 3 &&
            fileArray.at(0).toObject().value(QStringLiteral("bucket")).toDouble() ==
                1795151400.0 &&
            fileArray.at(1).toObject().value(QStringLiteral("module")).toString() ==
                QStringLiteral("control"),
        QStringLiteral("files 保留 bucket 整数 / module 原值"));
  check(!payload.value(QStringLiteral("device_id")).toString().contains(QLatin1Char('\n')),
        QStringLiteral("device_id 未被 URL 编码污染"));

  options.saveToServer = true;
  check(buildLogPreparePayload(QStringLiteral("vehicle-03"), files, options, requestId, &payload,
                               &error),
        QStringLiteral("直存 payload"));
  check(payload.value(QStringLiteral("save_to_server")).toBool() == true &&
            !payload.contains(QStringLiteral("prefer_closed_zip")),
        QStringLiteral("直存带 save_to_server，未选原始 ZIP 不带 prefer"));
  options.preferClosedZip = true;
  check(buildLogPreparePayload(QStringLiteral("vehicle-03"), files, options, requestId, &payload,
                               &error) &&
            payload.value(QStringLiteral("prefer_closed_zip")).toBool(),
        QStringLiteral("直存可选 prefer_closed_zip"));
  options.saveToServer = false;
  check(!buildLogPreparePayload(QStringLiteral("vehicle-03"), files, options, requestId, &payload,
                                &error),
        QStringLiteral("非直存不得带 prefer_closed_zip"));

  QVector<LogSelectedFile> duplicate;
  duplicate.append(files.at(0));
  duplicate.append(files.at(0));
  check(!buildLogPreparePayload(QStringLiteral("v"), duplicate, LogPrepareOptions(),
                                requestId, &payload, &error),
        QStringLiteral("重复 bucket+module 拒绝"));
  check(!buildLogPreparePayload(QStringLiteral("v"), QVector<LogSelectedFile>(),
                                LogPrepareOptions(), requestId, &payload, &error),
        QStringLiteral("空 files 拒绝"));
  check(!buildLogPreparePayload(QStringLiteral("v"), files, LogPrepareOptions(),
                                QStringLiteral("bad"), &payload, &error),
        QStringLiteral("非法 request_id 拒绝"));
  check(buildLogPreparePayload(QStringLiteral("v"), files, LogPrepareOptions(), QString(),
                               &payload, &error),
        QStringLiteral("request_id 可选"));

  LogPrepareResult prepared;
  check(parseLogPrepareResponse(json("{\"id\":\"task-1\",\"url\":\"/api/download/file/task-1\",\"deferred\":true}"),
                                &prepared, &error),
        QStringLiteral("prepare 响应解析"));
  check(prepared.id == QStringLiteral("task-1") &&
            prepared.url == QStringLiteral("/api/download/file/task-1") &&
            prepared.deferred && prepared.hasUrl,
        QStringLiteral("prepare 相对 url/deferred"));
  check(parseLogPrepareResponse(json("{\"id\":\"task-2\",\"url\":null,\"deferred\":true}"),
                                &prepared, &error) &&
            !prepared.hasUrl && prepared.url.isEmpty(),
        QStringLiteral("直存 url=null 不算有 URL"));
  check(!parseLogPrepareResponse(json("{\"url\":\"x\"}"), &prepared, &error),
        QStringLiteral("prepare 缺 id 拒绝"));

  LogTaskStatus status;
  check(parseLogTaskStatusResponse(json("{\"state\":\"preparing\",\"ready\":false,\"error\":null,"
                                        "\"progress\":{\"phase\":\"packing\",\"files_total\":1,"
                                        "\"elapsed_seconds\":3,\"idle_seconds\":0}}"),
                                   &status, &error),
        QStringLiteral("status 解析"));
  check(status.state == QStringLiteral("preparing") && !status.ready && !status.hasError &&
            status.progress.phase == QStringLiteral("packing") &&
            status.progress.filesTotal == 1 && status.progress.elapsedSeconds == 3.0,
        QStringLiteral("status 字段"));
  check(parseLogTaskStatusResponse(json("{\"state\":\"sending\",\"ready\":true,"
                                        "\"progress\":{\"phase\":\"sending\",\"sent_bytes\":1024,"
                                        "\"total_bytes\":4096}}"),
                                   &status, &error) &&
            status.ready && status.progress.sentBytes == 1024 &&
            status.progress.totalBytes == 4096,
        QStringLiteral("sending 字节计数"));
  check(parseLogTaskStatusResponse(json("{\"state\":\"failed\",\"ready\":false,"
                                        "\"error\":\"下载已取消\"}"),
                                   &status, &error) &&
            logTaskStateIsFailure(status.state) && status.hasError &&
            status.error == QStringLiteral("下载已取消"),
        QStringLiteral("failed + 下载已取消"));
  check(parseLogTaskStatusResponse(json("{\"state\":\"done\",\"ready\":true,"
                                        "\"saved\":{\"path\":\"/srv/logs/a.drive.json.gz\","
                                        "\"bytes\":123,\"sha256\":\"" +
                                        kSha.toUtf8() + "\"}}"),
                                   &status, &error),
        QStringLiteral("直存 done 解析"));
  check(status.hasSaved && status.saved.path == QStringLiteral("/srv/logs/a.drive.json.gz") &&
            status.saved.bytes == 123 && isValidLogSha256(status.saved.sha256) &&
            validateLogSavedFile(status.saved, &error),
        QStringLiteral("saved 三字段"));
  LogSavedFile broken = status.saved;
  broken.sha256.clear();
  check(!validateLogSavedFile(broken, &error), QStringLiteral("saved 缺 sha256 拒绝"));
  check(!verifyLogSavedFile(status.saved, 124, QString(), &error),
        QStringLiteral("saved 字节数不一致拒绝"));
  check(!verifyLogSavedFile(status.saved, 123, kOther, &error),
        QStringLiteral("saved 摘要不一致拒绝"));
  check(verifyLogSavedFile(status.saved, 123, kSha.toUpper(), &error),
        QStringLiteral("saved 摘要大小写不敏感相等"));
  check(logTaskStateDisplayName(QStringLiteral("waiting")).contains(QStringLiteral("waiting")),
        QStringLiteral("状态中文描述"));
}

void testFileHelpers()
{
  check(logCanAttemptResume("bytes", "\"abc\""), QStringLiteral("Accept-Ranges bytes + ETag 可续传"));
  check(logCanAttemptResume(" BYTES ", "x"), QStringLiteral("Accept-Ranges 大小写/空白兼容"));
  check(!logCanAttemptResume("none", "\"abc\""), QStringLiteral("无 bytes 不可续传"));
  check(!logCanAttemptResume("bytes", ""), QStringLiteral("无 ETag 不可续传"));
  check(!logCanAttemptResume("bytes", "   "), QStringLiteral("空 ETag 不可续传"));
  check(logEtagSha256Candidate("\"" + kSha.toUtf8() + "\"") == kSha,
        QStringLiteral("ETag 去双引号得到 SHA-256"));
  check(logEtagSha256Candidate("W/\"" + kSha.toUtf8() + "\"").isEmpty(),
        QStringLiteral("弱 ETag 不作摘要比对"));
  check(logEtagSha256Candidate("\"not-a-hex-digest\"").isEmpty(),
        QStringLiteral("非摘要 ETag 不误当 SHA-256"));

  qint64 start = -1, end = -1, total = -1;
  check(parseLogContentRange("bytes 1048576-2097151/2097152", &start, &end, &total) &&
            start == 1048576 && end == 2097151 && total == 2097152,
        QStringLiteral("Content-Range 206 解析"));
  check(parseLogContentRange("bytes 5-9/*", &start, &end, &total) && start == 5 && total == -1,
        QStringLiteral("Content-Range 总长 * 兼容"));
  check(!parseLogContentRange("bytes */100", &start, &end, &total),
        QStringLiteral("Content-Range 416 不接受为 206"));

  check(parseLogContentDispositionFileName(
            "attachment; filename=\"vehicle-03_system.drive.json.gz\"") ==
            QStringLiteral("vehicle-03_system.drive.json.gz"),
        QStringLiteral("Content-Disposition filename"));
  check(parseLogContentDispositionFileName(
            "attachment; filename=\"fallback.gz\"; filename*=UTF-8''%E8%BD%A6%E8%BE%86-03.drive.json.gz") ==
            QStringLiteral("车辆-03.drive.json.gz"),
        QStringLiteral("Content-Disposition filename* 优先"));
  check(parseLogContentDispositionFileName("inline") .isEmpty(),
        QStringLiteral("无 filename 返回空"));
  check(sanitizeLogDownloadFileName(QStringLiteral("../a<b>:c?.gz")) ==
            QStringLiteral("a_b__c_.gz"),
        QStringLiteral("文件名清洗保留扩展名"));
  check(sanitizeLogDownloadFileName(QStringLiteral("CON.txt")) == QStringLiteral("_CON.txt"),
        QStringLiteral("Windows 保留名加前缀"));

  QTemporaryDir temp;
  check(temp.isValid(), QStringLiteral("临时目录"));
  const QString first = uniqueLogDownloadPath(temp.path(), QStringLiteral("a.drive.json.gz"));
  QFile initial(first);
  check(initial.open(QIODevice::WriteOnly), QStringLiteral("写占用文件"));
  initial.write("x");
  initial.close();
  const QString second = uniqueLogDownloadPath(temp.path(), QStringLiteral("a.drive.json.gz"));
  check(second == QDir(temp.path()).filePath(QStringLiteral("a (1).drive.json.gz")),
        QStringLiteral("重名文件追加 (1) 不覆盖"));
  check(!QFileInfo::exists(second), QStringLiteral("新路径不存在"));
}

void testRetentionParsingReadiness()
{
  LogRetentionSnapshot snapshot;
  QString error;
  check(parseLogRetentionResponse(json(
            "{\"available\":true,\"state\":{"
            "\"configured\":{\"days\":3,\"max_bytes\":53687091200,\"revision\":\"\"},"
            "\"applied\":{\"days\":3,\"max_bytes\":53687091200,\"revision\":\"\"},"
            "\"applied_at\":1000,\"cpu\":{\"maximum\":200,\"writable\":true,\"busy\":false,"
            "\"actual\":50},"
            "\"recording_topics\":{\"disabled_topics\":[\"/a\"],\"idle_enabled\":true,"
            "\"idle_grace_minutes\":5,\"idle_speed_threshold_mps\":0.02,"
            "\"idle_topics\":[\"/mqtt/status\"]}},"
            "\"pending\":null}"),
          &snapshot, &error),
        QStringLiteral("完整留存状态解析"));
  check(snapshot.available && snapshot.hasState && snapshot.configured.valid &&
            snapshot.applied.valid && snapshot.configured.raw == snapshot.applied.raw,
        QStringLiteral("configured/applied 初始一致"));
  check(snapshot.hasAppliedAt && snapshot.appliedAt == 1000 && snapshot.reportTime == 1000,
        QStringLiteral("applied_at / reportTime"));
  check(!snapshot.pendingPresent, QStringLiteral("pending null"));
  check(evaluateLogRetentionReadiness(snapshot, LogServiceEntry::Central, 1029).ready,
        QStringLiteral("中央 29 秒新鲜度可提交"));
  check(!evaluateLogRetentionReadiness(snapshot, LogServiceEntry::Central, 1030).ready,
        QStringLiteral("中央 30 秒不新鲜不可提交"));
  check(evaluateLogRetentionReadiness(snapshot, LogServiceEntry::VehicleLan, 999999).ready,
        QStringLiteral("车端无 30 秒要求"));
  check(!evaluateLogRetentionReadiness(snapshot, LogServiceEntry::Central, 900).ready,
        QStringLiteral("未来时间不算新鲜"));

  LogRetentionSnapshot stale = snapshot;
  stale.available = false;
  check(!evaluateLogRetentionReadiness(stale, LogServiceEntry::VehicleLan, 1000).ready &&
            !evaluateLogRetentionReadiness(stale, LogServiceEntry::VehicleLan, 1000).reasons.isEmpty(),
        QStringLiteral("available=false 阻止提交"));

  LogRetentionSnapshot mismatch = snapshot;
  mismatch.applied.days = 4;
  mismatch.applied.raw.insert(QStringLiteral("days"), 4);
  check(!evaluateLogRetentionReadiness(mismatch, LogServiceEntry::VehicleLan, 1000).ready,
        QStringLiteral("configured/applied 不一致阻止提交"));
  LogRetentionSnapshot pending = retention();
  pending.pendingPresent = true;
  check(!evaluateLogRetentionReadiness(pending, LogServiceEntry::VehicleLan, 1000).ready,
        QStringLiteral("pending 不为 null 阻止提交"));
  LogRetentionSnapshot revdiff = snapshot;
  revdiff.applied.revision = kTarget;
  revdiff.applied.raw.insert(QStringLiteral("revision"), kTarget);
  check(!evaluateLogRetentionReadiness(revdiff, LogServiceEntry::VehicleLan, 1000).ready,
        QStringLiteral("revision 不一致也属于 configured/applied 不一致"));

  check(snapshot.configured.days == 3.0 &&
            snapshot.configured.maxBytes == 53687091200LL,
        QStringLiteral("配置字段派发正确"));
  const LogRetentionCpuSettings cpu = logRetentionCpuSettings(snapshot);
  check(cpu.present && cpu.maximum == 200 && cpu.writable && !cpu.busy &&
            cpu.hasActual && cpu.actual == 50 && cpu.canModify,
        QStringLiteral("CPU 状态解析"));
  const LogRetentionRecordingSettings recording = logRetentionRecordingSettings(snapshot);
  check(recording.supported && recording.complete && recording.disabledTopics ==
                                              QStringList{QStringLiteral("/a")} &&
            recording.idleEnabled && recording.idleGraceMinutes == 5.0 &&
            recording.idleSpeedThresholdMps == 0.02 &&
            recording.idleTopics == QStringList{QStringLiteral("/mqtt/status")},
        QStringLiteral("录制话题可选状态解析"));

  LogRetentionSnapshot withPending;
  check(parseLogRetentionResponse(json(
            "{\"available\":true,\"state\":{"
            "\"configured\":{\"days\":7,\"max_bytes\":21474836480,\"revision\":\"" +
            kTarget.toUtf8() +
            "\"},\"applied\":{\"days\":3,\"max_bytes\":21474836480,\"revision\":\"\"},"
            "\"applied_at\":1795151700},"
            "\"pending\":{\"base\":\"\",\"policy\":{\"days\":7,\"max_bytes\":21474836480,"
            "\"revision\":\"" +
            kTarget.toUtf8() +
            "\"},\"expires\":1795151820,\"result\":\"conflict\"}}"),
          &withPending, &error),
        QStringLiteral("中央排队响应解析"));
  check(withPending.pendingPresent && withPending.pendingPolicyRevision == kTarget &&
            withPending.pendingBase.isEmpty() && withPending.hasPendingExpires &&
            withPending.pendingExpires == 1795151820 &&
            logRetentionPendingResult(withPending) == QStringLiteral("conflict"),
        QStringLiteral("pending.base/policy.revision/expires/result"));
  check(!evaluateLogRetentionReadiness(withPending, LogServiceEntry::Central, 1795151701).ready,
        QStringLiteral("pending 指令未完成不可提交"));
}

void testRetentionPlan()
{
  LogRetentionSnapshot snapshot = retention();
  QString error;
  LogRetentionUpdatePlan plan;
  plan.deviceId = QStringLiteral("vehicle-03");
  plan.revision = QString();
  plan.days = 7.0;
  plan.maxBytes = 21474836480LL;
  QStringList errors;
  QJsonObject payload;
  check(validateLogRetentionUpdatePlan(plan, snapshot, LogServiceEntry::VehicleLan, 1000,
                                      &errors, &payload),
        QStringLiteral("核心四字段留存修改可提交：%1").arg(errors.join(QStringLiteral("；"))));
  check(payload.size() == 4 && payload.contains(QStringLiteral("device_id")) &&
            payload.contains(QStringLiteral("revision")) &&
            payload.contains(QStringLiteral("days")) &&
            payload.contains(QStringLiteral("max_bytes")),
        QStringLiteral("最小 POST 必带 device_id/revision/days/max_bytes 四项"));
  check(payload.value(QStringLiteral("revision")).toString().isEmpty(),
        QStringLiteral("初始 revision 空串原样携带"));
  check(payload.value(QStringLiteral("max_bytes")).toDouble() == 21474836480.0,
        QStringLiteral("max_bytes 大整数写入"));

  plan.days = 0.0;
  plan.maxBytes = 0;
  check(validateLogRetentionUpdatePlan(plan, snapshot, LogServiceEntry::VehicleLan, 1000,
                                      &errors, &payload),
        QStringLiteral("days=0 / max_bytes=0 边界允许"));
  plan.days = 0.5;
  plan.maxBytes = kLogRetentionMaxBytes;
  check(validateLogRetentionUpdatePlan(plan, snapshot, LogServiceEntry::VehicleLan, 1000,
                                      &errors, &payload),
        QStringLiteral("days 小数与 max_bytes 上限允许"));
  plan.days = 365.0;
  check(validateLogRetentionUpdatePlan(plan, snapshot, LogServiceEntry::VehicleLan, 1000,
                                      &errors, &payload),
        QStringLiteral("days=365 边界允许"));
  plan.days = 365.01;
  check(!validateLogRetentionUpdatePlan(plan, snapshot, LogServiceEntry::VehicleLan, 1000,
                                       &errors, &payload),
        QStringLiteral("days>365 拒绝"));
  plan.days = -0.1;
  check(!validateLogRetentionUpdatePlan(plan, snapshot, LogServiceEntry::VehicleLan, 1000,
                                       &errors, &payload),
        QStringLiteral("days<0 拒绝"));
  plan.days = 7.0;
  plan.maxBytes = kLogRetentionMaxBytes + 1;
  check(!validateLogRetentionUpdatePlan(plan, snapshot, LogServiceEntry::VehicleLan, 1000,
                                       &errors, &payload),
        QStringLiteral("max_bytes>50GiB 拒绝"));
  plan.maxBytes = 21474836480LL;
  plan.revision = kOther;
  check(!validateLogRetentionUpdatePlan(plan, snapshot, LogServiceEntry::VehicleLan, 1000,
                                       &errors, &payload),
        QStringLiteral("revision 非当前 configured.revision 拒绝"));
  plan.revision.clear();

  check(!validateLogRetentionUpdatePlan(plan, snapshot, LogServiceEntry::Central, 1030,
                                       &errors, &payload),
        QStringLiteral("中央过期状态禁止 POST"));
  check(validateLogRetentionUpdatePlan(plan, snapshot, LogServiceEntry::Central, 1029,
                                       &errors, &payload),
        QStringLiteral("中央新鲜状态允许 POST"));

  snapshot.configured.revision = kTarget;
  snapshot.configured.raw.insert(QStringLiteral("revision"), kTarget);
  snapshot.applied.revision = kTarget;
  snapshot.applied.raw.insert(QStringLiteral("revision"), kTarget);
  plan.revision = kTarget;
  plan.days = 7.0;
  plan.includeModuleRetention = true;
  QJsonObject perception{{QStringLiteral("days"), 2.0},
                         {QStringLiteral("max_bytes"), 4294967296.0}};
  plan.moduleRetention.insert(QStringLiteral("perception"), perception);
  check(validateLogRetentionUpdatePlan(plan, snapshot, LogServiceEntry::VehicleLan, 1000,
                                      &errors, &payload) &&
            payload.value(QStringLiteral("module_retention")).toObject() == plan.moduleRetention,
        QStringLiteral("可选 module_retention 全量提交"));
  plan.moduleRetention = QJsonObject();
  check(validateLogRetentionUpdatePlan(plan, snapshot, LogServiceEntry::VehicleLan, 1000,
                                      &errors, &payload) &&
            payload.value(QStringLiteral("module_retention")).toObject().isEmpty(),
        QStringLiteral("module_retention={} 清空允许"));
  plan.moduleRetention.insert(QStringLiteral("bad"), perception);
  check(!validateLogRetentionUpdatePlan(plan, snapshot, LogServiceEntry::VehicleLan, 1000,
                                       &errors, &payload),
        QStringLiteral("未知模块名拒绝"));
  plan.moduleRetention = QJsonObject{{QStringLiteral("system"),
                                      QJsonObject{{QStringLiteral("days"), 1.0}}}};
  check(!validateLogRetentionUpdatePlan(plan, snapshot, LogServiceEntry::VehicleLan, 1000,
                                       &errors, &payload),
        QStringLiteral("模块缺 max_bytes 拒绝"));
  plan.includeModuleRetention = false;

  plan.includeProtectionMinFreeBytes = true;
  plan.protectionMinFreeBytes = 3221225472LL;
  check(!validateLogRetentionUpdatePlan(plan, snapshot, LogServiceEntry::VehicleLan, 1000,
                                       &errors, &payload),
        QStringLiteral("state.applied 无 protection 字段时不得提交"));
  snapshot.applied.raw.insert(QStringLiteral("protection_min_free_bytes"), 0.0);
  snapshot.configured.raw.insert(QStringLiteral("protection_min_free_bytes"), 0.0);
  check(logRetentionHasProtectionField(snapshot) &&
            validateLogRetentionUpdatePlan(plan, snapshot, LogServiceEntry::VehicleLan, 1000,
                                           &errors, &payload) &&
            payload.value(QStringLiteral("protection_min_free_bytes")).toDouble() ==
                3221225472.0,
        QStringLiteral("applied 含 protection 字段后可提交"));
  plan.protectionMinFreeBytes = kLogRetentionMaxBytes + 1;
  check(!validateLogRetentionUpdatePlan(plan, snapshot, LogServiceEntry::VehicleLan, 1000,
                                       &errors, &payload),
        QStringLiteral("protection 上限校验"));
  plan.includeProtectionMinFreeBytes = false;

  plan.includeRecordingTopics = true;
  plan.disabledTopics = QStringList{QStringLiteral("/chassis/a")};
  plan.idleTopics = QStringList{QStringLiteral("/mqtt/status")};
  plan.idleEnabled = true;
  plan.idleGraceMinutes = 5.0;
  plan.idleSpeedThresholdMps = 0.02;
  check(!validateLogRetentionUpdatePlan(plan, snapshot, LogServiceEntry::VehicleLan, 1000,
                                       &errors, &payload),
        QStringLiteral("state.recording_topics 缺失时不得提交录制字段"));
  snapshot.recordingTopics = QJsonObject();
  check(validateLogRetentionUpdatePlan(plan, snapshot, LogServiceEntry::VehicleLan, 1000,
                                       &errors, &payload),
        QStringLiteral("recording 能力声明后可提交：%1").arg(errors.join(QStringLiteral("；"))));
  check(payload.contains(QStringLiteral("disabled_topics")) &&
            payload.contains(QStringLiteral("idle_enabled")) &&
            payload.contains(QStringLiteral("idle_grace_minutes")) &&
            payload.contains(QStringLiteral("idle_speed_threshold_mps")) &&
            payload.contains(QStringLiteral("idle_topics")),
        QStringLiteral("录制字段整体提交（含 idle 四字段一起）"));
  check(payload.value(QStringLiteral("idle_topics")).toArray().size() == 1,
        QStringLiteral("idle_topics 空表也必须显式给出"));
  plan.disabledTopics = QStringList{QStringLiteral("/x"), QStringLiteral("/x")};
  check(!validateLogRetentionUpdatePlan(plan, snapshot, LogServiceEntry::VehicleLan, 1000,
                                       &errors, &payload),
        QStringLiteral("disabled_topics 重复拒绝"));
  plan.disabledTopics = QStringList{QStringLiteral("relative/topic")};
  check(!validateLogRetentionUpdatePlan(plan, snapshot, LogServiceEntry::VehicleLan, 1000,
                                       &errors, &payload),
        QStringLiteral("非绝对话题名拒绝"));
  plan.disabledTopics = QStringList{QStringLiteral("/mqtt/status")};
  plan.idleTopics = QStringList{QStringLiteral("/mqtt/status")};
  check(!validateLogRetentionUpdatePlan(plan, snapshot, LogServiceEntry::VehicleLan, 1000,
                                       &errors, &payload),
        QStringLiteral("idle_topics 与 disabled_topics 重叠拒绝"));
  plan.disabledTopics.clear();
  plan.idleTopics.clear();
  plan.idleGraceMinutes = 120.0;
  plan.idleSpeedThresholdMps = 0.5;
  check(validateLogRetentionUpdatePlan(plan, snapshot, LogServiceEntry::VehicleLan, 1000,
                                       &errors, &payload),
        QStringLiteral("idle 边界 120 / 0.5 允许"));
  plan.idleGraceMinutes = 120.1;
  check(!validateLogRetentionUpdatePlan(plan, snapshot, LogServiceEntry::VehicleLan, 1000,
                                       &errors, &payload),
        QStringLiteral("idle_grace_minutes>120 拒绝"));
  plan.idleGraceMinutes = 5.0;
  plan.idleSpeedThresholdMps = 0.51;
  check(!validateLogRetentionUpdatePlan(plan, snapshot, LogServiceEntry::VehicleLan, 1000,
                                       &errors, &payload),
        QStringLiteral("idle_speed_threshold_mps>0.5 拒绝"));
  plan.idleSpeedThresholdMps = 0.02;
  QStringList many;
  for (int i = 0; i < 257; ++i)
  {
    many.append(QStringLiteral("/t%1").arg(i));
  }
  plan.disabledTopics = many;
  check(!validateLogRetentionUpdatePlan(plan, snapshot, LogServiceEntry::VehicleLan, 1000,
                                       &errors, &payload),
        QStringLiteral("话题列表 >256 拒绝"));
  plan.disabledTopics.clear();
  plan.includeRecordingTopics = false;
  snapshot.recordingTopics = QJsonValue(QJsonValue::Undefined);

  snapshot.cpuRaw = QJsonObject{{QStringLiteral("maximum"), 200.0},
                                {QStringLiteral("writable"), true},
                                {QStringLiteral("busy"), false},
                                {QStringLiteral("actual"), 50.0}};
  plan.includeCpuLimit = true;
  plan.cpuLimitPercent = 100;
  check(validateLogRetentionUpdatePlan(plan, snapshot, LogServiceEntry::VehicleLan, 1000,
                                       &errors, &payload) &&
            payload.value(QStringLiteral("cpu_limit_percent")).toInt() == 100,
        QStringLiteral("CPU 上限修改可提交"));
  plan.cpuLimitPercent = 0;
  check(validateLogRetentionUpdatePlan(plan, snapshot, LogServiceEntry::VehicleLan, 1000,
                                       &errors, &payload),
        QStringLiteral("cpu_limit_percent=0 关闭允许"));
  plan.cpuLimitPercent = 1;
  check(!validateLogRetentionUpdatePlan(plan, snapshot, LogServiceEntry::VehicleLan, 1000,
                                       &errors, &payload),
        QStringLiteral("cpu_limit_percent=1 拒绝"));
  plan.cpuLimitPercent = 2;
  check(validateLogRetentionUpdatePlan(plan, snapshot, LogServiceEntry::VehicleLan, 1000,
                                       &errors, &payload),
        QStringLiteral("cpu_limit_percent=2 下限允许"));
  plan.cpuLimitPercent = 201;
  check(!validateLogRetentionUpdatePlan(plan, snapshot, LogServiceEntry::VehicleLan, 1000,
                                       &errors, &payload),
        QStringLiteral("cpu_limit_percent>maximum 拒绝"));
  plan.cpuLimitPercent = 100;
  snapshot.cpuRaw.insert(QStringLiteral("busy"), true);
  check(!validateLogRetentionUpdatePlan(plan, snapshot, LogServiceEntry::VehicleLan, 1000,
                                       &errors, &payload),
        QStringLiteral("CPU busy=true 禁止提交"));
  snapshot.cpuRaw.insert(QStringLiteral("busy"), false);
  snapshot.cpuRaw.insert(QStringLiteral("writable"), false);
  check(!validateLogRetentionUpdatePlan(plan, snapshot, LogServiceEntry::VehicleLan, 1000,
                                       &errors, &payload),
        QStringLiteral("CPU writable=false 禁止提交"));
  plan.includeCpuLimit = false;

  QString target;
  check(parseLogRetentionUpdateResponse(json("{\"pending\":{\"base\":\"\",\"policy\":{\"revision\":\"" +
                                              kTarget.toUtf8() + "\"}}}"),
                                        LogServiceEntry::Central, &target, &error) &&
            target == kTarget,
        QStringLiteral("中央目标版本取自 pending.policy.revision"));
  check(parseLogRetentionUpdateResponse(json("{\"state\":{\"configured\":{\"revision\":\"" +
                                              kTarget.toUtf8() + "\"}},\"pending\":null}"),
                                        LogServiceEntry::VehicleLan, &target, &error) &&
            target == kTarget,
        QStringLiteral("车端目标版本取自 state.configured.revision"));
  check(!parseLogRetentionUpdateResponse(json("{\"pending\":null}"), LogServiceEntry::Central,
                                        &target, &error),
        QStringLiteral("中央响应缺目标版本拒绝"));

  LogRetentionSnapshot confirmed;
  confirmed.available = true;
  confirmed.hasState = true;
  confirmed.configured = {true, 7, 21474836480LL, kTarget, QJsonObject()};
  confirmed.applied = confirmed.configured;
  confirmed.stateRaw.insert(QStringLiteral("cpu"),
                            QJsonObject{{QStringLiteral("actual"), 100.0}});
  check(logRetentionIsConfirmed(confirmed, kTarget), QStringLiteral("版本一致 + pending null + available 确认"));
  check(!logRetentionIsConfirmed(confirmed, kOther), QStringLiteral("目标不是 GET 到的新版本"));
  confirmed.pendingPresent = true;
  check(!logRetentionIsConfirmed(confirmed, kTarget), QStringLiteral("pending 未清空不确认"));
  confirmed.pendingPresent = false;
  confirmed.applied.revision = kOther;
  check(!logRetentionIsConfirmed(confirmed, kTarget), QStringLiteral("applied 版本未跟上不确认"));
  confirmed.applied.revision = kTarget;
  check(logRetentionIsConfirmed(confirmed, kTarget, true, 100),
        QStringLiteral("CPU actual 等于目标才确认"));
  check(!logRetentionIsConfirmed(confirmed, kTarget, true, 80),
        QStringLiteral("CPU actual 不一致不确认"));
}

void testLogServerRetentionVisibilitySetting()
{
  QTemporaryDir dir;
  check(dir.isValid(), QStringLiteral("设置测试临时目录可用"));
  auto writeConfig = [&dir](const QString& name, const QByteArray& body) {
    const QString path = QDir(dir.path()).filePath(name);
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
      return QString();
    }
    file.write(body);
    file.close();
    return path;
  };
  auto resolve = [](const QString& flag, const QString& path) {
    return ant_ui::ui::resolveLogServerShowRetention(
        QStringList{QStringLiteral("ant_ui_smoke"), flag, path});
  };

  const QString truePath = writeConfig(
      QStringLiteral("retention_true.json"),
      "{\"display\":{\"log_server\":{\"show_retention\":true}}}");
  const QString falsePath = writeConfig(
      QStringLiteral("retention_false.json"),
      "{\"display\":{\"log_server\":{\"show_retention\":false}}}");
  const QString missingPath = writeConfig(
      QStringLiteral("retention_missing.json"), "{\"display\":{\"menus\":{\"log\":true}}}");
  const QString yesPath = writeConfig(
      QStringLiteral("retention_yes.json"),
      "{\"display\":{\"log_server\":{\"show_retention\":\"yes\"}}}");
  const QString zeroPath = writeConfig(
      QStringLiteral("retention_zero.json"),
      "{\"display\":{\"log_server\":{\"show_retention\":0}}}");
  const QString onePath = writeConfig(
      QStringLiteral("retention_one.json"),
      "{\"display\":{\"log_server\":{\"show_retention\":1}}}");
  const QString invalidPath = writeConfig(
      QStringLiteral("retention_invalid.json"),
      "{\"display\":{\"log_server\":{\"show_retention\":\"maybe\"}}}");
  const QString aliasPath = writeConfig(
      QStringLiteral("retention_alias.json"),
      "{\"display\":{\"show_log_retention\":true}}");
  const QString precedencePath = writeConfig(
      QStringLiteral("retention_precedence.json"),
      "{\"display\":{\"log_server\":{\"show_retention\":false},"
      "\"show_log_retention\":true}}");
  const QString wrongTypePath = writeConfig(
      QStringLiteral("retention_wrong_type.json"),
      "{\"display\":{\"log_server\":true}}");

  check(!resolve(QStringLiteral("--display-config"), QStringLiteral("no-such-config.json")),
        QStringLiteral("配置文件不存在/读取失败时默认隐藏留存配置"));
  check(resolve(QStringLiteral("--display-config"), truePath),
        QStringLiteral("display.log_server.show_retention=true 显示留存配置页签"));
  check(!resolve(QStringLiteral("--display-config"), falsePath),
        QStringLiteral("display.log_server.show_retention=false 隐藏留存配置页签"));
  check(!resolve(QStringLiteral("--display-config"), missingPath),
        QStringLiteral("缺省未写 show_retention 时默认隐藏（保持当前交付状态）"));
  check(resolve(QStringLiteral("--display-config"), yesPath) &&
            resolve(QStringLiteral("--display-config"), onePath),
        QStringLiteral("show_retention 接受 yes/1"));
  check(!resolve(QStringLiteral("--display-config"), zeroPath),
        QStringLiteral("show_retention 接受 0 并隐藏"));
  check(!resolve(QStringLiteral("--display-config"), invalidPath),
        QStringLiteral("show_retention 非法字符串告警后按默认 false 隐藏"));
  check(resolve(QStringLiteral("--display-config"), aliasPath),
        QStringLiteral("兼容扁平别名 display.show_log_retention=true"));
  check(!resolve(QStringLiteral("--display-config"), precedencePath),
        QStringLiteral("嵌套键存在时优先于扁平别名"));
  check(!resolve(QStringLiteral("--display-config"), wrongTypePath),
        QStringLiteral("display.log_server 非对象时按默认 false 隐藏"));
  check(resolve(QStringLiteral("--config"), truePath),
        QStringLiteral("统一配置 --config 路径也能读取 show_retention"));
  QStringList both{QStringLiteral("ant_ui_smoke"), QStringLiteral("--display-config"), falsePath,
                   QStringLiteral("--config"), truePath};
  check(!ant_ui::ui::resolveLogServerShowRetention(both),
        QStringLiteral("--display-config 优先于 --config"));

  // ---- display.log_server.show_entry：日志服务器菜单按钮显示/隐藏（默认 true）----
  auto resolveEntry = [](const QString& flag, const QString& path) {
    return ant_ui::ui::resolveLogServerShowEntry(
        QStringList{QStringLiteral("ant_ui_smoke"), flag, path});
  };
  const QString entryFalsePath = writeConfig(
      QStringLiteral("entry_false.json"),
      "{\"display\":{\"log_server\":{\"show_entry\":false}}}");
  const QString entryTruePath = writeConfig(
      QStringLiteral("entry_true.json"),
      "{\"display\":{\"log_server\":{\"show_entry\":true}}}");
  const QString entryOffPath = writeConfig(
      QStringLiteral("entry_off.json"),
      "{\"display\":{\"log_server\":{\"show_entry\":\"off\"}}}");
  const QString entryZeroPath = writeConfig(
      QStringLiteral("entry_zero.json"),
      "{\"display\":{\"log_server\":{\"show_entry\":0}}}");
  const QString entryInvalidPath = writeConfig(
      QStringLiteral("entry_invalid.json"),
      "{\"display\":{\"log_server\":{\"show_entry\":\"maybe\"}}}");
  check(resolveEntry(QStringLiteral("--display-config"), missingPath),
        QStringLiteral("未写 show_entry 时默认显示「日志服务器」菜单按钮"));
  check(resolveEntry(QStringLiteral("--display-config"),
                     QStringLiteral("no-such-entry-config.json")),
        QStringLiteral("配置读取失败时 show_entry 默认 true（保持入口可见）"));
  check(!resolveEntry(QStringLiteral("--display-config"), entryFalsePath),
        QStringLiteral("display.log_server.show_entry=false 隐藏日志服务器按钮"));
  check(resolveEntry(QStringLiteral("--display-config"), entryTruePath),
        QStringLiteral("display.log_server.show_entry=true 显示日志服务器按钮"));
  check(!resolveEntry(QStringLiteral("--display-config"), entryOffPath) &&
            !resolveEntry(QStringLiteral("--display-config"), entryZeroPath),
        QStringLiteral("show_entry 接受 off/0 并隐藏"));
  check(resolveEntry(QStringLiteral("--display-config"), entryInvalidPath),
        QStringLiteral("show_entry 非法值时告警并使用默认 true（不误隐藏入口）"));
  check(resolveEntry(QStringLiteral("--display-config"), truePath) &&
            !resolveEntry(QStringLiteral("--config"), entryFalsePath),
        QStringLiteral("show_entry 缺省 true，--config 路径同样生效"));

  const auto menuSettings = [](const QString& path) {
    return ant_ui::ui::resolveLogMenuSettings(
        {QStringLiteral("ant_ui_smoke"), QStringLiteral("--config"), path});
  };
  const auto defaults = menuSettings(missingPath);
  check(defaults.logServer && defaults.receiveVehicleLog && defaults.exportLog,
        QStringLiteral("日志菜单缺省显示三项"));
  const auto partial = menuSettings(writeConfig(
      QStringLiteral("log_partial.json"),
      R"({"display":{"log_menu":{"receive_vehicle_log":false}}})"));
  check(partial.logServer && !partial.receiveVehicleLog && partial.exportLog,
        QStringLiteral("单独隐藏接收车体日志"));
  const auto legacy = menuSettings(writeConfig(
      QStringLiteral("log_legacy.json"),
      R"({"display":{"log_server":{"show_entry":false},"log_menu":{"export_log":"off"}}})"));
  check(!legacy.logServer && legacy.receiveVehicleLog && !legacy.exportLog,
        QStringLiteral("未配置新服务器开关时沿用 show_entry"));
  const QString logMenuPath = writeConfig(
      QStringLiteral("log_menu.json"),
      R"({"display":{"log_server":{"show_entry":true,"show_retention":true},)"
      R"("log_menu":{"log_server":false,"receive_vehicle_log":0,"export_log":false}}})");
  const auto hidden = ant_ui::ui::resolveLogMenuSettings(
      {QStringLiteral("ant_ui_smoke"), QStringLiteral("--display-config"), logMenuPath,
       QStringLiteral("--config"), entryTruePath});
  check(!hidden.logServer && !hidden.receiveVehicleLog && !hidden.exportLog &&
            resolve(QStringLiteral("--config"), logMenuPath),
        QStringLiteral("显示配置优先且三个入口可全部隐藏，保留留存页签设置"));
  const auto invalid = menuSettings(writeConfig(
      QStringLiteral("log_invalid.json"),
      R"({"display":{"log_menu":{"log_server":"off","receive_vehicle_log":"?","export_log":[]}}})"));
  check(!invalid.logServer && invalid.receiveVehicleLog && invalid.exportLog,
        QStringLiteral("非法值按项回退，不影响其他开关"));
}

}  // namespace

int main(int argc, char** argv)
{
  QCoreApplication app(argc, argv);
  testUrl();
  testLoginDevicesCatalog();
  testPrepareAndStatus();
  testFileHelpers();
  testRetentionParsingReadiness();
  testRetentionPlan();
  testLogServerRetentionVisibilitySetting();
  std::printf("log_service_smoke: %d checks, %d failures\n", checks, failures);
  return failures == 0 ? 0 : 1;
}

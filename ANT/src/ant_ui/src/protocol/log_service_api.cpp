#include "ant_ui/protocol/log_service_api.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QRegularExpression>
#include <QRandomGenerator>
#include <QSet>
#include <QUrlQuery>

#include <algorithm>
#include <cmath>
#include <limits>

namespace ant_ui
{
namespace protocol
{
namespace
{

void setError(QString* error, const QString& text)
{
  if (error != nullptr)
  {
    *error = text;
  }
}

bool jsonInteger(const QJsonValue& value, qint64* out)
{
  if (!value.isDouble())
  {
    return false;
  }
  const double number = value.toDouble();
  if (!std::isfinite(number) || std::floor(number) != number)
  {
    return false;
  }
  if (number < -9007199254740992.0 || number > 9007199254740992.0)
  {
    return false;
  }
  if (out != nullptr)
  {
    *out = static_cast<qint64>(number);
  }
  return true;
}

bool readIntegerField(const QJsonObject& object, const QString& key, qint64* out,
                      bool* present = nullptr)
{
  const QJsonValue value = object.value(key);
  const bool exists = !value.isUndefined() && !value.isNull();
  if (present != nullptr)
  {
    *present = exists;
  }
  return exists && jsonInteger(value, out);
}

bool readNumberField(const QJsonObject& object, const QString& key, double* out,
                     bool* present = nullptr)
{
  const QJsonValue value = object.value(key);
  const bool exists = value.isDouble();
  if (present != nullptr)
  {
    *present = exists;
  }
  if (!exists)
  {
    return false;
  }
  const double number = value.toDouble();
  if (!std::isfinite(number))
  {
    return false;
  }
  if (out != nullptr)
  {
    *out = number;
  }
  return true;
}

QString jsonValueToErrorText(const QJsonValue& value)
{
  if (value.isString())
  {
    return value.toString();
  }
  if (value.isObject())
  {
    const QJsonObject object = value.toObject();
    for (const QString& key : {QStringLiteral("message"), QStringLiteral("error"),
                              QStringLiteral("detail"), QStringLiteral("msg")})
    {
      const QJsonValue text = object.value(key);
      if (text.isString() && !text.toString().trimmed().isEmpty())
      {
        return text.toString();
      }
      if (text.isObject())
      {
        const QString nested = jsonValueToErrorText(text);
        if (!nested.isEmpty())
        {
          return nested;
        }
      }
    }
    const QJsonDocument compact(object);
    return QString::fromUtf8(compact.toJson(QJsonDocument::Compact));
  }
  if (value.isDouble())
  {
    return QString::number(value.toDouble());
  }
  return QString();
}

bool isLowerHex(const QString& text)
{
  for (const QChar ch : text)
  {
    const ushort code = ch.unicode();
    if (!((code >= '0' && code <= '9') || (code >= 'a' && code <= 'f')))
    {
      return false;
    }
  }
  return true;
}

bool parseStringArray(const QJsonValue& value, QStringList* out)
{
  if (!value.isArray())
  {
    return false;
  }
  QStringList result;
  const QJsonArray array = value.toArray();
  result.reserve(array.size());
  for (const QJsonValue& entry : array)
  {
    if (!entry.isString())
    {
      return false;
    }
    result.append(entry.toString());
  }
  if (out != nullptr)
  {
    *out = result;
  }
  return true;
}

bool parseRetentionPolicy(const QJsonValue& value, LogRetentionPolicy* out)
{
  LogRetentionPolicy policy;
  if (!value.isObject())
  {
    return false;
  }
  policy.raw = value.toObject();
  if (!readNumberField(policy.raw, QStringLiteral("days"), &policy.days))
  {
    return false;
  }
  if (!readIntegerField(policy.raw, QStringLiteral("max_bytes"), &policy.maxBytes))
  {
    return false;
  }
  const QJsonValue revision = policy.raw.value(QStringLiteral("revision"));
  if (!revision.isString())
  {
    return false;
  }
  policy.revision = revision.toString();
  policy.valid = true;
  if (out != nullptr)
  {
    *out = policy;
  }
  return true;
}

QJsonValue findFirstValue(const QVector<QJsonObject>& objects, const QString& key,
                          bool* found = nullptr)
{
  for (const QJsonObject& object : objects)
  {
    if (object.contains(key))
    {
      const QJsonValue value = object.value(key);
      if (!value.isUndefined() && !value.isNull())
      {
        if (found != nullptr)
        {
          *found = true;
        }
        return value;
      }
    }
  }
  if (found != nullptr)
  {
    *found = false;
  }
  return QJsonValue(QJsonValue::Undefined);
}

QStringList splitHeaderParameters(const QString& header)
{
  QStringList parts;
  QString current;
  bool quoted = false;
  bool escaped = false;
  for (const QChar ch : header)
  {
    if (escaped)
    {
      current.append(ch);
      escaped = false;
      continue;
    }
    if (ch == QLatin1Char('\\') && quoted)
    {
      current.append(ch);
      escaped = true;
      continue;
    }
    if (ch == QLatin1Char('"'))
    {
      quoted = !quoted;
      current.append(ch);
      continue;
    }
    if (ch == QLatin1Char(';') && !quoted)
    {
      parts.append(current);
      current.clear();
      continue;
    }
    current.append(ch);
  }
  parts.append(current);
  return parts;
}

QString unquoteHeaderValue(QString value)
{
  value = value.trimmed();
  if (value.size() >= 2 && value.startsWith(QLatin1Char('"')) &&
      value.endsWith(QLatin1Char('"')))
  {
    value = value.mid(1, value.size() - 2);
    value.replace(QStringLiteral("\\\""), QStringLiteral("\""));
    value.replace(QStringLiteral("\\\\"), QStringLiteral("\\"));
  }
  return value;
}

QString decodeExtendedFilename(const QString& value)
{
  QString text = unquoteHeaderValue(value);
  const int firstQuote = text.indexOf(QLatin1Char('\''));
  const int secondQuote =
      firstQuote < 0 ? -1 : text.indexOf(QLatin1Char('\''), firstQuote + 1);
  if (firstQuote < 0 || secondQuote < 0)
  {
    return QString();
  }
  const QString charset = text.left(firstQuote).trimmed().toLower();
  const QString encoded = text.mid(secondQuote + 1);
  const QByteArray bytes = QByteArray::fromPercentEncoding(encoded.toLatin1());
  if (charset.isEmpty() || charset == QStringLiteral("utf-8") ||
      charset == QStringLiteral("utf8"))
  {
    return QString::fromUtf8(bytes);
  }
  if (charset == QStringLiteral("iso-8859-1") ||
      charset == QStringLiteral("latin1") || charset == QStringLiteral("latin-1"))
  {
    return QString::fromLatin1(bytes);
  }
  return QString::fromUtf8(bytes);
}

}  // namespace

QString logServiceEntryName(LogServiceEntry entry)
{
  switch (entry)
  {
    case LogServiceEntry::Central:
      return QStringLiteral("中央服务器");
    case LogServiceEntry::VehicleLan:
      return QStringLiteral("车端局域网");
    case LogServiceEntry::VehicleLanWired:
      return QStringLiteral("网线传输");
  }
  return QStringLiteral("车端局域网");
}

int logServiceDefaultPort(LogServiceEntry entry)
{
  return entry == LogServiceEntry::Central ? 32180 : 32181;
}

bool normalizeLogServiceBaseUrl(const QString& text, LogServiceEntry entry, QUrl* out,
                                QString* error)
{
  if (out != nullptr)
  {
    *out = QUrl();
  }
  const QString input = text.trimmed();
  if (input.isEmpty())
  {
    setError(error, QStringLiteral("请填写完整入口地址（例如 http://<服务器IP>:32180）"));
    return false;
  }

  static const QRegularExpression schemeExpression(
      QStringLiteral("^[A-Za-z][A-Za-z0-9+.-]*://"));
  const bool explicitScheme = schemeExpression.match(input).hasMatch();
  QString candidate = explicitScheme ? input : QStringLiteral("http://") + input;
  QUrl url(candidate, QUrl::TolerantMode);
  if (!url.isValid() || url.host().isEmpty())
  {
    setError(error, QStringLiteral("入口地址无效：需要包含主机名/IP，例如 http://192.168.1.10:32180"));
    return false;
  }
  const QString scheme = url.scheme().toLower();
  if (scheme != QStringLiteral("http") && scheme != QStringLiteral("https"))
  {
    setError(error, QStringLiteral("入口地址只支持 http:// 或 https://（当前为 %1）").arg(scheme));
    return false;
  }
  if (!url.userInfo().isEmpty())
  {
    setError(error, QStringLiteral("请勿把账号密码写进入口地址，分别填到登录框"));
    return false;
  }
  if (url.hasQuery() || url.hasFragment())
  {
    setError(error, QStringLiteral("Base URL 只填入口路径前缀，不要带 ? 查询或 # 片段"));
    return false;
  }
  url.setScheme(scheme);
  if (url.port() < 0 && !explicitScheme)
  {
    // 只输入 IP/主机名时，按入口套默认端口；显式 http(s) 完整 URL 保留其协议默认端口，
    // 以兼容经代理的真实域名/端口。
    url.setPort(logServiceDefaultPort(entry));
  }
  QString path = url.path(QUrl::FullyDecoded);
  while (path.endsWith(QLatin1Char('/')))
  {
    path.chop(1);
  }
  url.setPath(path, QUrl::DecodedMode);
  if (out != nullptr)
  {
    *out = url;
  }
  return true;
}

QUrl resolveLogServiceUrl(const QUrl& baseUrl, const QString& relativeOrAbsolute)
{
  const QString input = relativeOrAbsolute.trimmed();
  QUrl relative(input, QUrl::TolerantMode);
  if (relative.isValid() && !relative.scheme().isEmpty())
  {
    return relative;
  }
  // 在“已编码路径”层面拼接，保留服务端返回 url 里的 %2F/%20 等百分号编码；
  // 先 FullyDecoded 再 setPath 会把 %2F 变回路径分隔符，改变任务 id 的语义。
  QByteArray basePath = baseUrl.path(QUrl::FullyEncoded).toUtf8();
  while (basePath.endsWith('/'))
  {
    basePath.chop(1);
  }
  QByteArray relativePath = relative.path(QUrl::FullyEncoded).toUtf8();
  while (relativePath.startsWith('/'))
  {
    relativePath.remove(0, 1);
  }
  QByteArray combinedPath = basePath;
  if (!relativePath.isEmpty())
  {
    combinedPath += '/' + relativePath;
  }
  if (combinedPath.isEmpty())
  {
    combinedPath = "/";
  }
  // RemovePath 保留 scheme://authority[:port]，其余路径与查询从已编码片段重建。
  QByteArray encoded = baseUrl.toEncoded(QUrl::RemovePath | QUrl::RemoveQuery |
                                         QUrl::RemoveFragment);
  encoded += combinedPath;
  if (relative.hasQuery())
  {
    encoded += '?';
    encoded += relative.query(QUrl::FullyEncoded).toUtf8();
  }
  if (relative.hasFragment())
  {
    encoded += '#';
    encoded += relative.fragment(QUrl::FullyEncoded).toUtf8();
  }
  const QUrl result = QUrl::fromEncoded(encoded, QUrl::StrictMode);
  return result.isValid() ? result : QUrl();
}

bool parseLogLoginResponse(const QJsonDocument& doc, LogLoginInfo* out, QString* error)
{
  if (!doc.isObject())
  {
    setError(error, QStringLiteral("登录响应不是 JSON 对象"));
    return false;
  }
  const QJsonObject object = doc.object();
  LogLoginInfo info;
  info.name = object.value(QStringLiteral("name")).toString();
  info.admin = object.value(QStringLiteral("admin")).toBool(false);
  if (out != nullptr)
  {
    *out = info;
  }
  return true;
}

bool parseLogDevicesResponse(const QJsonDocument& doc, QVector<LogDevice>* out, QString* error)
{
  QJsonArray array;
  if (doc.isArray())
  {
    array = doc.array();
  }
  else if (doc.isObject() && doc.object().value(QStringLiteral("devices")).isArray())
  {
    array = doc.object().value(QStringLiteral("devices")).toArray();
  }
  else
  {
    setError(error, QStringLiteral("车辆列表响应不是数组"));
    return false;
  }

  QVector<LogDevice> devices;
  devices.reserve(array.size());
  QSet<QString> seen;
  for (int i = 0; i < array.size(); ++i)
  {
    const QJsonValue entry = array.at(i);
    LogDevice device;
    if (entry.isString())
    {
      device.id = entry.toString();
    }
    else if (entry.isObject())
    {
      const QJsonObject object = entry.toObject();
      const QJsonValue id = object.value(QStringLiteral("id"));
      if (!id.isString())
      {
        setError(error, QStringLiteral("车辆列表第 %1 项缺少字符串 id").arg(i + 1));
        return false;
      }
      device.id = id.toString();
      device.name = object.value(QStringLiteral("name")).toString();
    }
    else
    {
      setError(error, QStringLiteral("车辆列表第 %1 项格式无效").arg(i + 1));
      return false;
    }
    if (device.id.isEmpty())
    {
      setError(error, QStringLiteral("车辆列表第 %1 项 id 为空").arg(i + 1));
      return false;
    }
    if (seen.contains(device.id))
    {
      continue;
    }
    seen.insert(device.id);
    if (device.name.isEmpty())
    {
      device.name = device.id;
    }
    devices.append(device);
  }
  if (out != nullptr)
  {
    *out = devices;
  }
  return true;
}

bool parseLogCatalogResponse(const QJsonDocument& doc, LogCatalog* out, QString* error)
{
  if (!doc.isObject())
  {
    setError(error, QStringLiteral("日志目录响应不是 JSON 对象"));
    return false;
  }
  const QJsonObject object = doc.object();
  LogCatalog catalog;
  catalog.deviceId = object.value(QStringLiteral("device_id")).toString();
  catalog.online = object.value(QStringLiteral("online")).toBool(false);
  catalog.serverArchiveSaving =
      object.value(QStringLiteral("server_archive_saving")).toBool(false);
  const QJsonValue packagesValue = object.value(QStringLiteral("packages"));
  if (!packagesValue.isUndefined() && !packagesValue.isNull() && !packagesValue.isArray())
  {
    setError(error, QStringLiteral("日志目录 packages 不是数组"));
    return false;
  }
  const QJsonArray packages = packagesValue.toArray();
  catalog.packages.reserve(packages.size());
  for (int i = 0; i < packages.size(); ++i)
  {
    const QJsonValue entry = packages.at(i);
    if (!entry.isObject())
    {
      setError(error, QStringLiteral("时间包第 %1 项不是对象").arg(i + 1));
      return false;
    }
    const QJsonObject packageObject = entry.toObject();
    LogPackage package;
    if (!jsonInteger(packageObject.value(QStringLiteral("bucket")), &package.bucket))
    {
      setError(error, QStringLiteral("时间包第 %1 项 bucket 不是整数").arg(i + 1));
      return false;
    }
    qint64 start = 0;
    qint64 end = 0;
    if (readIntegerField(packageObject, QStringLiteral("start"), &start))
    {
      package.start = start;
    }
    else
    {
      package.start = package.bucket;
    }
    if (readIntegerField(packageObject, QStringLiteral("end"), &end))
    {
      package.end = end;
    }
    else
    {
      package.end = package.start;
    }
    const QJsonValue modulesValue = packageObject.value(QStringLiteral("modules"));
    if (modulesValue.isObject())
    {
      const QJsonObject modules = modulesValue.toObject();
      for (auto it = modules.constBegin(); it != modules.constEnd(); ++it)
      {
        LogPackageModule module;
        module.name = it.key();
        qint64 bytes = -1;
        if (jsonInteger(it.value(), &bytes) && bytes >= 0)
        {
          module.bytes = bytes;
        }
        else
        {
          setError(error, QStringLiteral("时间包 %1 的模块 %2 大小不是非负整数")
                              .arg(package.bucket)
                              .arg(module.name));
          return false;
        }
        if (module.name.isEmpty())
        {
          setError(error, QStringLiteral("时间包 %1 含空模块名").arg(package.bucket));
          return false;
        }
        package.modules.append(module);
      }
    }
    else if (modulesValue.isArray())
    {
      const QJsonArray modules = modulesValue.toArray();
      for (const QJsonValue& moduleValue : modules)
      {
        if (!moduleValue.isString() || moduleValue.toString().isEmpty())
        {
          setError(error, QStringLiteral("时间包 %1 的旧目录模块数组含非字符串项")
                              .arg(package.bucket));
          return false;
        }
        LogPackageModule module;
        module.name = moduleValue.toString();
        package.modules.append(module);
      }
    }
    else
    {
      setError(error, QStringLiteral("时间包 %1 缺少 modules").arg(package.bucket));
      return false;
    }
    catalog.packages.append(package);
  }
  if (out != nullptr)
  {
    *out = catalog;
  }
  return true;
}

QString generateLogRequestId()
{
  QString id;
  id.reserve(32);
  QRandomGenerator* generator = QRandomGenerator::system();
  for (int i = 0; i < 4; ++i)
  {
    id += QString::number(generator->generate(), 16).rightJustified(8, QLatin1Char('0'));
  }
  return id;
}

bool isValidLogRequestId(const QString& requestId)
{
  return requestId.size() == 32 && isLowerHex(requestId);
}

bool buildLogPreparePayload(const QString& deviceId, const QVector<LogSelectedFile>& files,
                            const LogPrepareOptions& options, const QString& requestId,
                            QJsonObject* out, QString* error)
{
  if (deviceId.trimmed().isEmpty())
  {
    setError(error, QStringLiteral("缺少 device_id"));
    return false;
  }
  if (files.isEmpty())
  {
    setError(error, QStringLiteral("至少选择一个时间包的模块"));
    return false;
  }
  if (!requestId.isEmpty() && !isValidLogRequestId(requestId))
  {
    setError(error, QStringLiteral("request_id 必须是 32 位小写十六进制"));
    return false;
  }
  if (options.preferClosedZip && !options.saveToServer)
  {
    setError(error, QStringLiteral("prefer_closed_zip 仅服务器直存时可启用"));
    return false;
  }
  QJsonArray array;
  QSet<QString> seen;
  for (const LogSelectedFile& file : files)
  {
    if (file.bucket < 0)
    {
      setError(error, QStringLiteral("bucket 必须来自目录返回的非负整数"));
      return false;
    }
    if (file.module.isEmpty())
    {
      setError(error, QStringLiteral("module 不能为空"));
      return false;
    }
    const QString key = QString::number(file.bucket) + QLatin1Char('\n') + file.module;
    if (seen.contains(key))
    {
      setError(error, QStringLiteral("files 中不能出现重复的 bucket + module 组合"));
      return false;
    }
    seen.insert(key);
    QJsonObject entry;
    entry.insert(QStringLiteral("bucket"), static_cast<double>(file.bucket));
    entry.insert(QStringLiteral("module"), file.module);
    array.append(entry);
  }
  QJsonObject payload;
  payload.insert(QStringLiteral("device_id"), deviceId);
  payload.insert(QStringLiteral("files"), array);
  if (!requestId.isEmpty())
  {
    payload.insert(QStringLiteral("request_id"), requestId);
  }
  if (options.saveToServer)
  {
    payload.insert(QStringLiteral("save_to_server"), true);
  }
  if (options.preferClosedZip)
  {
    payload.insert(QStringLiteral("prefer_closed_zip"), true);
  }
  if (out != nullptr)
  {
    *out = payload;
  }
  return true;
}

bool parseLogPrepareResponse(const QJsonDocument& doc, LogPrepareResult* out, QString* error)
{
  if (!doc.isObject())
  {
    setError(error, QStringLiteral("创建下载任务响应不是 JSON 对象"));
    return false;
  }
  const QJsonObject object = doc.object();
  const QJsonValue id = object.value(QStringLiteral("id"));
  if (!id.isString() || id.toString().isEmpty())
  {
    setError(error, QStringLiteral("创建下载任务响应缺少 id"));
    return false;
  }
  LogPrepareResult result;
  result.id = id.toString();
  result.deferred = object.value(QStringLiteral("deferred")).toBool(false);
  const QJsonValue url = object.value(QStringLiteral("url"));
  result.hasUrl = url.isString() && !url.toString().isEmpty();
  result.url = url.isString() ? url.toString() : QString();
  if (out != nullptr)
  {
    *out = result;
  }
  return true;
}

bool parseLogTaskStatusResponse(const QJsonDocument& doc, LogTaskStatus* out, QString* error)
{
  if (!doc.isObject())
  {
    setError(error, QStringLiteral("下载任务状态响应不是 JSON 对象"));
    return false;
  }
  const QJsonObject object = doc.object();
  LogTaskStatus status;
  status.state = object.value(QStringLiteral("state")).toString();
  if (status.state.isEmpty())
  {
    setError(error, QStringLiteral("下载任务状态响应缺少 state"));
    return false;
  }
  status.ready = object.value(QStringLiteral("ready")).toBool(false);
  const QJsonValue errorValue = object.value(QStringLiteral("error"));
  if (!errorValue.isNull() && !errorValue.isUndefined())
  {
    status.error = jsonValueToErrorText(errorValue);
    status.hasError = !status.error.isEmpty();
  }
  const QJsonValue progressValue = object.value(QStringLiteral("progress"));
  if (progressValue.isObject())
  {
    const QJsonObject progress = progressValue.toObject();
    status.progress.phase = progress.value(QStringLiteral("phase")).toString();
    readIntegerField(progress, QStringLiteral("files_total"), &status.progress.filesTotal);
    readNumberField(progress, QStringLiteral("elapsed_seconds"),
                    &status.progress.elapsedSeconds);
    readNumberField(progress, QStringLiteral("idle_seconds"), &status.progress.idleSeconds);
    readIntegerField(progress, QStringLiteral("sent_bytes"), &status.progress.sentBytes);
    readIntegerField(progress, QStringLiteral("total_bytes"), &status.progress.totalBytes);
  }
  const QJsonValue savedValue = object.value(QStringLiteral("saved"));
  if (savedValue.isObject())
  {
    status.hasSaved = true;
    const QJsonObject saved = savedValue.toObject();
    status.saved.path = saved.value(QStringLiteral("path")).toString();
    readIntegerField(saved, QStringLiteral("bytes"), &status.saved.bytes);
    status.saved.sha256 = saved.value(QStringLiteral("sha256")).toString();
  }
  if (out != nullptr)
  {
    *out = status;
  }
  return true;
}

bool logTaskStateIsFailure(const QString& state)
{
  const QString lower = state.trimmed().toLower();
  return lower == QStringLiteral("failed") || lower == QStringLiteral("interrupted") ||
         lower == QStringLiteral("cancelled") || lower == QStringLiteral("canceled");
}

QString logTaskStateDisplayName(const QString& state)
{
  const QString lower = state.trimmed().toLower();
  if (lower == QStringLiteral("waiting"))
  {
    return QStringLiteral("等待车端响应（waiting）");
  }
  if (lower == QStringLiteral("preparing"))
  {
    return QStringLiteral("正在准备（preparing）");
  }
  if (lower == QStringLiteral("sending"))
  {
    return QStringLiteral("正在发送（sending）");
  }
  if (lower == QStringLiteral("ready"))
  {
    return QStringLiteral("已就绪（ready）");
  }
  if (lower == QStringLiteral("done"))
  {
    return QStringLiteral("已完成（done）");
  }
  if (lower == QStringLiteral("interrupted"))
  {
    return QStringLiteral("已中断（interrupted）");
  }
  if (lower == QStringLiteral("failed"))
  {
    return QStringLiteral("失败（failed）");
  }
  return state;
}

bool isValidLogSha256(const QString& value)
{
  if (value.size() != 64)
  {
    return false;
  }
  for (const QChar ch : value)
  {
    const ushort code = ch.unicode();
    const bool digit = code >= '0' && code <= '9';
    const bool lower = code >= 'a' && code <= 'f';
    const bool upper = code >= 'A' && code <= 'F';
    if (!digit && !lower && !upper)
    {
      return false;
    }
  }
  return true;
}

bool validateLogSavedFile(const LogSavedFile& saved, QString* error)
{
  if (saved.path.trimmed().isEmpty())
  {
    setError(error, QStringLiteral("直存结果缺少 saved.path"));
    return false;
  }
  if (saved.bytes < 0)
  {
    setError(error, QStringLiteral("直存结果缺少有效的 saved.bytes（必须为非负整数）"));
    return false;
  }
  if (!isValidLogSha256(saved.sha256))
  {
    setError(error, QStringLiteral("直存结果缺少有效的 saved.sha256（64 位十六进制）"));
    return false;
  }
  return true;
}

bool verifyLogSavedFile(const LogSavedFile& saved, qint64 actualBytes,
                        const QString& actualSha256, QString* error)
{
  if (!validateLogSavedFile(saved, error))
  {
    return false;
  }
  if (actualBytes >= 0 && actualBytes != saved.bytes)
  {
    setError(error, QStringLiteral("直存文件大小不一致：saved.bytes=%1，实际=%2")
                        .arg(saved.bytes)
                        .arg(actualBytes));
    return false;
  }
  if (!actualSha256.isEmpty() &&
      saved.sha256.compare(actualSha256, Qt::CaseInsensitive) != 0)
  {
    setError(error, QStringLiteral("直存文件 SHA-256 不一致：saved.sha256=%1，实际=%2")
                        .arg(saved.sha256, actualSha256));
    return false;
  }
  return true;
}

bool logCanAttemptResume(const QByteArray& acceptRangesHeader, const QByteArray& etagHeader)
{
  if (etagHeader.trimmed().isEmpty())
  {
    return false;
  }
  const QList<QByteArray> tokens = acceptRangesHeader.split(',');
  for (QByteArray token : tokens)
  {
    if (token.trimmed().toLower() == "bytes")
    {
      return true;
    }
  }
  return false;
}

QString logEtagSha256Candidate(const QByteArray& etagHeader)
{
  QByteArray value = etagHeader.trimmed();
  if (value.startsWith("W/") || value.startsWith("w/"))
  {
    return QString();
  }
  if (value.size() >= 2 && value.startsWith('"') && value.endsWith('"'))
  {
    value = value.mid(1, value.size() - 2);
  }
  const QString text = QString::fromLatin1(value);
  if (text.size() != 64)
  {
    return QString();
  }
  for (const QChar ch : text)
  {
    const ushort code = ch.unicode();
    if (!((code >= '0' && code <= '9') || (code >= 'a' && code <= 'f') ||
          (code >= 'A' && code <= 'F')))
    {
      return QString();
    }
  }
  return text.toLower();
}

bool parseLogContentRange(const QByteArray& header, qint64* start, qint64* end, qint64* total)
{
  static const QRegularExpression expression(
      QStringLiteral("^\\s*bytes\\s+(\\d+)-(\\d+)/(\\d+|\\*)\\s*$"),
      QRegularExpression::CaseInsensitiveOption);
  const QRegularExpressionMatch match =
      expression.match(QString::fromLatin1(header.trimmed()));
  if (!match.hasMatch())
  {
    return false;
  }
  bool okStart = false;
  bool okEnd = false;
  const qint64 first = match.captured(1).toLongLong(&okStart);
  const qint64 last = match.captured(2).toLongLong(&okEnd);
  if (!okStart || !okEnd || first < 0 || last < first)
  {
    return false;
  }
  const QString totalText = match.captured(3);
  qint64 rangeTotal = -1;
  if (totalText != QStringLiteral("*"))
  {
    bool okTotal = false;
    rangeTotal = totalText.toLongLong(&okTotal);
    if (!okTotal || rangeTotal < 0)
    {
      return false;
    }
  }
  if (start != nullptr)
  {
    *start = first;
  }
  if (end != nullptr)
  {
    *end = last;
  }
  if (total != nullptr)
  {
    *total = rangeTotal;
  }
  return true;
}

QString parseLogContentDispositionFileName(const QByteArray& header)
{
  const QString text = QString::fromUtf8(header);
  if (text.trimmed().isEmpty())
  {
    return QString();
  }
  const QStringList parts = splitHeaderParameters(text);
  QString plain;
  QString extended;
  for (int i = 1; i < parts.size(); ++i)
  {
    const QString part = parts.at(i).trimmed();
    const int equals = part.indexOf(QLatin1Char('='));
    if (equals <= 0)
    {
      continue;
    }
    const QString key = part.left(equals).trimmed().toLower();
    const QString value = part.mid(equals + 1).trimmed();
    if (key == QStringLiteral("filename*"))
    {
      const QString decoded = decodeExtendedFilename(value);
      if (!decoded.isEmpty())
      {
        extended = decoded;
      }
    }
    else if (key == QStringLiteral("filename") && plain.isEmpty())
    {
      plain = unquoteHeaderValue(value);
    }
  }
  return !extended.isEmpty() ? extended : plain;
}

QString sanitizeLogDownloadFileName(const QString& suggested)
{
  QString name = suggested;
  const int slash = std::max(name.lastIndexOf(QLatin1Char('/')),
                             name.lastIndexOf(QLatin1Char('\\')));
  if (slash >= 0)
  {
    name = name.mid(slash + 1);
  }
  name = name.trimmed();
  for (int i = 0; i < name.size(); ++i)
  {
    const ushort code = name.at(i).unicode();
    const bool invalid = code < 0x20 || name.at(i) == QLatin1Char('<') ||
                         name.at(i) == QLatin1Char('>') || name.at(i) == QLatin1Char(':') ||
                         name.at(i) == QLatin1Char('"') || name.at(i) == QLatin1Char('/') ||
                         name.at(i) == QLatin1Char('\\') || name.at(i) == QLatin1Char('|') ||
                         name.at(i) == QLatin1Char('?') || name.at(i) == QLatin1Char('*');
    if (invalid)
    {
      name[i] = QLatin1Char('_');
    }
  }
  while (name.endsWith(QLatin1Char('.')) || name.endsWith(QLatin1Char(' ')))
  {
    name.chop(1);
  }
  if (name.isEmpty() || name == QStringLiteral(".") || name == QStringLiteral(".."))
  {
    name = QStringLiteral("ant_log.drive.json.gz");
  }
  const int dot = name.indexOf(QLatin1Char('.'));
  const QString base = (dot < 0 ? name : name.left(dot)).toUpper();
  static const QRegularExpression reserved(
      QStringLiteral("^(CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])$"));
  if (reserved.match(base).hasMatch())
  {
    name.prepend(QLatin1Char('_'));
  }
  if (name.size() > 200)
  {
    const int dotIndex = name.lastIndexOf(QLatin1Char('.'));
    const QString suffix = dotIndex > 0 ? name.mid(dotIndex) : QString();
    if (suffix.size() < 80)
    {
      name = name.left(200 - suffix.size()) + suffix;
    }
    else
    {
      name = name.left(200);
    }
  }
  return name;
}

QString uniqueLogDownloadPath(const QString& directory, const QString& suggestedName)
{
  const QDir dir(directory);
  QString name = sanitizeLogDownloadFileName(suggestedName);
  QString candidate = dir.filePath(name);
  if (!QFileInfo::exists(candidate))
  {
    return candidate;
  }
  const int dot = name.indexOf(QLatin1Char('.'));
  const QString stem = dot < 0 ? name : name.left(dot);
  const QString tail = dot < 0 ? QString() : name.mid(dot);
  for (int i = 1; i < 100000; ++i)
  {
    candidate = dir.filePath(QStringLiteral("%1 (%2)%3").arg(stem).arg(i).arg(tail));
    if (!QFileInfo::exists(candidate))
    {
      break;
    }
  }
  return candidate;
}

QString extractLogServiceError(const QJsonDocument& doc)
{
  if (!doc.isObject())
  {
    return QString();
  }
  const QJsonObject object = doc.object();
  for (const QString& key : {QStringLiteral("error"), QStringLiteral("message"),
                            QStringLiteral("detail"), QStringLiteral("msg")})
  {
    const QString text = jsonValueToErrorText(object.value(key));
    if (!text.isEmpty())
    {
      return text;
    }
  }
  return QString();
}

bool parseLogRetentionResponse(const QJsonDocument& doc, LogRetentionSnapshot* out,
                               QString* error)
{
  if (!doc.isObject())
  {
    setError(error, QStringLiteral("留存状态响应不是 JSON 对象"));
    return false;
  }
  const QJsonObject root = doc.object();
  LogRetentionSnapshot snapshot;
  snapshot.rootRaw = root;
  snapshot.available = root.value(QStringLiteral("available")).toBool(false);
  const QJsonValue stateValue = root.value(QStringLiteral("state"));
  if (stateValue.isObject())
  {
    snapshot.hasState = true;
    snapshot.stateRaw = stateValue.toObject();
    parseRetentionPolicy(snapshot.stateRaw.value(QStringLiteral("configured")),
                         &snapshot.configured);
    parseRetentionPolicy(snapshot.stateRaw.value(QStringLiteral("applied")),
                         &snapshot.applied);
    qint64 appliedAt = 0;
    if (readIntegerField(snapshot.stateRaw, QStringLiteral("applied_at"), &appliedAt) &&
        appliedAt >= 0)
    {
      snapshot.hasAppliedAt = true;
      snapshot.appliedAt = appliedAt;
    }
    const QJsonValue cpu = snapshot.stateRaw.value(QStringLiteral("cpu"));
    if (cpu.isObject())
    {
      snapshot.cpuRaw = cpu.toObject();
    }
    snapshot.recordingTopics = snapshot.stateRaw.value(QStringLiteral("recording_topics"));
  }

  // “最近一次留存状态上报”在核心字段里由 applied_at 给出；未来/旧服务若另外
  // 返回 reported_at/last_report_at 等字段，优先采用更直接的“上报时间”。
  static const QStringList reportKeys{
      QStringLiteral("reported_at"), QStringLiteral("last_report_at"),
      QStringLiteral("last_reported_at"), QStringLiteral("last_seen_at"),
      QStringLiteral("updated_at"), QStringLiteral("applied_at")};
  bool foundReport = false;
  for (const QJsonObject& object : {snapshot.stateRaw, root})
  {
    for (const QString& key : reportKeys)
    {
      qint64 value = 0;
      if (readIntegerField(object, key, &value) && value >= 0)
      {
        snapshot.hasReportTime = true;
        snapshot.reportTime = value;
        foundReport = true;
        break;
      }
    }
    if (foundReport)
    {
      break;
    }
  }
  if (!foundReport && snapshot.hasAppliedAt)
  {
    snapshot.hasReportTime = true;
    snapshot.reportTime = snapshot.appliedAt;
  }

  const QJsonValue pendingValue = root.value(QStringLiteral("pending"));
  if (!pendingValue.isNull() && !pendingValue.isUndefined())
  {
    snapshot.pendingPresent = true;
    if (pendingValue.isObject())
    {
      snapshot.pendingRaw = pendingValue.toObject();
      snapshot.pendingBase =
          snapshot.pendingRaw.value(QStringLiteral("base")).toString();
      const QJsonValue policy = snapshot.pendingRaw.value(QStringLiteral("policy"));
      if (policy.isObject())
      {
        snapshot.pendingPolicyRevision =
            policy.toObject().value(QStringLiteral("revision")).toString();
      }
      snapshot.pendingResult =
          snapshot.pendingRaw.value(QStringLiteral("result")).toString();
      snapshot.pendingError =
          jsonValueToErrorText(snapshot.pendingRaw.value(QStringLiteral("error")));
      qint64 expires = 0;
      if (readIntegerField(snapshot.pendingRaw, QStringLiteral("expires"), &expires) &&
          expires >= 0)
      {
        snapshot.hasPendingExpires = true;
        snapshot.pendingExpires = expires;
      }
    }
    if (snapshot.pendingResult.isEmpty() && snapshot.hasState)
    {
      snapshot.pendingResult =
          snapshot.stateRaw.value(QStringLiteral("result")).toString();
    }
  }
  if (out != nullptr)
  {
    *out = snapshot;
  }
  return true;
}

bool isValidLogRetentionRevision(const QString& revision)
{
  return revision.isEmpty() || (revision.size() == 32 && isLowerHex(revision));
}

qint64 logRetentionReportAgeSeconds(const LogRetentionSnapshot& snapshot, qint64 nowSec)
{
  if (!snapshot.hasReportTime)
  {
    return -1;
  }
  return nowSec - snapshot.reportTime;
}

bool logRetentionIsFresh(const LogRetentionSnapshot& snapshot, LogServiceEntry entry,
                         qint64 nowSec)
{
  if (entry != LogServiceEntry::Central)
  {
    return true;
  }
  const qint64 age = logRetentionReportAgeSeconds(snapshot, nowSec);
  return age >= 0 && age < kLogRetentionFreshWindowSeconds;
}

LogRetentionReadiness evaluateLogRetentionReadiness(const LogRetentionSnapshot& snapshot,
                                                    LogServiceEntry entry, qint64 nowSec)
{
  LogRetentionReadiness readiness;
  auto add = [&readiness](const QString& reason) { readiness.reasons.append(reason); };
  if (!snapshot.available)
  {
    add(QStringLiteral("available 不是 true（当前不可配置）"));
  }
  if (!snapshot.hasState)
  {
    add(QStringLiteral("缺少 state"));
  }
  if (snapshot.hasState && (!snapshot.configured.valid || !snapshot.applied.valid))
  {
    add(QStringLiteral("state.configured / state.applied 缺少完整的 days、max_bytes 或 revision"));
  }
  if (snapshot.configured.valid && !isValidLogRetentionRevision(snapshot.configured.revision))
  {
    add(QStringLiteral("state.configured.revision 不是空串或 32 位小写十六进制"));
  }
  if (snapshot.configured.valid &&
      (snapshot.configured.days < 0.0 || snapshot.configured.days > kLogRetentionMaxDays ||
       !std::isfinite(snapshot.configured.days)))
  {
    add(QStringLiteral("state.configured.days 不在 0 到 365 之间"));
  }
  if (snapshot.configured.valid &&
      (snapshot.configured.maxBytes < 0 ||
       snapshot.configured.maxBytes > kLogRetentionMaxBytes))
  {
    add(QStringLiteral("state.configured.max_bytes 不在 0 到 53687091200 之间"));
  }
  if (snapshot.pendingPresent)
  {
    QString text = QStringLiteral("仍有待处理指令（pending 不为 null）");
    if (!snapshot.pendingResult.isEmpty())
    {
      text += QStringLiteral("，result=%1").arg(snapshot.pendingResult);
    }
    add(text);
  }
  if (snapshot.configured.valid && snapshot.applied.valid &&
      snapshot.configured.raw != snapshot.applied.raw)
  {
    add(QStringLiteral("state.configured 与 state.applied 不一致（含 revision）"));
  }
  if (entry == LogServiceEntry::Central && snapshot.hasState)
  {
    const qint64 age = logRetentionReportAgeSeconds(snapshot, nowSec);
    if (age < 0)
    {
      add(QStringLiteral("缺少最近一次留存状态上报时间（applied_at）"));
    }
    else if (age >= kLogRetentionFreshWindowSeconds)
    {
      add(QStringLiteral("中央入口要求最近一次留存状态上报距今不足 30 秒（当前 %1 秒）")
              .arg(age));
    }
  }
  readiness.ready = readiness.reasons.isEmpty();
  return readiness;
}

LogRetentionRecordingSettings
logRetentionRecordingSettings(const LogRetentionSnapshot& snapshot)
{
  LogRetentionRecordingSettings settings;
  const QJsonValue recordingValue = snapshot.recordingTopics;
  QJsonObject recordingObject;
  if (recordingValue.isBool())
  {
    settings.supported = recordingValue.toBool();
  }
  else if (recordingValue.isObject())
  {
    recordingObject = recordingValue.toObject();
    settings.supported = true;
    for (const QString& key : {QStringLiteral("supported"), QStringLiteral("available"),
                              QStringLiteral("enabled")})
    {
      const QJsonValue value = recordingObject.value(key);
      if (value.isBool() && !value.toBool())
      {
        settings.supported = false;
      }
    }
  }
  else
  {
    settings.supported = false;
  }

  // 状态字段可能直接放在 state.recording_topics，也可能放在 configured/applied
  // 或 state 顶层；按“能力对象优先”的顺序找，字段缺失/类型不对就不认为完整。
  const QVector<QJsonObject> objects{recordingObject, snapshot.configured.raw,
                                     snapshot.applied.raw, snapshot.stateRaw};
  bool found = false;
  QJsonValue value = findFirstValue(objects, QStringLiteral("disabled_topics"), &found);
  bool okDisabled = found && parseStringArray(value, &settings.disabledTopics);
  value = findFirstValue(objects, QStringLiteral("idle_enabled"), &found);
  bool okIdleEnabled = found && value.isBool();
  if (okIdleEnabled)
  {
    settings.idleEnabled = value.toBool();
  }
  value = findFirstValue(objects, QStringLiteral("idle_grace_minutes"), &found);
  bool okGrace = found && readNumberField(QJsonObject{{QStringLiteral("v"), value}},
                                           QStringLiteral("v"), &settings.idleGraceMinutes);
  value = findFirstValue(objects, QStringLiteral("idle_speed_threshold_mps"), &found);
  bool okSpeed = found && readNumberField(QJsonObject{{QStringLiteral("v"), value}},
                                           QStringLiteral("v"),
                                           &settings.idleSpeedThresholdMps);
  value = findFirstValue(objects, QStringLiteral("idle_topics"), &found);
  bool okIdleTopics = found && parseStringArray(value, &settings.idleTopics);
  settings.complete = okDisabled && okIdleEnabled && okGrace && okSpeed && okIdleTopics;
  if (!settings.supported)
  {
    settings.complete = false;
  }
  return settings;
}

LogRetentionCpuSettings logRetentionCpuSettings(const LogRetentionSnapshot& snapshot)
{
  LogRetentionCpuSettings settings;
  const QJsonObject& cpu = snapshot.cpuRaw;
  if (cpu.isEmpty())
  {
    return settings;
  }
  settings.present = true;
  readIntegerField(cpu, QStringLiteral("maximum"), &settings.maximum);
  settings.writable = cpu.value(QStringLiteral("writable")).toBool(false);
  settings.busy = cpu.value(QStringLiteral("busy")).toBool(false);
  qint64 actual = 0;
  if (readIntegerField(cpu, QStringLiteral("actual"), &actual) && actual >= 0)
  {
    settings.hasActual = true;
    settings.actual = actual;
  }
  settings.canModify =
      settings.maximum >= 0 && settings.writable && !settings.busy;
  return settings;
}

bool logRetentionHasProtectionField(const LogRetentionSnapshot& snapshot, qint64* value)
{
  if (!snapshot.applied.valid ||
      !snapshot.applied.raw.contains(QStringLiteral("protection_min_free_bytes")))
  {
    return false;
  }
  qint64 parsed = -1;
  if (!jsonInteger(snapshot.applied.raw.value(QStringLiteral("protection_min_free_bytes")),
                   &parsed) ||
      parsed < 0 || parsed > kLogRetentionMaxBytes)
  {
    return false;
  }
  if (value != nullptr)
  {
    *value = parsed;
  }
  return true;
}

QJsonObject logRetentionModuleRetention(const LogRetentionSnapshot& snapshot)
{
  if (!snapshot.configured.valid)
  {
    return QJsonObject();
  }
  const QJsonValue value = snapshot.configured.raw.value(QStringLiteral("module_retention"));
  return value.isObject() ? value.toObject() : QJsonObject();
}

bool parseLogRetentionUpdateResponse(const QJsonDocument& doc, LogServiceEntry entry,
                                     QString* targetRevision, QString* error)
{
  if (targetRevision != nullptr)
  {
    targetRevision->clear();
  }
  if (!doc.isObject())
  {
    setError(error, QStringLiteral("留存修改响应不是 JSON 对象"));
    return false;
  }
  const QJsonObject root = doc.object();
  QString revision;
  if (entry == LogServiceEntry::Central)
  {
    const QJsonObject pending = root.value(QStringLiteral("pending")).toObject();
    revision = pending.value(QStringLiteral("policy")).toObject()
                   .value(QStringLiteral("revision"))
                   .toString();
    if (revision.isEmpty())
    {
      setError(error, QStringLiteral("中央入口修改响应缺少 pending.policy.revision"));
      return false;
    }
  }
  else
  {
    revision = root.value(QStringLiteral("state")).toObject()
                   .value(QStringLiteral("configured")).toObject()
                   .value(QStringLiteral("revision"))
                   .toString();
    if (revision.isEmpty())
    {
      setError(error, QStringLiteral("车端入口修改响应缺少 state.configured.revision"));
      return false;
    }
  }
  if (revision.size() != 32 || !isLowerHex(revision))
  {
    setError(error, QStringLiteral("留存修改响应返回的目标 revision 不是 32 位小写十六进制"));
    return false;
  }
  if (targetRevision != nullptr)
  {
    *targetRevision = revision;
  }
  return true;
}

QString logRetentionPendingResult(const LogRetentionSnapshot& snapshot)
{
  return snapshot.pendingResult;
}

bool logRetentionIsConfirmed(const LogRetentionSnapshot& snapshot,
                             const QString& targetRevision, bool cpuWasChanged,
                             qint64 cpuTarget, QString* blockedReason)
{
  auto block = [blockedReason](const QString& text) {
    setError(blockedReason, text);
    return false;
  };
  if (!snapshot.available)
  {
    return block(QStringLiteral("状态 available 不是 true"));
  }
  if (!snapshot.hasState || !snapshot.configured.valid || !snapshot.applied.valid)
  {
    return block(QStringLiteral("状态缺少 configured / applied"));
  }
  if (snapshot.pendingPresent)
  {
    QString text = QStringLiteral("pending 仍不为 null");
    if (!snapshot.pendingResult.isEmpty())
    {
      text += QStringLiteral("（result=%1）").arg(snapshot.pendingResult);
    }
    return block(text);
  }
  if (targetRevision.size() != 32 || !isLowerHex(targetRevision))
  {
    return block(QStringLiteral("本次目标 revision 无效"));
  }
  if (snapshot.configured.revision != targetRevision)
  {
    return block(QStringLiteral("configured.revision 尚未等于本次目标版本"));
  }
  if (snapshot.applied.revision != targetRevision)
  {
    return block(QStringLiteral("applied.revision 尚未等于本次目标版本"));
  }
  if (cpuWasChanged)
  {
    const QJsonValue actual =
        snapshot.stateRaw.value(QStringLiteral("cpu")).toObject()
            .value(QStringLiteral("actual"));
    qint64 actualValue = -1;
    if (!jsonInteger(actual, &actualValue))
    {
      return block(QStringLiteral("版本已确认，但 state.cpu.actual 缺失，无法核对 CPU 上限"));
    }
    if (actualValue != cpuTarget)
    {
      return block(QStringLiteral("版本已确认，但 state.cpu.actual=%1，与目标 %2 不一致")
                       .arg(actualValue)
                       .arg(cpuTarget));
    }
  }
  if (blockedReason != nullptr)
  {
    blockedReason->clear();
  }
  return true;
}

bool validateLogRetentionUpdatePlan(const LogRetentionUpdatePlan& plan,
                                    const LogRetentionSnapshot& snapshot,
                                    LogServiceEntry entry, qint64 nowSec,
                                    QStringList* errors, QJsonObject* payload)
{
  QStringList found;
  auto add = [&found](const QString& text) { found.append(text); };
  const LogRetentionReadiness readiness =
      evaluateLogRetentionReadiness(snapshot, entry, nowSec);
  found.append(readiness.reasons);

  if (plan.deviceId.trimmed().isEmpty())
  {
    add(QStringLiteral("缺少 device_id"));
  }
  if (plan.revision != snapshot.configured.revision)
  {
    add(QStringLiteral("revision 必须取当前 state.configured.revision，不能沿用旧值或示例"));
  }
  if (!isValidLogRetentionRevision(plan.revision))
  {
    add(QStringLiteral("revision 必须是空串（仅初始版本）或 32 位小写十六进制"));
  }
  if (!std::isfinite(plan.days) || plan.days < 0.0 || plan.days > kLogRetentionMaxDays)
  {
    add(QStringLiteral("days 必须在 0 到 365 之间（允许小数）"));
  }
  if (plan.maxBytes < 0 || plan.maxBytes > kLogRetentionMaxBytes)
  {
    add(QStringLiteral("max_bytes 必须是 0 到 53687091200 之间的整数"));
  }

  if (plan.includeModuleRetention)
  {
    static const QStringList allowedModules{
        QStringLiteral("perception"), QStringLiteral("planning"),
        QStringLiteral("localization"), QStringLiteral("control"),
        QStringLiteral("peripheral"), QStringLiteral("system")};
    for (auto it = plan.moduleRetention.constBegin();
         it != plan.moduleRetention.constEnd(); ++it)
    {
      if (!allowedModules.contains(it.key()))
      {
        add(QStringLiteral("module_retention 含未知模块：%1").arg(it.key()));
        continue;
      }
      if (!it.value().isObject())
      {
        add(QStringLiteral("module_retention.%1 必须是对象").arg(it.key()));
        continue;
      }
      const QJsonObject module = it.value().toObject();
      double moduleDays = 0.0;
      qint64 moduleBytes = -1;
      if (!readNumberField(module, QStringLiteral("days"), &moduleDays) ||
          !std::isfinite(moduleDays) || moduleDays < 0.0 ||
          moduleDays > kLogRetentionMaxDays)
      {
        add(QStringLiteral("module_retention.%1.days 必须在 0 到 365 之间").arg(it.key()));
      }
      if (!readIntegerField(module, QStringLiteral("max_bytes"), &moduleBytes) ||
          moduleBytes < 0 || moduleBytes > kLogRetentionMaxBytes)
      {
        add(QStringLiteral("module_retention.%1.max_bytes 必须是 0 到 53687091200 的整数")
                .arg(it.key()));
      }
    }
  }

  if (plan.includeProtectionMinFreeBytes)
  {
    if (!logRetentionHasProtectionField(snapshot))
    {
      add(QStringLiteral("state.applied 未包含 protection_min_free_bytes，不能提交该能力"));
    }
    if (plan.protectionMinFreeBytes < 0 ||
        plan.protectionMinFreeBytes > kLogRetentionMaxBytes)
    {
      add(QStringLiteral("protection_min_free_bytes 必须是 0 到 53687091200 的整数"));
    }
  }

  if (plan.includeRecordingTopics)
  {
    const LogRetentionRecordingSettings recording =
        logRetentionRecordingSettings(snapshot);
    if (!recording.supported)
    {
      add(QStringLiteral("state.recording_topics 未声明可选录制策略能力，不能提交相关字段"));
    }
    auto validateTopics = [&add](const QStringList& list, const QString& label) {
      if (list.size() > 256)
      {
        add(QStringLiteral("%1 最多 256 个话题").arg(label));
      }
      QSet<QString> seen;
      for (const QString& topic : list)
      {
        if (topic.isEmpty() || !topic.startsWith(QLatin1Char('/')))
        {
          add(QStringLiteral("%1 的每一项必须是绝对话题名（以 / 开头）：%2")
                  .arg(label, topic));
        }
        if (topic.size() > 256)
        {
          add(QStringLiteral("%1 的话题名超过 256 字符：%2").arg(label, topic.left(40)));
        }
        if (seen.contains(topic))
        {
          add(QStringLiteral("%1 含重复话题：%2").arg(label, topic));
        }
        seen.insert(topic);
      }
    };
    validateTopics(plan.disabledTopics, QStringLiteral("disabled_topics"));
    validateTopics(plan.idleTopics, QStringLiteral("idle_topics"));
    QSet<QString> disabledSet;
    for (const QString& topic : plan.disabledTopics)
    {
      disabledSet.insert(topic);
    }
    for (const QString& topic : plan.idleTopics)
    {
      if (disabledSet.contains(topic))
      {
        add(QStringLiteral("idle_topics 不得与 disabled_topics 重复：%1").arg(topic));
      }
    }
    if (!std::isfinite(plan.idleGraceMinutes) || plan.idleGraceMinutes < 0.0 ||
        plan.idleGraceMinutes > 120.0)
    {
      add(QStringLiteral("idle_grace_minutes 必须在 0 到 120 分钟之间"));
    }
    if (!std::isfinite(plan.idleSpeedThresholdMps) ||
        plan.idleSpeedThresholdMps < 0.0 || plan.idleSpeedThresholdMps > 0.5)
    {
      add(QStringLiteral("idle_speed_threshold_mps 必须在 0 到 0.5 米/秒之间"));
    }
  }

  if (plan.includeCpuLimit)
  {
    const LogRetentionCpuSettings cpu = logRetentionCpuSettings(snapshot);
    if (!cpu.present)
    {
      add(QStringLiteral("state.cpu 未返回，不能提交 cpu_limit_percent"));
    }
    else if (!cpu.writable)
    {
      add(QStringLiteral("state.cpu.writable 不是 true，不能修改 CPU 上限"));
    }
    else if (cpu.busy)
    {
      add(QStringLiteral("state.cpu.busy 为 true，CPU 设置正忙，不能修改"));
    }
    if (plan.cpuLimitPercent != 0 &&
        (plan.cpuLimitPercent < 2 || plan.cpuLimitPercent > cpu.maximum))
    {
      add(QStringLiteral("cpu_limit_percent 只能是 0 或 2 到 state.cpu.maximum（%1）的整数")
              .arg(cpu.maximum));
    }
  }

  if (errors != nullptr)
  {
    *errors = found;
  }
  if (!found.isEmpty())
  {
    return false;
  }

  QJsonObject body;
  body.insert(QStringLiteral("device_id"), plan.deviceId);
  body.insert(QStringLiteral("revision"), plan.revision);
  body.insert(QStringLiteral("days"), plan.days);
  body.insert(QStringLiteral("max_bytes"), static_cast<double>(plan.maxBytes));
  if (plan.includeModuleRetention)
  {
    body.insert(QStringLiteral("module_retention"), plan.moduleRetention);
  }
  if (plan.includeProtectionMinFreeBytes)
  {
    body.insert(QStringLiteral("protection_min_free_bytes"),
                static_cast<double>(plan.protectionMinFreeBytes));
  }
  if (plan.includeRecordingTopics)
  {
    body.insert(QStringLiteral("disabled_topics"),
                QJsonArray::fromStringList(plan.disabledTopics));
    body.insert(QStringLiteral("idle_enabled"), plan.idleEnabled);
    body.insert(QStringLiteral("idle_grace_minutes"), plan.idleGraceMinutes);
    body.insert(QStringLiteral("idle_speed_threshold_mps"), plan.idleSpeedThresholdMps);
    body.insert(QStringLiteral("idle_topics"),
                QJsonArray::fromStringList(plan.idleTopics));
  }
  if (plan.includeCpuLimit)
  {
    body.insert(QStringLiteral("cpu_limit_percent"), plan.cpuLimitPercent);
  }
  if (payload != nullptr)
  {
    *payload = body;
  }
  return true;
}

}  // namespace protocol
}  // namespace ant_ui

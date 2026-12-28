#include "ant_ui/storage/log_export.h"

#include "ant_ui/protocol/config_file.h"
#include "ant_ui/storage/zip_archive.h"

#include <QDir>
#include <QDebug>
#include <QFileInfo>
#include <QJsonObject>
#include <QJsonValue>
#include <QSaveFile>
#include <QtGlobal>

#include <cstdio>

namespace ant_ui
{
namespace storage
{
namespace
{

bool fail(QString* error, const QString& message)
{
  if (error != nullptr)
  {
    *error = message;
  }
  return false;
}

/** @brief 读取日志布尔开关，口径与 display.menus 的 visible 一致。 */
bool parseLoggingEnabled(const QJsonValue& value, bool fallback, const QString& label)
{
  if (value.isUndefined() || value.isNull())
  {
    return fallback;
  }
  if (value.isBool())
  {
    return value.toBool();
  }
  if (value.isDouble())
  {
    return value.toDouble() != 0.0;
  }
  if (value.isString())
  {
    const QString text = value.toString().trimmed().toLower();
    if (text == QStringLiteral("true") || text == QStringLiteral("1") ||
        text == QStringLiteral("on") || text == QStringLiteral("yes"))
    {
      return true;
    }
    if (text == QStringLiteral("false") || text == QStringLiteral("0") ||
        text == QStringLiteral("off") || text == QStringLiteral("no"))
    {
      return false;
    }
  }
  qWarning().noquote() << QStringLiteral("日志配置 %1：enabled 不是布尔值，使用默认 %2")
                              .arg(label, fallback ? QStringLiteral("true")
                                                   : QStringLiteral("false"));
  return fallback;
}

QString paddedNumber(int value, int width)
{
  return QStringLiteral("%1").arg(value, width, 10, QLatin1Char('0'));
}

/** @brief strftime 风格的小写子集，避免依赖平台 CRT 的本地化差异。 */
QString expandStrftimePattern(const QString& pattern, const QDateTime& localTime)
{
  const QDate date = localTime.date();
  const QTime time = localTime.time();
  QString out;
  out.reserve(pattern.size() + 24);
  for (int i = 0; i < pattern.size(); ++i)
  {
    const QChar ch = pattern.at(i);
    if (ch != QLatin1Char('%') || i + 1 >= pattern.size())
    {
      out.append(ch);
      continue;
    }
    const QChar token = pattern.at(++i);
    switch (token.unicode())
    {
      case '%':
        out.append(QLatin1Char('%'));
        break;
      case 'Y':
        out.append(paddedNumber(date.year(), 4));
        break;
      case 'y':
        out.append(paddedNumber(date.year() % 100, 2));
        break;
      case 'm':
        out.append(paddedNumber(date.month(), 2));
        break;
      case 'd':
        out.append(paddedNumber(date.day(), 2));
        break;
      case 'H':
        out.append(paddedNumber(time.hour(), 2));
        break;
      case 'I':
      {
        int hour = time.hour() % 12;
        if (hour == 0)
        {
          hour = 12;
        }
        out.append(paddedNumber(hour, 2));
        break;
      }
      case 'M':
        out.append(paddedNumber(time.minute(), 2));
        break;
      case 'S':
        out.append(paddedNumber(time.second(), 2));
        break;
      case 'f':
        out.append(paddedNumber(time.msec(), 3));
        break;
      case 'j':
        out.append(paddedNumber(date.dayOfYear(), 3));
        break;
      case 's':
        out.append(QString::number(localTime.toSecsSinceEpoch()));
        break;
      case 'p':
        out.append(time.hour() < 12 ? QStringLiteral("AM") : QStringLiteral("PM"));
        break;
      case 'z':
      {
        const int offset = localTime.offsetFromUtc();
        out.append(offset < 0 ? QLatin1Char('-') : QLatin1Char('+'));
        const int absolute = qAbs(offset);
        out.append(paddedNumber(absolute / 3600, 2));
        out.append(paddedNumber((absolute % 3600) / 60, 2));
        break;
      }
      case 'Z':
        out.append(localTime.timeZoneAbbreviation());
        break;
      default:
        // 不认识的占位符原样保留，避免误删用户自定义文本。
        out.append(QLatin1Char('%'));
        out.append(token);
        break;
    }
  }
  return out;
}

bool isWindowsDeviceName(const QString& stem)
{
  const QString base = stem.section(QLatin1Char('.'), 0, 0).trimmed().toUpper();
  if (base == QLatin1String("CON") || base == QLatin1String("PRN") ||
      base == QLatin1String("AUX") || base == QLatin1String("NUL"))
  {
    return true;
  }
  if (base.size() == 4 &&
      (base.startsWith(QLatin1String("COM")) || base.startsWith(QLatin1String("LPT"))) &&
      base.at(3) >= QLatin1Char('1') && base.at(3) <= QLatin1Char('9'))
  {
    return true;
  }
  return false;
}

/** @brief 清理文件名主干：非法字符替换为下划线，避开 Windows 保留名和尾随点空格。 */
QString sanitizeLogFileStem(QString stem)
{
  stem = stem.trimmed();
  for (int i = 0; i < stem.size(); ++i)
  {
    const QChar ch = stem.at(i);
    const ushort code = ch.unicode();
    const bool invalid =
        code < 0x20 || ch == QLatin1Char('<') || ch == QLatin1Char('>') ||
        ch == QLatin1Char(':') || ch == QLatin1Char('"') || ch == QLatin1Char('/') ||
        ch == QLatin1Char('\\') || ch == QLatin1Char('|') || ch == QLatin1Char('?') ||
        ch == QLatin1Char('*');
    if (invalid)
    {
      stem[i] = QLatin1Char('_');
    }
  }
  while (stem.size() > 180)
  {
    stem.chop(1);
  }
  while (!stem.isEmpty() &&
         (stem.endsWith(QLatin1Char('.')) || stem.endsWith(QLatin1Char(' '))))
  {
    stem.chop(1);
  }
  if (stem.isEmpty() || stem == QLatin1String(".") || stem == QLatin1String(".."))
  {
    return QStringLiteral("log");
  }
  if (isWindowsDeviceName(stem))
  {
    stem.prepend(QLatin1Char('_'));
  }
  return stem;
}

QString normalizedBlock(QString text)
{
  text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
  text.replace(QLatin1Char('\r'), QLatin1Char('\n'));
  while (text.endsWith(QLatin1Char('\n')))
  {
    text.chop(1);
  }
  text.replace(QLatin1Char('\n'), QStringLiteral("\r\n"));
  return text;
}

QMutex g_handlerMutex;
QtMessageHandler g_previousHandler = nullptr;
bool g_handlerInstalled = false;

const char* qtMessageLevel(QtMsgType type)
{
  switch (type)
  {
    case QtDebugMsg:
      return "DEBUG";
    case QtInfoMsg:
      return "INFO";
    case QtWarningMsg:
      return "WARN";
    case QtCriticalMsg:
      return "ERROR";
    case QtFatalMsg:
      return "FATAL";
  }
  return "INFO";
}

void runtimeQtMessageHandler(QtMsgType type, const QMessageLogContext& context,
                             const QString& message)
{
  QString text = message;
  if (context.category != nullptr && qstrcmp(context.category, "default") != 0)
  {
    text = QStringLiteral("[%1] %2").arg(QString::fromUtf8(context.category), message);
  }
  RuntimeLog::instance().appendLogLine(QString::fromLatin1(qtMessageLevel(type)), text);

  // 不吞掉原有的控制台/调试器输出：有旧处理器就转发，没有就按 Qt 的格式写 stderr。
  if (g_previousHandler != nullptr)
  {
    g_previousHandler(type, context, message);
    return;
  }
  const QByteArray line = qFormatLogMessage(type, context, message).toLocal8Bit();
  std::fprintf(stderr, "%s\n", line.constData());
  std::fflush(stderr);
}

}  // namespace

QString logExportConfigPath(const QStringList& arguments)
{
  const QString explicitUnified = protocol::explicitUnifiedConfigPath(arguments);
  if (!explicitUnified.isEmpty())
  {
    return explicitUnified;
  }
  return protocol::autoUnifiedConfigPath();
}

LogExportSettings resolveLogExportSettings(const QStringList& arguments)
{
  LogExportSettings settings;
  const QString path = logExportConfigPath(arguments);
  if (path.isEmpty())
  {
    return settings;
  }

  QJsonObject root;
  QString error;
  if (!protocol::readConfigObject(path, &root, &error))
  {
    qWarning().noquote() << QStringLiteral("日志配置读取失败，使用内置默认值：%1").arg(error);
    return settings;
  }

  QJsonValue sectionValue = root.value(QStringLiteral("logging"));
  if (!sectionValue.isObject() && root.contains(QStringLiteral("log")))
  {
    // 兼容短段名 "log": { ... }；推荐写法见 ant_ui.json 的 "logging"。
    sectionValue = root.value(QStringLiteral("log"));
  }
  if (sectionValue.isUndefined() || sectionValue.isNull())
  {
    return settings;
  }
  if (!sectionValue.isObject())
  {
    qWarning().noquote() << QStringLiteral("日志配置 %1：logging 不是对象，使用内置默认值").arg(path);
    return settings;
  }
  const QJsonObject section = sectionValue.toObject();

  if (section.contains(QStringLiteral("enabled")))
  {
    settings.enabled =
        parseLoggingEnabled(section.value(QStringLiteral("enabled")), settings.enabled,
                            QStringLiteral("%1.logging.enabled").arg(path));
  }

  QString formatKey = QStringLiteral("file_name_format");
  if (!section.contains(formatKey))
  {
    if (section.contains(QStringLiteral("name_format")))
    {
      formatKey = QStringLiteral("name_format");
    }
    else if (section.contains(QStringLiteral("filename_format")))
    {
      formatKey = QStringLiteral("filename_format");
    }
  }
  if (section.contains(formatKey))
  {
    const QJsonValue value = section.value(formatKey);
    if (!value.isString())
    {
      qWarning().noquote()
          << QStringLiteral("日志配置 %1：logging.%2 不是字符串，使用默认命名格式")
                 .arg(path, formatKey);
    }
    else
    {
      const QString format = value.toString().trimmed();
      if (format.isEmpty())
      {
        qWarning().noquote()
            << QStringLiteral("日志配置 %1：logging.%2 为空，使用默认命名格式")
                   .arg(path, formatKey);
      }
      else
      {
        settings.fileNameFormat = format;
      }
    }
  }
  return settings;
}

QString formatLogExportStem(const QString& fileNameFormat, const QDateTime& localTime)
{
  if (!localTime.isValid())
  {
    return QStringLiteral("log");
  }
  QString pattern = fileNameFormat.trimmed();
  if (pattern.isEmpty())
  {
    pattern = LogExportSettings().fileNameFormat;
  }
  QString rendered;
  if (pattern.contains(QLatin1Char('%')))
  {
    rendered = expandStrftimePattern(pattern, localTime);
  }
  else
  {
    // 也接受 Qt 日期时间格式，例如 logyyyyMMdd-HHmmss。
    rendered = localTime.toString(pattern);
  }
  return sanitizeLogFileStem(rendered);
}

QString defaultLogExportFileName(const QDateTime& localTime, const LogExportSettings& settings)
{
  return ensureLogArchiveSuffix(formatLogExportStem(settings.fileNameFormat, localTime));
}

QString ensureLogArchiveSuffix(const QString& filePath)
{
  const QString trimmed = filePath.trimmed();
  if (trimmed.endsWith(QStringLiteral(".zip"), Qt::CaseInsensitive))
  {
    return trimmed;
  }
  return trimmed + QStringLiteral(".zip");
}

QString buildLogExportText(const QString& backendOutput, const QString& operationLogText,
                           const QDateTime& exportedAt, const QString& toolPage)
{
  const QString stamp = exportedAt.isValid()
                            ? exportedAt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))
                            : QStringLiteral("-");
  const QString backend =
      backendOutput.trimmed().isEmpty() ? QStringLiteral("（暂无后台输出）")
                                        : normalizedBlock(backendOutput);
  const QString operations =
      operationLogText.trimmed().isEmpty() ? QStringLiteral("（暂无操作日志）")
                                           : normalizedBlock(operationLogText);

  QString text;
  text += QStringLiteral("ANT UI 日志导出\r\n");
  text += QStringLiteral("导出时间：%1\r\n").arg(stamp);
  text += QStringLiteral("所在工具页：%1\r\n")
              .arg(toolPage.isEmpty() ? QStringLiteral("未知") : toolPage);
  text += QStringLiteral("============================================================\r\n");
  text += QStringLiteral("[后台输出]\r\n");
  text += QStringLiteral("------------------------------------------------------------\r\n");
  text += backend;
  text += QStringLiteral("\r\n\r\n");
  text += QStringLiteral("============================================================\r\n");
  text += QStringLiteral("[操作日志]\r\n");
  text += QStringLiteral("------------------------------------------------------------\r\n");
  text += operations;
  text += QStringLiteral("\r\n");
  return text;
}

bool buildLogExportArchive(const QString& archiveName, const QString& backendOutput,
                           const QString& operationLogText, const QDateTime& exportedAt,
                           const QString& toolPage, QByteArray* archive, QString* error)
{
  if (error != nullptr)
  {
    error->clear();
  }
  if (archiveName.trimmed().isEmpty())
  {
    return fail(error, QStringLiteral("导出路径为空"));
  }

  QString stem = QFileInfo(archiveName.trimmed()).fileName();
  if (stem.endsWith(QStringLiteral(".zip"), Qt::CaseInsensitive))
  {
    stem.chop(4);
  }
  stem = sanitizeLogFileStem(stem);
  const QString textName = stem + QStringLiteral(".txt");

  const QString text = buildLogExportText(backendOutput, operationLogText, exportedAt, toolPage);
  QByteArray payload;
  payload.append("\xEF\xBB\xBF", 3);  // UTF-8 BOM：Windows 记事本/Excel 不乱码。
  payload.append(text.toUtf8());

  QList<ZipEntry> entries;
  ZipEntry entry;
  entry.name = textName;
  entry.data = payload;
  entries.append(entry);

  QString zipError;
  if (!writeZipArchive(entries, archive, &zipError))
  {
    return fail(error, QStringLiteral("无法生成日志压缩包：%1").arg(zipError));
  }
  return true;
}

bool writeLogExportArchive(const QString& filePath, const QString& backendOutput,
                           const QString& operationLogText, const QDateTime& exportedAt,
                           const QString& toolPage, QString* error)
{
  const QString target = filePath.trimmed();
  QByteArray archive;
  if (!buildLogExportArchive(target, backendOutput, operationLogText, exportedAt, toolPage,
                             &archive, error))
  {
    return false;
  }
  const QString parent = QFileInfo(target).absolutePath();
  if (!parent.isEmpty() && !QDir().mkpath(parent))
  {
    return fail(error, QStringLiteral("无法创建日志导出目录：%1").arg(parent));
  }
  QSaveFile file(target);
  if (!file.open(QIODevice::WriteOnly))
  {
    return fail(error, QStringLiteral("无法写入日志压缩包 %1：%2").arg(target, file.errorString()));
  }
  if (file.write(archive) != archive.size())
  {
    const QString detail = file.errorString();
    file.cancelWriting();
    return fail(error, QStringLiteral("写入日志压缩包失败：%1").arg(detail));
  }
  if (!file.commit())
  {
    return fail(error, QStringLiteral("保存日志压缩包失败：%1").arg(file.errorString()));
  }
  return true;
}

RuntimeLog& RuntimeLog::instance()
{
  static RuntimeLog log;
  return log;
}

void RuntimeLog::setEnabled(bool enabled)
{
  QMutexLocker locker(&mutex_);
  enabled_ = enabled;
}

bool RuntimeLog::isEnabled() const
{
  QMutexLocker locker(&mutex_);
  return enabled_;
}

void RuntimeLog::installQtMessageHandler()
{
  QMutexLocker locker(&g_handlerMutex);
  if (g_handlerInstalled)
  {
    return;
  }
  g_previousHandler = qInstallMessageHandler(&runtimeQtMessageHandler);
  g_handlerInstalled = true;
}

void RuntimeLog::appendLocked(LogBuffer& buffer, const QString& text)
{
  if (!enabled_ || text.isEmpty())
  {
    return;
  }
  buffer.text.append(text);
  if (buffer.text.size() <= kMaxCharacters)
  {
    return;
  }

  int cut = buffer.text.size() - kMaxCharacters;
  const int newline = buffer.text.indexOf(QLatin1Char('\n'), cut);
  if (newline >= 0)
  {
    cut = newline + 1;
  }
  else if (cut < buffer.text.size() && buffer.text.at(cut).isLowSurrogate())
  {
    ++cut;
  }
  buffer.text.remove(0, cut);
  buffer.truncated = true;
}

namespace
{

QString formatLogLine(const QString& label, const QString& text, const QDateTime& localTime)
{
  QString body = text;
  while (body.endsWith(QLatin1Char('\n')) || body.endsWith(QLatin1Char('\r')))
  {
    body.chop(1);
  }
  if (body.isEmpty())
  {
    return {};
  }
  QString normalizedLevel = label.trimmed().toUpper();
  if (normalizedLevel.isEmpty())
  {
    normalizedLevel = QStringLiteral("INFO");
  }
  return QStringLiteral("[%1] [%2] %3\n")
      .arg(localTime.isValid()
               ? localTime.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz"))
               : QStringLiteral("-"),
           normalizedLevel, body);
}

}  // namespace

void RuntimeLog::appendLogLine(const QString& level, const QString& text,
                               const QDateTime& localTime)
{
  const QString line = formatLogLine(level, text, localTime);
  QMutexLocker locker(&mutex_);
  appendLocked(backend_, line);
}

void RuntimeLog::appendOperationLogLine(const QString& operation, const QString& text,
                                        const QDateTime& localTime)
{
  const QString line = formatLogLine(operation, text, localTime);
  QMutexLocker locker(&mutex_);
  appendLocked(operations_, line);
}

void RuntimeLog::appendRawOutput(const QString& text)
{
  QMutexLocker locker(&mutex_);
  appendLocked(backend_, text);
}

QString RuntimeLog::backendText() const
{
  QMutexLocker locker(&mutex_);
  if (backend_.truncated)
  {
    return QStringLiteral("（后台输出超过容量上限，以下仅保留最近部分）\n") + backend_.text;
  }
  return backend_.text;
}

QString RuntimeLog::operationText() const
{
  QMutexLocker locker(&mutex_);
  if (operations_.truncated)
  {
    return QStringLiteral("（操作记录超过容量上限，以下仅保留最近部分）\n") + operations_.text;
  }
  return operations_.text;
}

void RuntimeLog::clear()
{
  QMutexLocker locker(&mutex_);
  backend_ = {};
  operations_ = {};
}

}  // namespace storage
}  // namespace ant_ui

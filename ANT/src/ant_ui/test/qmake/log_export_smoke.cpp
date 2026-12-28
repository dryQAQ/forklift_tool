// 日志导出冒烟：默认开启、默认命名、配置覆盖、后台输出采集、TXT+ZIP 落盘。
// 退出码 0 = 全部通过。
#include "ant_ui/storage/log_export.h"
#include "ant_ui/storage/zip_archive.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <cstdio>

using ant_ui::storage::LogExportSettings;
using ant_ui::storage::RuntimeLog;

namespace
{

int g_failures = 0;

void check(bool condition, const QString& what)
{
  if (condition)
  {
    std::printf("  OK    %s\n", what.toUtf8().constData());
    return;
  }
  ++g_failures;
  std::fprintf(stderr, "  FAIL  %s\n", what.toUtf8().constData());
}

bool writeUtf8(const QString& path, const QByteArray& content)
{
  QFile file(path);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
  {
    return false;
  }
  return file.write(content) == content.size();
}

}  // namespace

int main(int argc, char** argv)
{
  QCoreApplication app(argc, argv);
  QCoreApplication::setOrganizationName(QStringLiteral("ANTTest"));
  QCoreApplication::setApplicationName(QStringLiteral("log_export_smoke"));

  const QDateTime fixed(QDate(2026, 12, 18), QTime(9, 18, 6));

  std::printf("[1] defaults and naming\n");
  const LogExportSettings defaults;
  check(defaults.enabled, QStringLiteral("日志功能默认开启"));
  check(defaults.fileNameFormat == QStringLiteral("log%Y%m%d-%H%M%S"),
        QStringLiteral("默认命名格式"));
  check(ant_ui::storage::defaultLogExportFileName(fixed) ==
            QStringLiteral("log20261218-091806.zip"),
        QStringLiteral("默认文件名 log20261218-091806.zip"));
  check(ant_ui::storage::formatLogExportStem(QStringLiteral("logyyyyMMdd-HHmmss"), fixed) ==
            QStringLiteral("log20261218-091806"),
        QStringLiteral("兼容 Qt 日期时间格式"));
  check(ant_ui::storage::formatLogExportStem(QStringLiteral("audit_%y%j_%H%M%S_%f"), fixed) ==
            QStringLiteral("audit_26352_091806_000"),
        QStringLiteral("strftime 扩展占位符"));
  check(ant_ui::storage::formatLogExportStem(QStringLiteral("my:log?%m/%d"), fixed) ==
            QStringLiteral("my_log_12_18"),
        QStringLiteral("非法文件名字符替换为下划线"));
  check(ant_ui::storage::formatLogExportStem(QStringLiteral("CON"), fixed) ==
            QStringLiteral("_CON"),
        QStringLiteral("避开 Windows 保留设备名"));
  check(ant_ui::storage::formatLogExportStem(QStringLiteral("  "), fixed) ==
            QStringLiteral("log20261218-091806"),
        QStringLiteral("空格式回退默认"));
  check(ant_ui::storage::ensureLogArchiveSuffix(QStringLiteral("custom")) ==
            QStringLiteral("custom.zip"),
        QStringLiteral("自定义名称自动补 .zip"));
  check(ant_ui::storage::ensureLogArchiveSuffix(QStringLiteral("custom.ZIP")) ==
            QStringLiteral("custom.ZIP"),
        QStringLiteral("已有 .zip 不重复追加"));

  std::printf("[2] config parsing\n");
  QTemporaryDir configDir;
  check(configDir.isValid(), QStringLiteral("临时配置目录可用"));
  if (configDir.isValid())
  {
    const QString path = configDir.filePath(QStringLiteral("custom.json"));
    check(writeUtf8(path, R"({
      "logging": {
        "enabled": false,
        "file_name_format": "support_%Y%m%d_%H%M%S"
      }
    })"),
          QStringLiteral("写入自定义 logging 配置"));
    const QStringList arguments{QStringLiteral("log_export_smoke"), QStringLiteral("--config"),
                                path};
    const LogExportSettings custom = ant_ui::storage::resolveLogExportSettings(arguments);
    check(!custom.enabled, QStringLiteral("logging.enabled=false 生效"));
    check(custom.fileNameFormat == QStringLiteral("support_%Y%m%d_%H%M%S"),
          QStringLiteral("logging.file_name_format 生效"));
    check(ant_ui::storage::defaultLogExportFileName(fixed, custom) ==
              QStringLiteral("support_20261218_091806.zip"),
          QStringLiteral("配置的命名格式生成默认文件名"));

    check(writeUtf8(path, R"({
      "log": {
        "enabled": "on",
        "name_format": "short_%H%M%S.zip"
      }
    })"),
          QStringLiteral("写入别名写法"));
    const LogExportSettings alias = ant_ui::storage::resolveLogExportSettings(arguments);
    check(alias.enabled, QStringLiteral("log 段和 name_format 别名可用"));
    check(ant_ui::storage::defaultLogExportFileName(fixed, alias) ==
              QStringLiteral("short_091806.zip"),
          QStringLiteral("带 .zip 的格式不重复追加后缀"));

    check(writeUtf8(path, R"({
      "logging": { "enabled": "maybe", "file_name_format": 42 }
    })"),
          QStringLiteral("写入非法值配置"));
    const LogExportSettings fallback = ant_ui::storage::resolveLogExportSettings(arguments);
    check(fallback.enabled, QStringLiteral("非法 enabled 回退默认 true"));
    check(fallback.fileNameFormat == defaults.fileNameFormat,
          QStringLiteral("非法命名格式回退默认"));
  }

  std::printf("[3] runtime backend output\n");
  RuntimeLog& runtime = RuntimeLog::instance();
  runtime.installQtMessageHandler();
  runtime.setEnabled(true);
  runtime.clear();
  runtime.appendRawOutput(QStringLiteral("editor stdout line\n"));
  runtime.appendLogLine(QStringLiteral("WARN"), QStringLiteral("通信日志条目"),
                        QDateTime(QDate(2026, 12, 18), QTime(9, 18, 6, 123)));
  qInfo().noquote() << QStringLiteral("qt-probe-091806");
  const QString backend = runtime.backendText();
  check(backend.contains(QStringLiteral("editor stdout line")),
        QStringLiteral("原始后台输出进入缓冲"));
  check(backend.contains(QStringLiteral("[2026-12-18 09:18:06.123] [WARN] 通信日志条目")),
        QStringLiteral("通信/状态日志带本地时间进入缓冲"));
  check(backend.contains(QStringLiteral("qt-probe-091806")),
        QStringLiteral("Qt 消息处理器捕获 qInfo"));
  runtime.setEnabled(false);
  runtime.clear();
  runtime.appendRawOutput(QStringLiteral("must-not-appear"));
  runtime.appendLogLine(QStringLiteral("INFO"), QStringLiteral("must-not-appear"));
  check(runtime.backendText().isEmpty(), QStringLiteral("logging.enabled=false 时不采集"));
  runtime.setEnabled(true);
  runtime.clear();
  runtime.appendRawOutput(backend);

  std::printf("[4] text and ZIP round trip\n");
  const QString exportedAt =
      QDateTime(QDate(2026, 12, 18), QTime(9, 18, 6)).toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
  const QString operationText =
      QStringLiteral("[2026-12-18 09:17:00] [添加站点] 新建站点 A\n    坐标 x=1, y=2");
  const QString text = ant_ui::storage::buildLogExportText(
      backend, operationText, fixed, QStringLiteral("感知控制台"));
  check(text.contains(QStringLiteral("导出时间：%1").arg(exportedAt)),
        QStringLiteral("TXT 带导出时间"));
  check(text.contains(QStringLiteral("所在工具页：感知控制台\r\n")),
        QStringLiteral("TXT 带所在工具页"));
  check(text.contains(QStringLiteral("[后台输出]")) &&
            text.contains(QStringLiteral("editor stdout line")) &&
            text.contains(QStringLiteral("qt-probe-091806")),
        QStringLiteral("TXT 包含后台输出"));
  check(text.contains(QStringLiteral("[操作日志]")) &&
            text.contains(QStringLiteral("[添加站点] 新建站点 A")),
        QStringLiteral("TXT 包含操作日志"));
  check(text.contains(QStringLiteral("\r\n")), QStringLiteral("TXT 使用 CRLF"));
  const QString emptyText = ant_ui::storage::buildLogExportText(
      QString(), QString(), fixed, QString());
  check(emptyText.contains(QStringLiteral("（暂无后台输出）")) &&
            emptyText.contains(QStringLiteral("（暂无操作日志）")),
        QStringLiteral("空来源写明暂无"));

  QTemporaryDir outputDir;
  check(outputDir.isValid(), QStringLiteral("临时输出目录可用"));
  if (outputDir.isValid())
  {
    const QString zipPath = QDir(outputDir.path()).filePath(QStringLiteral("custom-report.zip"));
    QString error;
    bool written =
        ant_ui::storage::writeLogExportArchive(zipPath, backend, operationText, fixed,
                                               QStringLiteral("部署工具"), &error);
    check(written, QStringLiteral("写出自定义名称 ZIP：%1").arg(error));
    QFile zipFile(zipPath);
    check(zipFile.exists() && zipFile.size() > 0, QStringLiteral("ZIP 文件存在且非空"));
    check(zipFile.open(QIODevice::ReadOnly), QStringLiteral("可读取 ZIP"));
    const QByteArray zipBytes = zipFile.readAll();
    QHash<QString, QByteArray> entries;
    written = ant_ui::storage::readZipArchiveEntries(
        zipBytes, QStringList{QStringLiteral("custom-report.txt")}, QStringList(), &entries,
        &error);
    check(written, QStringLiteral("ZIP 内含同名 TXT：%1").arg(error));
    const QByteArray payload = entries.value(QStringLiteral("custom-report.txt"));
    check(payload.startsWith("\xEF\xBB\xBF"), QStringLiteral("TXT 带 UTF-8 BOM"));
    const QString inside = QString::fromUtf8(payload.mid(3));
    check(inside.contains(QStringLiteral("所在工具页：部署工具\r\n")),
          QStringLiteral("ZIP 内 TXT 保留所在工具页"));
    check(inside.contains(QStringLiteral("editor stdout line")) &&
              inside.contains(QStringLiteral("[添加站点] 新建站点 A")),
          QStringLiteral("ZIP 内 TXT 同时包含后台输出与操作日志"));

    const QString defaultPath =
        QDir(outputDir.path()).filePath(ant_ui::storage::defaultLogExportFileName(fixed));
    written =
        ant_ui::storage::writeLogExportArchive(defaultPath, backend, QString(), fixed,
                                               QStringLiteral("部署工具"), &error);
    check(written, QStringLiteral("写出默认名称 ZIP：%1").arg(error));
    QFile defaultFile(defaultPath);
    check(defaultFile.exists(), QStringLiteral("默认 ZIP 存在"));
    if (defaultFile.open(QIODevice::ReadOnly))
    {
      QHash<QString, QByteArray> defaultEntries;
      written = ant_ui::storage::readZipArchiveEntries(
          defaultFile.readAll(), QStringList{QStringLiteral("log20261218-091806.txt")},
          QStringList(), &defaultEntries, &error);
      check(written, QStringLiteral("默认 ZIP 内 TXT 与 ZIP 同名主干：%1").arg(error));
    }
  }

  if (g_failures == 0)
  {
    std::printf("log_export_smoke: OK\n");
    return 0;
  }
  std::fprintf(stderr, "log_export_smoke: %d failure(s)\n", g_failures);
  return 1;
}

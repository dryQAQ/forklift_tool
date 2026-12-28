#include "ant_ui/perception/perception_profile_store.h"
#include "ant_ui/storage/remote_fs.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QTextStream>

#include <cstdio>

using namespace ant_ui::perception;

static QByteArray readFile(const QString& path)
{
  QFile f(path);
  return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

static QString compact(const PerceptionConfig& c)
{
  return QString::fromUtf8(QJsonDocument(configToJson(c)).toJson(QJsonDocument::Compact));
}

int main(int argc, char** argv)
{
  QCoreApplication app(argc, argv);
  if (argc < 2)
  {
    std::fprintf(stderr, "usage: profile_probe <perception-root>\n");
    return 64;
  }
  const QString fsRoot = QDir(QDir::fromNativeSeparators(QString::fromLocal8Bit(argv[1]))).absolutePath();
  const QString relativeRoot = argc >= 3 ? QString::fromLocal8Bit(argv[2]) : QStringLiteral("perception");
  ant_ui::view::LocalFs fs(fsRoot);
  PerceptionProfileStore store(&fs, relativeRoot);
  std::printf("fsRoot=%s relativeRoot=%s profiles=%s exists=%d\n", fsRoot.toUtf8().constData(),
              relativeRoot.toUtf8().constData(), store.profilesRoot().toUtf8().constData(),
              fs.exists(store.profilesRoot()) ? 1 : 0);
  QVector<SuiteInfo> suites;
  QString error;
  if (!store.list(&suites, &error))
  {
    std::fprintf(stderr, "list failed: %s\n", error.toUtf8().constData());
    return 1;
  }
  std::printf("listed %d suites (warning: %s)\n", suites.size(), error.toUtf8().constData());
  int failures = 0;
  for (const SuiteInfo& info : suites)
  {
    PerceptionConfig config;
    QString e;
    const bool loaded = store.load(info.id, &config, &e);
    const QString validation = loaded ? validateConfig(config) : QStringLiteral("load-failed");
    std::printf("[%s] dir=%s load=%d validation=%s sensors=%d dirs=%d route.enabled=%d warnings=%d\n",
                info.id.toUtf8().constData(), store.suiteDirectory(info.id).toUtf8().constData(),
                loaded ? 1 : 0,
                validation.isEmpty() ? "ok" : validation.toUtf8().constData(), config.sensors.size(),
                config.directions.size(), config.route.enabled ? 1 : 0,
                configWarnings(config).size());
    if (!loaded)
    {
      std::printf("    load error: %s\n", e.toUtf8().constData());
      ++failures;
      continue;
    }
    if (!validation.isEmpty())
    {
      ++failures;
      continue;
    }
    const QString before = compact(config);
    const QString dir = store.suiteDirectory(info.id);
    QString saveError;
    if (!store.save(config, QHash<QString, QByteArray>(), &saveError))
    {
      std::printf("    save FAILED: %s\n", saveError.toUtf8().constData());
      ++failures;
      continue;
    }
    if (!saveError.isEmpty())
    {
      std::printf("    save warning: %s\n", saveError.toUtf8().constData());
    }
    PerceptionConfig after;
    QString loadAfterError;
    if (!store.load(info.id, &after, &loadAfterError))
    {
      std::printf("    reload FAILED: %s\n", loadAfterError.toUtf8().constData());
      ++failures;
      continue;
    }
    if (compact(after) != before)
    {
      std::printf("    round-trip MISMATCH\n");
      ++failures;
      // print small diff hints
      const QJsonObject a = QJsonDocument::fromJson(before.toUtf8()).object();
      const QJsonObject b = QJsonDocument(configToJson(after)).object();
      Q_UNUSED(a) Q_UNUSED(b)
    }
    // Ensure the four files are still present and parseable via a fresh load.
    for (const QString& name : PerceptionProfileStore::fileNames())
    {
      if (!fs.exists(dir + "/" + name))
      {
        std::printf("    missing after save: %s\n", name.toUtf8().constData());
        ++failures;
      }
    }
  }
  std::printf("profile_probe: %s (%d failures)\n", failures == 0 ? "PASS" : "FAIL", failures);
  return failures == 0 ? 0 : 10;
}

#include "ant_ui/perception/perception_profile_store.h"
#include "ant_ui/perception/perception_types.h"
#include "ant_ui/storage/remote_fs.h"

#include <QCoreApplication>
#include <QDir>
#include <QTextStream>
#include <cstdio>

int main(int argc, char** argv)
{
  QCoreApplication app(argc, argv);
  if (argc < 2)
  {
    return 2;
  }
  const QString root = QDir::fromNativeSeparators(QString::fromLocal8Bit(argv[1]));
  ant_ui::view::LocalFs fs((QString()));
  ant_ui::perception::PerceptionProfileStore store(&fs, root);
  QVector<ant_ui::perception::SuiteInfo> suites;
  QString error;
  if (!store.list(&suites, &error))
  {
    std::printf("LIST FAIL: %s\n", error.toUtf8().constData());
    return 1;
  }
  std::printf("listed %d suites warning=%s\n", suites.size(), error.toUtf8().constData());
  int invalid = 0;
  for (const auto& s : suites)
  {
    ant_ui::perception::PerceptionConfig c;
    QString e;
    if (!store.load(s.id, &c, &e))
    {
      std::printf("LOAD FAIL %s: %s\n", s.id.toUtf8().constData(), e.toUtf8().constData());
      ++invalid;
      continue;
    }
    const QString v = ant_ui::perception::validateConfig(c);
    if (!v.isEmpty())
    {
      std::printf("INVALID %s id=%s sensors=%d dirs=%d: %s\n", s.id.toUtf8().constData(),
                  c.suite.id.toUtf8().constData(), c.sensors.size(), c.directions.size(),
                  v.toUtf8().constData());
      ++invalid;
    }
    else
    {
      std::printf("OK %s name=%s sensors=%d dirs=%d\n", s.id.toUtf8().constData(),
                  c.suite.name.toUtf8().constData(), c.sensors.size(), c.directions.size());
    }
  }
  return invalid == 0 ? 0 : 1;
}

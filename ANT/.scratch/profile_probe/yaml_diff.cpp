#include <yaml-cpp/yaml.h>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QString>
#include <cstdio>
#include <string>

static void walk(const YAML::Node& a, const YAML::Node& b, const std::string& path, int* diffs)
{
  const bool am = a && a.IsMap();
  const bool bm = b && b.IsMap();
  const bool as = a && a.IsSequence();
  const bool bs = b && b.IsSequence();
  if (am && bm)
  {
    for (const auto& it : a)
    {
      std::string k = it.first.as<std::string>();
      if (!b[k]) { std::printf("  only-src %s/%s\n", path.c_str(), k.c_str()); ++*diffs; }
      else walk(it.second, b[k], path + "/" + k, diffs);
    }
    for (const auto& it : b)
    {
      std::string k = it.first.as<std::string>();
      if (!a[k]) { std::printf("  only-dst %s/%s\n", path.c_str(), k.c_str()); ++*diffs; }
    }
    return;
  }
  if (as && bs)
  {
    if (a.size() != b.size()) { std::printf("  listlen %s: %d -> %d\n", path.c_str(), (int)a.size(), (int)b.size()); ++*diffs; return; }
    for (std::size_t i = 0; i < a.size(); ++i) walk(a[i], b[i], path + "[" + std::to_string(i) + "]", diffs);
    return;
  }
  if ((int)a.Type() != (int)b.Type())
  {
    std::printf("  type %s: %d -> %d\n", path.c_str(), (int)a.Type(), (int)b.Type()); ++*diffs; return;
  }
  if (!a && !b) return;
  try
  {
    if (a.as<std::string>() != b.as<std::string>())
    {
      std::printf("  value %s: '%s' -> '%s'\n", path.c_str(), a.as<std::string>().c_str(), b.as<std::string>().c_str());
      ++*diffs;
    }
  }
  catch (...) {}
}

int main(int argc, char** argv)
{
  if (argc < 3) return 64;
  const QString src = QDir::fromNativeSeparators(QString::fromLocal8Bit(argv[1]));
  const QString dst = QDir::fromNativeSeparators(QString::fromLocal8Bit(argv[2]));
  int totalDiffs = 0, files = 0;
  const QStringList dirs = QDir(src).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
  for (const QString& d : dirs)
  {
    const QStringList names = QDir(src + "/" + d).entryList(QDir::Files);
    for (const QString& n : names)
    {
      QFile fa(src + "/" + d + "/" + n), fb(dst + "/" + d + "/" + n);
      if (!fa.open(QIODevice::ReadOnly) || !fb.open(QIODevice::ReadOnly)) continue;
      const QByteArray ba = fa.readAll(), bb = fb.readAll();
      if (ba == bb) continue;
      ++files;
      YAML::Node a, b;
      try { a = YAML::Load(std::string(ba.constData(), (size_t)ba.size())); b = YAML::Load(std::string(bb.constData(), (size_t)bb.size())); }
      catch (const std::exception& e) { std::printf("parse fail %s/%s: %s\n", d.toUtf8().constData(), n.toUtf8().constData(), e.what()); ++totalDiffs; continue; }
      int diffs = 0;
      walk(a, b, "", &diffs);
      if (diffs)
      {
        std::printf("SEMANTIC DIFF %s/%s (%d)\n", d.toUtf8().constData(), n.toUtf8().constData(), diffs);
        totalDiffs += diffs;
      }
    }
  }
  std::printf("yaml_diff: changed files=%d semanticDiffs=%d\n", files, totalDiffs);
  return totalDiffs ? 10 : 0;
}

#include "ant_ui/storage/zip_archive.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFile>

int main(int argc, char** argv)
{
  QCoreApplication app(argc, argv);
  using namespace ant_ui::storage;
  const QString nonAsciiName = QStringLiteral("calibration/sensors（复件）.yaml");
  QList<ZipEntry> files;
  ZipEntry entry;
  entry.name = nonAsciiName;
  entry.data = QByteArray("runtime: v1\n");
  files.append(entry);
  const QStringList directories{QStringLiteral("calibration")};
  QByteArray archive;
  QString error;
  const bool wrote = writeZipArchiveTree(files, directories, &archive, &error);
  qDebug().noquote() << "write:" << wrote << error << archive.size();

  QList<ZipEntry> outFiles;
  QStringList outDirectories;
  error.clear();
  const bool read = readZipArchiveTree(archive, &outFiles, &outDirectories, &error);
  qDebug().noquote() << "read tree:" << read << error;
  if (read && !outFiles.isEmpty())
  {
    qDebug().noquote() << "name:" << outFiles.first().name << "size:" << outFiles.first().data.size();
  }
  return read ? 0 : 1;
}

#include "ant_ui/perception/perception_local_store.h"

#include "ant_ui/storage/remote_fs.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>

namespace ant_ui
{
namespace perception
{
namespace
{

constexpr qint64 kMaxSuiteFileBytes = 4 * 1024 * 1024;
const QString kTrainingFormat = QStringLiteral("ant_ui.perception.training.v1");
const QString kVehicleTrainingRoot = QStringLiteral("perception-training");

bool storeError(QString* error, const QString& text)
{
  if (error != nullptr)
  {
    *error = text;
  }
  return false;
}

bool parseTrainingBytes(const QByteArray& bytes, const QString& expectedId,
                        const QString& storageLabel, PerceptionConfig* config, QString* error)
{
  if (config == nullptr)
  {
    return storeError(error, QStringLiteral("内部错误：套件配置输出为空"));
  }
  if (bytes.size() > kMaxSuiteFileBytes)
  {
    return storeError(error, QStringLiteral("%1套件文件超过 4 MiB 上限").arg(storageLabel));
  }
  QJsonParseError parseError{};
  const QJsonDocument document = QJsonDocument::fromJson(bytes, &parseError);
  if (parseError.error != QJsonParseError::NoError || !document.isObject())
  {
    return storeError(error, QStringLiteral("%1套件文件不是有效 JSON").arg(storageLabel));
  }
  const QJsonObject root = document.object();
  if (root.value(QStringLiteral("format")).toString() != kTrainingFormat)
  {
    return storeError(error, QStringLiteral("%1套件文件格式版本不受支持").arg(storageLabel));
  }
  PerceptionConfig parsed;
  QString configError;
  if (!configFromJson(root.value(QStringLiteral("config")), &parsed, &configError))
  {
    return storeError(error, configError);
  }
  if (parsed.suite.id != expectedId)
  {
    return storeError(error, QStringLiteral("%1套件文件名与内部 id 不一致").arg(storageLabel));
  }
  *config = parsed;
  return true;
}

}  // namespace

PerceptionLocalStore::PerceptionLocalStore(const QString& root)
  : root_(root.trimmed())
{
  if (root_.isEmpty())
  {
    root_ = defaultRoot();
  }
  root_ = QDir::cleanPath(QDir::fromNativeSeparators(root_));
}

PerceptionLocalStore PerceptionLocalStore::remote(view::IRemoteFs* fs, const QString& root)
{
  PerceptionLocalStore store(kVehicleTrainingRoot);
  store.remote_ = true;
  store.remoteFs_ = fs;
  const QString normalized = QDir::cleanPath(QDir::fromNativeSeparators(root.trimmed()));
  store.root_ = normalized.isEmpty() || normalized == QStringLiteral(".") ? kVehicleTrainingRoot
                                                                         : normalized;
  return store;
}

QString PerceptionLocalStore::defaultRoot()
{
  QString base = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
  if (base.isEmpty())
  {
    base = QDir::home().filePath(QStringLiteral(".ant_ui"));
  }
  return QDir(base).filePath(kVehicleTrainingRoot);
}

QString PerceptionLocalStore::fileFor(const QString& suiteId, QString* error) const
{
  static const QRegularExpression idPattern(
      QStringLiteral("^[A-Za-z][A-Za-z0-9_-]{0,63}$"));
  if (!idPattern.match(suiteId).hasMatch())
  {
    storeError(error, QStringLiteral("%1套件 id 格式不合法，拒绝访问文件")
                          .arg(remote_ ? QStringLiteral("车体") : QStringLiteral("本地")));
    return QString();
  }
  return QDir(root_).filePath(suiteId + QStringLiteral(".json"));
}

bool PerceptionLocalStore::list(QVector<SuiteInfo>* suites, QString* error) const
{
  if (suites == nullptr)
  {
    return storeError(error, QStringLiteral("内部错误：列表输出为空"));
  }
  suites->clear();
  if (remote_)
  {
    if (remoteFs_ == nullptr)
    {
      return storeError(error, QStringLiteral("车体文件服务不可用（未连接车体）"));
    }
    const QStringList names = remoteFs_->list(root_);
    for (const QString& name : names)
    {
      if (!name.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive))
      {
        continue;
      }
      const QString suiteId = name.left(name.size() - 5);
      const QString path = fileFor(suiteId, nullptr);
      if (path.isEmpty())
      {
        continue;
      }
      QString readError;
      const QByteArray bytes = remoteFs_->read(path, &readError);
      if (bytes.isEmpty() || bytes.size() > kMaxSuiteFileBytes)
      {
        continue;
      }
      PerceptionConfig parsed;
      if (!parseTrainingBytes(bytes, suiteId, QStringLiteral("车体"), &parsed, nullptr))
      {
        continue;
      }
      suites->append(parsed.suite);
    }
    if (error != nullptr)
    {
      error->clear();
    }
    return true;
  }

  const QDir directory(root_);
  if (!directory.exists())
  {
    if (error != nullptr)
    {
      error->clear();
    }
    return true;
  }
  const QFileInfoList files =
      directory.entryInfoList(QStringList() << QStringLiteral("*.json"), QDir::Files,
                              QDir::Name);
  for (const QFileInfo& file : files)
  {
    if (file.size() > kMaxSuiteFileBytes)
    {
      continue;
    }
    QFile input(file.absoluteFilePath());
    if (!input.open(QIODevice::ReadOnly))
    {
      continue;
    }
    const QByteArray bytes = input.readAll();
    input.close();
    PerceptionConfig parsed;
    if (!parseTrainingBytes(bytes, file.completeBaseName(), QStringLiteral("本地"), &parsed,
                            nullptr))
    {
      continue;
    }
    suites->append(parsed.suite);
  }
  if (error != nullptr)
  {
    error->clear();
  }
  return true;
}

bool PerceptionLocalStore::load(const QString& suiteId, PerceptionConfig* config,
                                QString* error) const
{
  if (config == nullptr)
  {
    return storeError(error, QStringLiteral("内部错误：套件配置输出为空"));
  }
  const QString path = fileFor(suiteId, error);
  if (path.isEmpty())
  {
    return false;
  }
  if (remote_)
  {
    if (remoteFs_ == nullptr)
    {
      return storeError(error, QStringLiteral("车体文件服务不可用（未连接车体）"));
    }
    QString readError;
    const QByteArray bytes = remoteFs_->read(path, &readError);
    if (!readError.isEmpty())
    {
      return storeError(error, QStringLiteral("无法打开车体训练套件：%1（%2）").arg(path, readError));
    }
    PerceptionConfig parsed;
    QString parseError;
    if (!parseTrainingBytes(bytes, suiteId, QStringLiteral("车体"), &parsed, &parseError))
    {
      return storeError(error, parseError);
    }
    *config = parsed;
    if (error != nullptr)
    {
      error->clear();
    }
    return true;
  }

  QFile input(path);
  if (!input.open(QIODevice::ReadOnly))
  {
    return storeError(error, QStringLiteral("无法打开本地训练套件：%1").arg(path));
  }
  if (input.size() > kMaxSuiteFileBytes)
  {
    return storeError(error, QStringLiteral("本地套件文件超过 4 MiB 上限"));
  }
  const QByteArray bytes = input.readAll();
  input.close();
  PerceptionConfig parsed;
  QString parseError;
  if (!parseTrainingBytes(bytes, suiteId, QStringLiteral("本地"), &parsed, &parseError))
  {
    return storeError(error, parseError);
  }
  *config = parsed;
  if (error != nullptr)
  {
    error->clear();
  }
  return true;
}

bool PerceptionLocalStore::save(PerceptionConfig config, QString* error)
{
  QString validationError = validateConfig(config);
  if (!validationError.isEmpty())
  {
    return storeError(error, validationError);
  }
  const QString path = fileFor(config.suite.id, error);
  if (path.isEmpty())
  {
    return false;
  }
  config.suite.isTemplate = false;
  config.suite.revision = remote_ ? QStringLiteral("vehicle") : QStringLiteral("local");
  config.configRevision = config.suite.revision;

  QJsonObject root;
  root.insert(QStringLiteral("format"), kTrainingFormat);
  root.insert(QStringLiteral("config"), configToJson(config));
  const QByteArray bytes = QJsonDocument(root).toJson(QJsonDocument::Indented);

  if (remote_)
  {
    if (remoteFs_ == nullptr)
    {
      return storeError(error, QStringLiteral("车体文件服务不可用（未连接车体）"));
    }
    QString writeError;
    if (!remoteFs_->writeAtomically(path, bytes, QByteArray(), &writeError))
    {
      return storeError(error, QStringLiteral("无法写入车体训练套件：%1（%2）").arg(path, writeError));
    }
    if (error != nullptr)
    {
      error->clear();
    }
    return true;
  }

  if (!QDir().mkpath(root_))
  {
    return storeError(error, QStringLiteral("无法创建本地训练目录：%1").arg(root_));
  }
  QSaveFile output(path);
  if (!output.open(QIODevice::WriteOnly))
  {
    return storeError(error, QStringLiteral("无法写入本地训练套件：%1").arg(path));
  }
  if (output.write(bytes) != bytes.size())
  {
    output.cancelWriting();
    return storeError(error, QStringLiteral("写入本地训练套件失败：%1").arg(path));
  }
  if (!output.commit())
  {
    return storeError(error, QStringLiteral("提交本地训练套件失败：%1").arg(path));
  }
  if (error != nullptr)
  {
    error->clear();
  }
  return true;
}

bool PerceptionLocalStore::remove(const QString& suiteId, QString* error)
{
  const QString path = fileFor(suiteId, error);
  if (path.isEmpty())
  {
    return false;
  }
  if (remote_)
  {
    if (remoteFs_ == nullptr)
    {
      return storeError(error, QStringLiteral("车体文件服务不可用（未连接车体）"));
    }
    QString removeError;
    if (!remoteFs_->remove(path, &removeError))
    {
      return storeError(error, QStringLiteral("无法删除车体训练套件：%1").arg(removeError));
    }
    if (error != nullptr)
    {
      error->clear();
    }
    return true;
  }
  if (!QFileInfo::exists(path))
  {
    return storeError(error, QStringLiteral("本地训练套件不存在：%1").arg(suiteId));
  }
  if (!QFile::remove(path))
  {
    return storeError(error, QStringLiteral("无法删除本地训练套件：%1").arg(path));
  }
  if (error != nullptr)
  {
    error->clear();
  }
  return true;
}

}  // namespace perception
}  // namespace ant_ui

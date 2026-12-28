#include "ant_ui/protocol/topic_filter.h"

#include "ant_ui/protocol/config_file.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>

namespace ant_ui
{
namespace protocol
{
namespace
{

/**
 * 空列表模式下的占位规则。
 *
 * 网关把"没有 subscribe"解释为全收，所以"一条都不收"必须显式给一条永远
 * 匹配不到的模式，而不是发空数组。
 */
const char* const kNoTopicsPattern = "/__ant_ui_no_topics__/*";

}  // namespace

bool validateTopicPattern(const QString& entry, QString* error)
{
  if (entry.isEmpty())
  {
    if (error != nullptr) *error = QStringLiteral("话题名为空");
    return false;
  }
  if (!entry.startsWith(QLatin1Char('/')))
  {
    if (error != nullptr) *error = QStringLiteral("话题必须以 / 开头：%1").arg(entry);
    return false;
  }
  if (entry.contains(QLatin1Char(' ')) || entry.contains(QStringLiteral("..")))
  {
    if (error != nullptr) *error = QStringLiteral("话题名含非法字符：%1").arg(entry);
    return false;
  }
  const int star = entry.indexOf(QLatin1Char('*'));
  if (star < 0)
  {
    return true;
  }
  if (entry.indexOf(QLatin1Char('*'), star + 1) >= 0)
  {
    if (error != nullptr) *error = QStringLiteral("只支持一个 *：%1").arg(entry);
    return false;
  }
  if (star != entry.size() - 1)
  {
    if (error != nullptr) *error = QStringLiteral("* 只能在末尾：%1").arg(entry);
    return false;
  }
  if (star == 0 || entry.at(star - 1) != QLatin1Char('/'))
  {
    if (error != nullptr) *error = QStringLiteral("模式必须以 / 收尾再跟 *（如 /task/*）：%1").arg(entry);
    return false;
  }
  return true;
}

bool TopicFilter::parseJson(const QByteArray& json, TopicFilter* out, QString* error)
{
  if (out == nullptr)
  {
    if (error != nullptr) *error = QStringLiteral("输出参数为空");
    return false;
  }

  QJsonParseError parseError{};
  const QJsonDocument document = QJsonDocument::fromJson(json, &parseError);
  if (parseError.error != QJsonParseError::NoError || !document.isObject())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("话题订阅配置解析失败：%1").arg(parseError.errorString());
    }
    return false;
  }

  const QJsonObject object = document.object();
  if (!object.contains(QStringLiteral("version")))
  {
    if (error != nullptr) *error = QStringLiteral("缺少 version");
    return false;
  }
  const int version = object.value(QStringLiteral("version")).toInt(-1);
  if (version != 1)
  {
    if (error != nullptr) *error = QStringLiteral("不支持 version=%1（当前只支持 1）").arg(version);
    return false;
  }

  TopicFilter parsed;
  const QString mode =
      object.value(QStringLiteral("mode")).toString(QStringLiteral("list")).trimmed().toLower();
  if (mode == QStringLiteral("all"))
  {
    parsed.mode_ = Mode::All;
    *out = parsed;
    return true;
  }
  if (mode != QStringLiteral("list"))
  {
    if (error != nullptr) *error = QStringLiteral("mode 只能是 list 或 all：%1").arg(mode);
    return false;
  }
  parsed.mode_ = Mode::List;

  const QJsonValue topicsValue = object.value(QStringLiteral("topics"));
  if (!topicsValue.isArray())
  {
    if (error != nullptr) *error = QStringLiteral("mode=list 时 topics 必须是数组");
    return false;
  }

  const QJsonArray topics = topicsValue.toArray();
  for (int i = 0; i < topics.size(); ++i)
  {
    const QJsonValue item = topics.at(i);
    QString name;
    int rateHz = 0;

    if (item.isString())
    {
      name = item.toString();
    }
    else if (item.isObject())
    {
      const QJsonObject entry = item.toObject();
      name = entry.value(QStringLiteral("name")).toString();
      if (entry.contains(QStringLiteral("rate_hz")))
      {
        const QJsonValue rateValue = entry.value(QStringLiteral("rate_hz"));
        if (!rateValue.isDouble())
        {
          if (error != nullptr)
          {
            *error = QStringLiteral("topics[%1].rate_hz 必须是数字").arg(i);
          }
          return false;
        }
        rateHz = rateValue.toInt(0);
        if (rateHz < 1 || rateHz > 50)
        {
          if (error != nullptr)
          {
            *error = QStringLiteral("topics[%1].rate_hz 必须在 1..50 之间").arg(i);
          }
          return false;
        }
      }
    }
    else
    {
      if (error != nullptr)
      {
        *error = QStringLiteral("topics[%1] 必须是字符串或对象").arg(i);
      }
      return false;
    }

    QString validateError;
    if (!validateTopicPattern(name, &validateError))
    {
      if (error != nullptr) *error = QStringLiteral("topics[%1]：%2").arg(i).arg(validateError);
      return false;
    }

    bool duplicate = false;
    for (const auto& rule : parsed.rules_)
    {
      if (rule.name == name)
      {
        duplicate = true;
        break;
      }
    }
    if (duplicate)
    {
      continue;
    }

    TopicRule rule;
    rule.name = name;
    rule.rateHz = rateHz;
    parsed.rules_.push_back(rule);
  }

  if (parsed.rules_.isEmpty())
  {
    // 显式写空列表 = 一条都不收；用占位模式表达，避免被网关当成"全收"。
    TopicRule none;
    none.name = QString::fromLatin1(kNoTopicsPattern);
    parsed.rules_.push_back(none);
  }

  *out = parsed;
  return true;
}

bool TopicFilter::loadFile(const QString& path, TopicFilter* out, QString* error)
{
  // 只认统一配置里的 topics 段；旧 topics.json 不再读取。
  QJsonObject section;
  const ConfigSectionResult result =
      readConfigSection(path, configSectionTopics(), &section, error);
  if (result == ConfigSectionResult::Failed)
  {
    return false;
  }
  if (result == ConfigSectionResult::Missing)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("%1 没有 topics 段").arg(path);
    }
    return false;
  }
  const QByteArray json = QJsonDocument(section).toJson(QJsonDocument::Compact);
  if (!parseJson(json, out, error))
  {
    if (error != nullptr) *error = QStringLiteral("%1：%2").arg(path, *error);
    return false;
  }
  out->setSourcePath(path);
  return true;
}

QString TopicFilter::resolvePath(const QStringList& arguments)
{
  const QString explicitPath = configArgumentValue(arguments, QStringLiteral("--topics-config"));
  if (!explicitPath.isEmpty())
  {
    return explicitPath;
  }

  // --config > 程序目录/当前目录/用户目录的 ant_ui.json（topics 段）。
  // 没有 topics 段 = 全收；旧 topics.json 不再读取。
  const QString explicitUnified = explicitUnifiedConfigPath(arguments);
  if (!explicitUnified.isEmpty())
  {
    if (!QFileInfo::exists(explicitUnified))
    {
      return {};
    }
    return configFileHasSection(explicitUnified, configSectionTopics()) ? explicitUnified
                                                                        : QString();
  }
  const QString unified = autoUnifiedConfigPath();
  if (!unified.isEmpty() && configFileHasSection(unified, configSectionTopics()))
  {
    return unified;
  }
  return {};
}

QStringList TopicFilter::entries() const
{
  QStringList out;
  out.reserve(rules_.size());
  for (const auto& rule : rules_)
  {
    out.append(rule.name);
  }
  return out;
}

QHash<QString, int> TopicFilter::rates() const
{
  QHash<QString, int> out;
  for (const auto& rule : rules_)
  {
    if (rule.rateHz > 0)
    {
      out.insert(rule.name, rule.rateHz);
    }
  }
  return out;
}

TopicFilter TopicFilter::filtered(const std::function<bool(const TopicRule&)>& keep) const
{
  TopicFilter out = *this;
  if (!keep)
  {
    return out;
  }

  QVector<TopicRule> kept;
  kept.reserve(rules_.size());
  for (const auto& rule : rules_)
  {
    if (keep(rule))
    {
      kept.push_back(rule);
    }
  }

  if (kept.isEmpty() && out.mode_ == Mode::List)
  {
    TopicRule none;
    none.name = QString::fromLatin1(kNoTopicsPattern);
    kept.push_back(none);
  }
  out.rules_ = kept;
  return out;
}

}  // namespace protocol
}  // namespace ant_ui

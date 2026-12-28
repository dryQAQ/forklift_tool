/**
 * @file config_edit.h
 * @brief 统一配置 ant_ui.json 的「定点写回」：改 display.font_family /
 *        display.font_size 与 display.theme_* 界面配色，保留注释、键顺序与其他模块。
 *
 * 为什么不整份 QJsonDocument 重写：ant_ui.json 是现场手改的配置文件，带大量
 * 行注释、块注释和说明。整份重排会丢掉这些内容（以及用户自己的排版），
 * 所以这里先用 QJsonDocument 校验，再用一个能跳过字符串/注释的小扫描器定位
 * 目标成员的值区间：已有成员只替换值文本，缺成员/缺 display 段时按原缩进和
 * 换行风格插入；写文件走 QSaveFile，失败不会留下半截配置。
 *
 * 实现保持 header-only（同 ui/page_settings.h、ui/app_title.h）：主程序与
 * 单元测试直接 include 即可，不需要同时维护 qmake / CMake 两份 .cpp 清单。
 * 依赖 protocol/json_text.cpp 的 stripJsonComments()，使用方需链接它。
 */
#ifndef ANT_UI_PROTOCOL_CONFIG_EDIT_H
#define ANT_UI_PROTOCOL_CONFIG_EDIT_H

#include "ant_ui/protocol/config_file.h"
#include "ant_ui/protocol/json_text.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QMap>
#include <QSaveFile>
#include <QStandardPaths>
#include <QString>
#include <QStringList>
#include <QVector>

#include <algorithm>

namespace ant_ui
{
namespace protocol
{

/** @brief 主题页「界面字体」要显示/保存的值。 */
struct DisplayFontSetting
{
  /** @brief 字体族；空 = 跟随系统。多个候选（逗号分隔）时取第一个。 */
  QString family;
  /** @brief 界面字号（磅）；0 = 保留各控件原有字号层级。 */
  int size{0};
};

namespace config_edit_detail
{

inline bool isJsonSpace(char value)
{
  return value == ' ' || value == '\t' || value == '\r' || value == '\n';
}

/** @brief 跳过空白、行注释与块注释，返回下一个有效字符下标。 */
inline int skipJsonTrivia(const QByteArray& text, int pos)
{
  const int size = text.size();
  while (pos < size)
  {
    const char value = text.at(pos);
    if (isJsonSpace(value))
    {
      ++pos;
      continue;
    }
    if (value == '/' && pos + 1 < size)
    {
      const char next = text.at(pos + 1);
      if (next == '/')
      {
        pos += 2;
        while (pos < size && text.at(pos) != '\n')
        {
          ++pos;
        }
        continue;
      }
      if (next == '*')
      {
        pos += 2;
        while (pos + 1 < size && !(text.at(pos) == '*' && text.at(pos + 1) == '/'))
        {
          ++pos;
        }
        pos = pos + 1 < size ? pos + 2 : size;
        continue;
      }
    }
    break;
  }
  return pos;
}

/** @brief 从开引号扫到闭引号之后；失败返回 -1。字符串内的转义会跳过。 */
inline int scanJsonStringEnd(const QByteArray& text, int pos)
{
  if (pos < 0 || pos >= text.size() || text.at(pos) != '"')
  {
    return -1;
  }
  ++pos;
  bool escaped = false;
  while (pos < text.size())
  {
    const char value = text.at(pos);
    if (escaped)
    {
      escaped = false;
      ++pos;
      continue;
    }
    if (value == '\\')
    {
      escaped = true;
      ++pos;
      continue;
    }
    if (value == '"')
    {
      return pos + 1;
    }
    ++pos;
  }
  return -1;
}

/**
 * @brief 从 `{` / `[` 扫到匹配的收尾字符之后；失败返回 -1。
 *
 * 只统计同一种括号的嵌套层数：对象里的数组、数组里的对象都仍由各自的收尾
 * 字符正确配对；字符串和注释内的括号不会参与计数。
 */
inline int scanJsonCompositeEnd(const QByteArray& text, int pos)
{
  if (pos < 0 || pos >= text.size())
  {
    return -1;
  }
  const char open = text.at(pos);
  if (open != '{' && open != '[')
  {
    return -1;
  }
  const char close = open == '{' ? '}' : ']';
  int depth = 0;
  while (pos < text.size())
  {
    const char value = text.at(pos);
    if (value == '"')
    {
      pos = scanJsonStringEnd(text, pos);
      if (pos < 0)
      {
        return -1;
      }
      continue;
    }
    if (value == '/' && pos + 1 < text.size() &&
        (text.at(pos + 1) == '/' || text.at(pos + 1) == '*'))
    {
      pos = skipJsonTrivia(text, pos);
      continue;
    }
    if (value == open)
    {
      ++depth;
      ++pos;
      continue;
    }
    if (value == close)
    {
      --depth;
      ++pos;
      if (depth == 0)
      {
        return pos;
      }
      continue;
    }
    ++pos;
  }
  return -1;
}

/** @brief 跳过一个 JSON 值，返回值结束后的下标；失败返回 -1。 */
inline int skipJsonValue(const QByteArray& text, int pos)
{
  pos = skipJsonTrivia(text, pos);
  if (pos < 0 || pos >= text.size())
  {
    return -1;
  }
  const char value = text.at(pos);
  if (value == '"')
  {
    return scanJsonStringEnd(text, pos);
  }
  if (value == '{' || value == '[')
  {
    return scanJsonCompositeEnd(text, pos);
  }

  const int begin = pos;
  while (pos < text.size())
  {
    const char ch = text.at(pos);
    if (ch == ',' || ch == '}' || ch == ']' || isJsonSpace(ch))
    {
      break;
    }
    if (ch == '/' && pos + 1 < text.size() &&
        (text.at(pos + 1) == '/' || text.at(pos + 1) == '*'))
    {
      break;
    }
    ++pos;
  }
  return pos > begin ? pos : -1;
}

/** @brief 一个直接成员的 key / value 文本区间（不含逗号与空白）。 */
struct JsonMemberSpan
{
  int keyStart{-1};
  int keyEnd{-1};
  int valueStart{-1};
  int valueEnd{-1};
};

/**
 * @brief 扫描一个 JSON 对象的直接成员。
 *
 * @param openBrace 指向对象的 `{`。
 * @param members   输出直接成员区间。
 * @param closeBrace 输出对象 `}` 的下标。
 */
inline bool scanJsonObjectMembers(const QByteArray& text, int openBrace,
                                  QVector<JsonMemberSpan>* members, int* closeBrace,
                                  QString* error)
{
  if (members == nullptr || closeBrace == nullptr || openBrace < 0 ||
      openBrace >= text.size() || text.at(openBrace) != '{')
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("对象起始位置无效");
    }
    return false;
  }
  members->clear();
  int pos = openBrace + 1;
  while (true)
  {
    pos = skipJsonTrivia(text, pos);
    if (pos >= text.size())
    {
      if (error != nullptr)
      {
        *error = QStringLiteral("对象未闭合");
      }
      return false;
    }
    if (text.at(pos) == '}')
    {
      *closeBrace = pos;
      return true;
    }
    if (text.at(pos) != '"')
    {
      if (error != nullptr)
      {
        *error = QStringLiteral("对象成员的键不是字符串");
      }
      return false;
    }

    JsonMemberSpan member;
    member.keyStart = pos;
    member.keyEnd = scanJsonStringEnd(text, pos);
    if (member.keyEnd < 0)
    {
      if (error != nullptr)
      {
        *error = QStringLiteral("对象成员的键字符串未闭合");
      }
      return false;
    }

    pos = skipJsonTrivia(text, member.keyEnd);
    if (pos >= text.size() || text.at(pos) != ':')
    {
      if (error != nullptr)
      {
        *error = QStringLiteral("对象成员缺少冒号");
      }
      return false;
    }
    ++pos;

    member.valueStart = skipJsonTrivia(text, pos);
    member.valueEnd = skipJsonValue(text, member.valueStart);
    if (member.valueEnd < 0)
    {
      if (error != nullptr)
      {
        *error = QStringLiteral("对象成员的值无效");
      }
      return false;
    }
    members->append(member);

    pos = skipJsonTrivia(text, member.valueEnd);
    if (pos >= text.size())
    {
      if (error != nullptr)
      {
        *error = QStringLiteral("对象未闭合");
      }
      return false;
    }
    if (text.at(pos) == ',')
    {
      ++pos;
      continue;
    }
    if (text.at(pos) == '}')
    {
      *closeBrace = pos;
      return true;
    }
    if (error != nullptr)
    {
      *error = QStringLiteral("对象成员之间缺少逗号");
    }
    return false;
  }
}

/** @brief 比较成员 key 是否是未转义的 ascii 键名。 */
inline bool jsonKeyEquals(const QByteArray& text, const JsonMemberSpan& member,
                          const char* key)
{
  if (member.keyStart < 0 || member.keyEnd <= member.keyStart)
  {
    return false;
  }
  const QByteArray token = text.mid(member.keyStart, member.keyEnd - member.keyStart);
  return token == QByteArray("\"") + QByteArray(key) + QByteArray("\"");
}

/** @brief 返回同名成员的最后一个下标（QJson 重复键以最后一个为准）；没有返回 -1。 */
inline int lastJsonMemberIndex(const QByteArray& text,
                               const QVector<JsonMemberSpan>& members, const char* key)
{
  int found = -1;
  for (int i = 0; i < members.size(); ++i)
  {
    if (jsonKeyEquals(text, members.at(i), key))
    {
      found = i;
    }
  }
  return found;
}

/** @brief 一行中 `pos` 之前（从上一个换行之后开始）的纯空白缩进。 */
inline QByteArray lineIndentBefore(const QByteArray& text, int pos)
{
  int lineStart = pos;
  while (lineStart > 0 && text.at(lineStart - 1) != '\n')
  {
    --lineStart;
  }
  for (int i = lineStart; i < pos; ++i)
  {
    const char value = text.at(i);
    if (value != ' ' && value != '\t')
    {
      return QByteArray();
    }
  }
  return text.mid(lineStart, pos - lineStart);
}

/** @brief 原文件是 CRLF 时插入内容也用 CRLF。 */
inline QByteArray newlineOf(const QByteArray& text)
{
  return text.contains("\r\n") ? QByteArray("\r\n") : QByteArray("\n");
}

/** @brief 把一个 QString 变成合法的 JSON 字符串 token（含两侧引号）。 */
inline QByteArray jsonQuotedString(const QString& value)
{
  QJsonArray array;
  array.append(value);
  const QByteArray encoded = QJsonDocument(array).toJson(QJsonDocument::Compact);
  if (encoded.size() >= 2 && encoded.startsWith('[') && encoded.endsWith(']'))
  {
    return encoded.mid(1, encoded.size() - 2);
  }
  return QByteArrayLiteral("\"\"");
}

/** @brief 指向一个待写入值区间的替换/插入操作。 */
struct TextEdit
{
  int start{-1};
  int end{-1};
  QByteArray replacement;
};

/** @brief 应用多个互不重叠的文本编辑；各自 start/end 基于原文本。 */
inline QByteArray applyTextEdits(const QByteArray& source, QVector<TextEdit> edits)
{
  std::sort(edits.begin(), edits.end(),
            [](const TextEdit& left, const TextEdit& right) {
              return left.start > right.start;
            });
  QByteArray output = source;
  for (const TextEdit& edit : edits)
  {
    if (edit.start < 0 || edit.end < edit.start || edit.start > output.size())
    {
      continue;
    }
    output.replace(edit.start, edit.end - edit.start, edit.replacement);
  }
  return output;
}

/** @brief 校验写回后的文本确实包含预期的 display.font_family / font_size。 */
inline bool validateDisplayFontOutput(const QByteArray& bytes,
                                      const DisplayFontSetting& setting, QString* error)
{
  QJsonParseError parseError{};
  const QJsonDocument document =
      QJsonDocument::fromJson(stripJsonComments(bytes), &parseError);
  if (parseError.error != QJsonParseError::NoError || !document.isObject())
  {
    if (error != nullptr)
    {
      *error = parseError.error != QJsonParseError::NoError
                   ? QStringLiteral("修改后的配置解析失败：%1").arg(parseError.errorString())
                   : QStringLiteral("修改后的配置顶层不是 JSON object");
    }
    return false;
  }
  const QJsonObject display =
      document.object().value(configSectionDisplay()).toObject();
  const QJsonValue family = display.value(QStringLiteral("font_family"));
  const QJsonValue size = display.value(QStringLiteral("font_size"));
  if (!family.isString() || family.toString() != setting.family)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("写回校验失败：display.font_family 与期望值不一致");
    }
    return false;
  }
  if (!size.isDouble() || size.toInt() != setting.size)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("写回校验失败：display.font_size 与期望值不一致");
    }
    return false;
  }
  return true;
}

}  // namespace config_edit_detail

/**
 * @brief 从统一配置的 display 段读取字体设置。
 *
 * 文件不存在、为空或没有 display 段时返回 true 并保持默认值（空字体 / 0 字号），
 * 便于设置窗口在首次运行时正常打开。文件存在但 JSON / 统一配置格式非法时返回
 * false 并写 error；非法字段只告警并回退默认值，不阻断界面。
 */
inline bool readDisplayFontSetting(const QString& path, DisplayFontSetting* setting,
                                   QString* error = nullptr)
{
  if (error != nullptr)
  {
    error->clear();
  }
  if (setting == nullptr)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("字体设置输出参数为空");
    }
    return false;
  }
  *setting = DisplayFontSetting();

  if (path.trimmed().isEmpty())
  {
    return true;
  }
  const QFileInfo info(path);
  if (!info.exists() || info.size() == 0)
  {
    return true;
  }

  QJsonObject display;
  const ConfigSectionResult result =
      readConfigSection(path, configSectionDisplay(), &display, error);
  if (result == ConfigSectionResult::Failed)
  {
    return false;
  }
  if (result == ConfigSectionResult::Missing)
  {
    return true;
  }

  const QJsonValue familyValue = display.value(QStringLiteral("font_family"));
  if (familyValue.isString())
  {
    QStringList candidates = familyValue.toString().split(QLatin1Char(','));
    if (!candidates.isEmpty())
    {
      setting->family = candidates.first().trimmed();
    }
  }
  else if (!familyValue.isUndefined() && !familyValue.isNull())
  {
    qWarning().noquote()
        << QStringLiteral("字体配置 %1：font_family 不是字符串，按跟随系统处理").arg(path);
  }

  const QJsonValue sizeValue = display.value(QStringLiteral("font_size"));
  bool sizeOk = false;
  int size = 0;
  if (sizeValue.isDouble())
  {
    // 与 FontSettings 一致：QJson 的 14.5 经 ConfigStore 会变成 "14.5"，
    // 不能 toInt，因此按文本再解析；非整数/非正数回退“保留默认”。
    size = QString::number(sizeValue.toDouble()).toInt(&sizeOk);
  }
  else if (sizeValue.isString())
  {
    size = sizeValue.toString().trimmed().toInt(&sizeOk);
  }
  else if (!sizeValue.isUndefined() && !sizeValue.isNull())
  {
    qWarning().noquote()
        << QStringLiteral("字体配置 %1：font_size 不是数字，按 0（保留默认字号）处理")
               .arg(path);
  }
  if (sizeOk && size > 0)
  {
    setting->size = size;
  }
  return true;
}

/**
 * @brief 字体设置的目标配置文件路径。
 *
 * 顺序与启动时查找显示配置一致：`--display-config` > `--config` > 自动找到的
 * `ant_ui.json`。都没有时：程序目录可写就用程序目录，否则用用户配置目录；
 * 这样“保存后再启动”一定能按同一顺序读回。
 */
inline QString unifiedConfigWritePath(
    const QStringList& arguments = QCoreApplication::arguments())
{
  const QString explicitDisplay =
      configArgumentValue(arguments, QStringLiteral("--display-config"));
  if (!explicitDisplay.isEmpty())
  {
    return explicitDisplay;
  }
  const QString explicitUnified = explicitUnifiedConfigPath(arguments);
  if (!explicitUnified.isEmpty())
  {
    return explicitUnified;
  }
  const QString existing = autoUnifiedConfigPath();
  if (!existing.isEmpty())
  {
    return existing;
  }

  const QString appDir = QCoreApplication::applicationDirPath();
  const QString appFile = QDir(appDir).filePath(unifiedConfigFileName());
  if (QFileInfo(appDir).isWritable())
  {
    return appFile;
  }
  const QString userDir =
      QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
  if (!userDir.isEmpty())
  {
    return QDir(userDir).filePath(unifiedConfigFileName());
  }
  return appFile;
}

/**
 * @brief 把字体设置写回统一配置的 display 段。
 *
 * 成功返回 true（文件可能是新建的，也可能是只改了两个值的文本）；失败返回 false
 * 并写 error，原文件不会被破坏。写入是定点文本编辑，注释、键顺序、其他 display
 * 键与其他模块都原样保留；写入前会重新解析校验修改后的完整文本。
 */
inline bool writeDisplayFontSetting(const QString& path,
                                    const DisplayFontSetting& rawSetting,
                                    QString* error = nullptr)
{
  using namespace config_edit_detail;

  if (error != nullptr)
  {
    error->clear();
  }
  const auto fail = [error](const QString& message) {
    if (error != nullptr)
    {
      *error = message;
    }
    return false;
  };

  const QString targetPath = path.trimmed();
  if (targetPath.isEmpty())
  {
    return fail(QStringLiteral("配置文件路径为空"));
  }

  DisplayFontSetting setting;
  setting.family = rawSetting.family.trimmed();
  setting.size = rawSetting.size < 0 ? 0 : rawSetting.size;

  const QFileInfo targetInfo(targetPath);
  if (targetInfo.exists() && !targetInfo.isFile())
  {
    return fail(QStringLiteral("配置路径不是普通文件：%1").arg(targetPath));
  }

  QByteArray original;
  if (targetInfo.exists())
  {
    QFile file(targetPath);
    if (!file.open(QIODevice::ReadOnly))
    {
      return fail(QStringLiteral("无法读取 %1：%2").arg(targetPath, file.errorString()));
    }
    original = file.readAll();
    if (file.error() != QFile::NoError)
    {
      return fail(QStringLiteral("读取 %1 失败：%2").arg(targetPath, file.errorString()));
    }
  }

  const QByteArray bom("\xEF\xBB\xBF");
  const bool hasBom = original.startsWith(bom);
  const QByteArray body = hasBom ? original.mid(3) : original;

  QByteArray edited;
  if (body.trimmed().isEmpty())
  {
    edited = QByteArrayLiteral(
        "{\n"
        "  \"version\": 1,\n"
        "  \"display\": {\n"
        "    \"font_family\": ") +
        jsonQuotedString(setting.family) + QByteArrayLiteral(",\n") +
        QByteArrayLiteral("    \"font_size\": ") + QByteArray::number(setting.size) +
        QByteArrayLiteral("\n"
                          "  }\n"
                          "}\n");
  }
  else
  {
    QJsonParseError parseError{};
    const QJsonDocument document =
        QJsonDocument::fromJson(stripJsonComments(body), &parseError);
    if (parseError.error != QJsonParseError::NoError)
    {
      return fail(QStringLiteral("%1 解析失败：%2")
                      .arg(targetPath, parseError.errorString()));
    }
    if (!document.isObject())
    {
      return fail(QStringLiteral("%1 顶层必须是 JSON object").arg(targetPath));
    }
    const QJsonObject root = document.object();
    if (!isUnifiedConfigRoot(root))
    {
      return fail(QStringLiteral(
                      "%1 不是统一配置格式（缺少 protocol/display/teleop/topics 段），"
                      "未写入")
                      .arg(targetPath));
    }

    const int rootOpen = skipJsonTrivia(body, 0);
    if (rootOpen < 0 || rootOpen >= body.size() || body.at(rootOpen) != '{')
    {
      return fail(QStringLiteral("%1：找不到顶层对象起始位置").arg(targetPath));
    }

    QVector<JsonMemberSpan> rootMembers;
    int rootClose = -1;
    QString scanError;
    if (!scanJsonObjectMembers(body, rootOpen, &rootMembers, &rootClose, &scanError))
    {
      return fail(QStringLiteral("%1：配置结构解析失败（%2）").arg(targetPath, scanError));
    }

    const QByteArray newline = newlineOf(body);
    QVector<TextEdit> edits;
    const int displayIndex =
        lastJsonMemberIndex(body, rootMembers, "display");

    if (displayIndex < 0)
    {
      // 没有 display 段：在顶层最后一个成员之后（或空对象内部）插入一段，
      // 复用原文件末尾的换行/注释/右花括号。
      const QByteArray rootIndent = lineIndentBefore(body, rootClose);
      const QByteArray displayIndent = rootIndent + QByteArrayLiteral("  ");
      const QByteArray fontIndent = displayIndent + QByteArrayLiteral("  ");

      QByteArray chunk;
      int insertPos = 0;
      if (rootMembers.isEmpty())
      {
        insertPos = rootOpen + 1;
        chunk += newline;
      }
      else
      {
        insertPos = rootMembers.last().valueEnd;
        chunk += ',';
        chunk += newline;
      }
      chunk += displayIndent + QByteArrayLiteral("\"display\": {") + newline;
      chunk += fontIndent + QByteArrayLiteral("\"font_family\": ") +
               jsonQuotedString(setting.family) + ',' + newline;
      chunk += fontIndent + QByteArrayLiteral("\"font_size\": ") +
               QByteArray::number(setting.size) + newline;
      chunk += displayIndent + '}';

      TextEdit edit;
      edit.start = insertPos;
      edit.end = insertPos;
      edit.replacement = chunk;
      edits.append(edit);
    }
    else
    {
      const JsonMemberSpan& displayMember = rootMembers.at(displayIndex);
      if (displayMember.valueStart < 0 || displayMember.valueStart >= body.size() ||
          body.at(displayMember.valueStart) != '{')
      {
        return fail(QStringLiteral("%1：display 不是对象，无法写入字体设置")
                        .arg(targetPath));
      }

      QVector<JsonMemberSpan> displayMembers;
      int displayClose = -1;
      if (!scanJsonObjectMembers(body, displayMember.valueStart, &displayMembers,
                                 &displayClose, &scanError))
      {
        return fail(
            QStringLiteral("%1：display 结构解析失败（%2）").arg(targetPath, scanError));
      }

      const int familyIndex =
          lastJsonMemberIndex(body, displayMembers, "font_family");
      const int sizeIndex =
          lastJsonMemberIndex(body, displayMembers, "font_size");

      if (familyIndex >= 0)
      {
        const JsonMemberSpan& member = displayMembers.at(familyIndex);
        TextEdit edit;
        edit.start = member.valueStart;
        edit.end = member.valueEnd;
        edit.replacement = jsonQuotedString(setting.family);
        edits.append(edit);
      }
      if (sizeIndex >= 0)
      {
        const JsonMemberSpan& member = displayMembers.at(sizeIndex);
        TextEdit edit;
        edit.start = member.valueStart;
        edit.end = member.valueEnd;
        edit.replacement = QByteArray::number(setting.size);
        edits.append(edit);
      }

      if (familyIndex < 0 || sizeIndex < 0)
      {
        const QByteArray displayIndent = lineIndentBefore(body, displayClose);
        const QByteArray fontIndent = displayIndent + QByteArrayLiteral("  ");
        QByteArray chunk;
        int insertPos = 0;
        if (displayMembers.isEmpty())
        {
          insertPos = displayMember.valueStart + 1;
          chunk += newline;
        }
        else
        {
          insertPos = displayMembers.last().valueEnd;
          chunk += ',';
          chunk += newline;
        }

        bool wroteKey = false;
        if (familyIndex < 0)
        {
          chunk += fontIndent;
          chunk += QByteArrayLiteral("\"font_family\": ");
          chunk += jsonQuotedString(setting.family);
          wroteKey = true;
        }
        if (sizeIndex < 0)
        {
          if (wroteKey)
          {
            chunk += ',';
            chunk += newline;
          }
          chunk += fontIndent;
          chunk += QByteArrayLiteral("\"font_size\": ");
          chunk += QByteArray::number(setting.size);
        }
        if (displayMembers.isEmpty())
        {
          chunk += newline;
          chunk += displayIndent;
        }

        TextEdit edit;
        edit.start = insertPos;
        edit.end = insertPos;
        edit.replacement = chunk;
        edits.append(edit);
      }
    }

    edited = applyTextEdits(body, edits);
    if (!validateDisplayFontOutput(edited, setting, error))
    {
      if (error != nullptr && !error->isEmpty())
      {
        *error = QStringLiteral("%1：%2").arg(targetPath, *error);
      }
      else
      {
        return fail(QStringLiteral("%1：写回后校验失败").arg(targetPath));
      }
      return false;
    }
  }

  if (hasBom)
  {
    edited.prepend(bom);
  }

  const QFileInfo parentInfo(targetPath);
  if (!QDir().mkpath(parentInfo.absolutePath()))
  {
    return fail(
        QStringLiteral("无法创建配置目录：%1").arg(parentInfo.absolutePath()));
  }

  // QSaveFile：写临时文件 + 失败回滚，不会留下半截配置文件。
  QSaveFile file(targetPath);
  if (!file.open(QIODevice::WriteOnly))
  {
    return fail(QStringLiteral("无法写入 %1：%2").arg(targetPath, file.errorString()));
  }
  if (file.write(edited) != edited.size())
  {
    file.cancelWriting();
    return fail(QStringLiteral("写入不完整：%1").arg(targetPath));
  }
  if (!file.commit())
  {
    return fail(
        QStringLiteral("提交配置失败：%1（%2）").arg(targetPath, file.errorString()));
  }
  return true;
}

/**
 * @brief 把设置窗口「界面配色」写回统一配置的 display.theme_*。
 *
 * 修改 colors 里给出的 theme_* 键，并将覆盖这些配色的旧 display.style=1 切回 0。
 * 已有键只替换值，缺键按原缩进插入；
 * 注释、键顺序和其他 display 键保持原样。文件为空时会新建一个只含 version 和
 * display 段的统一配置骨架（与字体写入一致）；文件内容非法时不写入。
 */
inline bool writeDisplayThemeColors(const QString& path,
                                    const QMap<QString, QString>& rawColors,
                                    QString* error = nullptr)
{
  using namespace config_edit_detail;

  if (error != nullptr)
  {
    error->clear();
  }
  const auto fail = [error](const QString& message) {
    if (error != nullptr)
    {
      *error = message;
    }
    return false;
  };

  const QString targetPath = path.trimmed();
  if (targetPath.isEmpty())
  {
    return fail(QStringLiteral("配置文件路径为空"));
  }
  if (rawColors.isEmpty())
  {
    return true;
  }

  const QStringList allowedKeys{
      QStringLiteral("theme_top_bar_bg"),
      QStringLiteral("theme_top_bar_fg"),
      QStringLiteral("theme_tool_menu_bar_bg"),
      QStringLiteral("theme_tool_action_bar_fg"),
      QStringLiteral("theme_station_route_bg"),
      QStringLiteral("theme_station_route_fg"),
      QStringLiteral("theme_tool_sidebar_bg"),
      QStringLiteral("theme_tool_sidebar_fg"),
      QStringLiteral("theme_status_bar_bg"),
      QStringLiteral("theme_status_bar_fg"),
      QStringLiteral("theme_accent"),
  };
  QMap<QString, QString> colors;
  for (auto it = rawColors.constBegin(); it != rawColors.constEnd(); ++it)
  {
    const QString key = it.key().trimmed();
    const QString value = it.value().trimmed();
    if (!allowedKeys.contains(key))
    {
      return fail(QStringLiteral("未知的界面配色键：%1").arg(key));
    }
    if (value.isEmpty())
    {
      return fail(QStringLiteral("界面配色 %1 不能为空").arg(key));
    }
    colors.insert(key, value);
  }

  const QFileInfo targetInfo(targetPath);
  if (targetInfo.exists() && !targetInfo.isFile())
  {
    return fail(QStringLiteral("配置路径不是普通文件：%1").arg(targetPath));
  }

  QByteArray original;
  if (targetInfo.exists())
  {
    QFile file(targetPath);
    if (!file.open(QIODevice::ReadOnly))
    {
      return fail(QStringLiteral("无法读取 %1：%2").arg(targetPath, file.errorString()));
    }
    original = file.readAll();
    if (file.error() != QFile::NoError)
    {
      return fail(QStringLiteral("读取 %1 失败：%2").arg(targetPath, file.errorString()));
    }
  }

  const QByteArray bom("\xEF\xBB\xBF");
  const bool hasBom = original.startsWith(bom);
  const QByteArray body = hasBom ? original.mid(3) : original;

  QByteArray edited;
  if (body.trimmed().isEmpty())
  {
    QByteArray chunk = QByteArrayLiteral(
        "{\n"
        "  \"version\": 1,\n"
        "  \"display\": {\n");
    int index = 0;
    for (auto it = colors.constBegin(); it != colors.constEnd(); ++it, ++index)
    {
      chunk += QByteArrayLiteral("    ");
      chunk += jsonQuotedString(it.key());
      chunk += QByteArrayLiteral(": ");
      chunk += jsonQuotedString(it.value());
      if (index + 1 < colors.size())
      {
        chunk += ',';
      }
      chunk += '\n';
    }
    chunk += QByteArrayLiteral(
        "  }\n"
        "}\n");
    edited = chunk;
  }
  else
  {
    QJsonParseError parseError{};
    const QJsonDocument document =
        QJsonDocument::fromJson(stripJsonComments(body), &parseError);
    if (parseError.error != QJsonParseError::NoError)
    {
      return fail(QStringLiteral("%1 解析失败：%2")
                      .arg(targetPath, parseError.errorString()));
    }
    if (!document.isObject())
    {
      return fail(QStringLiteral("%1 顶层必须是 JSON object").arg(targetPath));
    }
    if (!isUnifiedConfigRoot(document.object()))
    {
      return fail(QStringLiteral(
                      "%1 不是统一配置格式（缺少 protocol/display/teleop/topics 段），"
                      "未写入")
                      .arg(targetPath));
    }

    const int rootOpen = skipJsonTrivia(body, 0);
    if (rootOpen < 0 || rootOpen >= body.size() || body.at(rootOpen) != '{')
    {
      return fail(QStringLiteral("%1：找不到顶层对象起始位置").arg(targetPath));
    }
    QVector<JsonMemberSpan> rootMembers;
    int rootClose = -1;
    QString scanError;
    if (!scanJsonObjectMembers(body, rootOpen, &rootMembers, &rootClose, &scanError))
    {
      return fail(QStringLiteral("%1：配置结构解析失败（%2）").arg(targetPath, scanError));
    }

    const QByteArray newline = newlineOf(body);
    QVector<TextEdit> edits;
    const int displayIndex = lastJsonMemberIndex(body, rootMembers, "display");

    if (displayIndex < 0)
    {
      const QByteArray rootIndent = lineIndentBefore(body, rootClose);
      const QByteArray displayIndent = rootIndent + QByteArrayLiteral("  ");
      const QByteArray itemIndent = displayIndent + QByteArrayLiteral("  ");
      QByteArray chunk;
      int insertPos = 0;
      if (rootMembers.isEmpty())
      {
        insertPos = rootOpen + 1;
        chunk += newline;
      }
      else
      {
        insertPos = rootMembers.last().valueEnd;
        chunk += ',';
        chunk += newline;
      }
      chunk += displayIndent + QByteArrayLiteral("\"display\": {") + newline;
      int index = 0;
      for (auto it = colors.constBegin(); it != colors.constEnd(); ++it, ++index)
      {
        chunk += itemIndent;
        chunk += jsonQuotedString(it.key());
        chunk += QByteArrayLiteral(": ");
        chunk += jsonQuotedString(it.value());
        if (index + 1 < colors.size())
        {
          chunk += ',';
        }
        chunk += newline;
      }
      chunk += displayIndent + '}';

      TextEdit edit;
      edit.start = insertPos;
      edit.end = insertPos;
      edit.replacement = chunk;
      edits.append(edit);
    }
    else
    {
      const JsonMemberSpan& displayMember = rootMembers.at(displayIndex);
      if (displayMember.valueStart < 0 || displayMember.valueStart >= body.size() ||
          body.at(displayMember.valueStart) != '{')
      {
        return fail(QStringLiteral("%1：display 不是对象，无法写入界面配色")
                        .arg(targetPath));
      }

      QVector<JsonMemberSpan> displayMembers;
      int displayClose = -1;
      if (!scanJsonObjectMembers(body, displayMember.valueStart, &displayMembers,
                                 &displayClose, &scanError))
      {
        return fail(
            QStringLiteral("%1：display 结构解析失败（%2）").arg(targetPath, scanError));
      }

      const QJsonObject currentDisplay =
          document.object().value(configSectionDisplay()).toObject();
      const int styleIndex = lastJsonMemberIndex(body, displayMembers, "style");
      if (styleIndex >= 0 &&
          currentDisplay.value(QStringLiteral("style")).toVariant().toString().toInt() == 1)
      {
        const JsonMemberSpan& style = displayMembers.at(styleIndex);
        edits.append(TextEdit{style.valueStart, style.valueEnd, QByteArrayLiteral("0")});
      }

      QMap<QString, QString> missing;
      for (auto it = colors.constBegin(); it != colors.constEnd(); ++it)
      {
        const QByteArray keyBytes = it.key().toLatin1();
        const int memberIndex =
            lastJsonMemberIndex(body, displayMembers, keyBytes.constData());
        if (memberIndex >= 0)
        {
          const JsonMemberSpan& member = displayMembers.at(memberIndex);
          TextEdit edit;
          edit.start = member.valueStart;
          edit.end = member.valueEnd;
          edit.replacement = jsonQuotedString(it.value());
          edits.append(edit);
        }
        else
        {
          missing.insert(it.key(), it.value());
        }
      }

      if (!missing.isEmpty())
      {
        const QByteArray displayIndent = lineIndentBefore(body, displayClose);
        const QByteArray itemIndent = displayIndent + QByteArrayLiteral("  ");
        QByteArray chunk;
        int insertPos = 0;
        if (displayMembers.isEmpty())
        {
          insertPos = displayMember.valueStart + 1;
          chunk += newline;
        }
        else
        {
          insertPos = displayMembers.last().valueEnd;
          chunk += ',';
          chunk += newline;
        }
        int index = 0;
        for (auto it = missing.constBegin(); it != missing.constEnd(); ++it, ++index)
        {
          chunk += itemIndent;
          chunk += jsonQuotedString(it.key());
          chunk += QByteArrayLiteral(": ");
          chunk += jsonQuotedString(it.value());
          if (index + 1 < missing.size())
          {
            chunk += ',';
            chunk += newline;
          }
        }
        if (displayMembers.isEmpty())
        {
          chunk += newline;
          chunk += displayIndent;
        }

        TextEdit edit;
        edit.start = insertPos;
        edit.end = insertPos;
        edit.replacement = chunk;
        edits.append(edit);
      }
    }

    edited = applyTextEdits(body, edits);

    QJsonParseError outputError{};
    const QJsonDocument output =
        QJsonDocument::fromJson(stripJsonComments(edited), &outputError);
    if (outputError.error != QJsonParseError::NoError || !output.isObject())
    {
      return fail(outputError.error != QJsonParseError::NoError
                      ? QStringLiteral("修改后的配置解析失败：%1").arg(outputError.errorString())
                      : QStringLiteral("修改后的配置顶层不是 JSON object"));
    }
    const QJsonObject display =
        output.object().value(configSectionDisplay()).toObject();
    for (auto it = colors.constBegin(); it != colors.constEnd(); ++it)
    {
      const QJsonValue value = display.value(it.key());
      if (!value.isString() || value.toString() != it.value())
      {
        return fail(QStringLiteral("写回校验失败：display.%1 与期望值不一致").arg(it.key()));
      }
    }
  }

  if (hasBom)
  {
    edited.prepend(bom);
  }

  const QFileInfo parentInfo(targetPath);
  if (!QDir().mkpath(parentInfo.absolutePath()))
  {
    return fail(QStringLiteral("无法创建配置目录：%1").arg(parentInfo.absolutePath()));
  }

  QSaveFile file(targetPath);
  if (!file.open(QIODevice::WriteOnly))
  {
    return fail(QStringLiteral("无法写入 %1：%2").arg(targetPath, file.errorString()));
  }
  if (file.write(edited) != edited.size())
  {
    file.cancelWriting();
    return fail(QStringLiteral("写入不完整：%1").arg(targetPath));
  }
  if (!file.commit())
  {
    return fail(QStringLiteral("提交配置失败：%1（%2）").arg(targetPath, file.errorString()));
  }
  return true;
}

}  // namespace protocol
}  // namespace ant_ui

#endif  // ANT_UI_PROTOCOL_CONFIG_EDIT_H

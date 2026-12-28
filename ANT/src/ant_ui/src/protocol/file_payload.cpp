#include "ant_ui/protocol/file_payload.h"

#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

namespace ant_ui
{
namespace protocol
{

FileLoadResult readPayloadFile(const QString& path, qint64 maxBytes)
{
  FileLoadResult result;

  const QString trimmed = path.trimmed();
  if (trimmed.isEmpty())
  {
    result.error = QStringLiteral("文件路径为空");
    return result;
  }

  const QFileInfo info(trimmed);
  if (!info.exists())
  {
    result.error = QStringLiteral("文件不存在：%1").arg(trimmed);
    return result;
  }
  if (info.isDir())
  {
    result.error = QStringLiteral("路径是目录，不是文件：%1").arg(trimmed);
    return result;
  }

  QFile file(trimmed);
  if (!file.open(QIODevice::ReadOnly))
  {
    result.error = QStringLiteral("无法读取 %1：%2").arg(trimmed, file.errorString());
    return result;
  }

  result.size = file.size();
  const qint64 budget = maxBytes > 0 ? maxBytes : info.size();
  result.data = file.read(budget);
  result.truncated = result.data.size() < result.size;
  result.ok = true;
  return result;
}

FileLoadResult decodeInlinePayload(const QString& name, const QString& base64, qint64 maxBytes)
{
  FileLoadResult result;

  const QString trimmed = base64.trimmed();
  if (trimmed.isEmpty())
  {
    result.error = QStringLiteral("内联 data 为空");
    return result;
  }

  // Qt 的 fromBase64 遇到非法字符会静默跳过，这里先做一次宽松校验，
  // 避免把损坏的内容当成正常数据展示。
  static const QRegularExpression kBase64Pattern(QStringLiteral("^[A-Za-z0-9+/=]*$"));
  if (!kBase64Pattern.match(trimmed).hasMatch())
  {
    result.error = QStringLiteral("内联 data 不是合法的 base64");
    return result;
  }

  const QByteArray decoded = QByteArray::fromBase64(trimmed.toLatin1());
  if (decoded.isEmpty())
  {
    result.error = QStringLiteral("内联 data 解码后为空");
    return result;
  }

  result.size = decoded.size();
  const qint64 budget = maxBytes > 0 ? maxBytes : decoded.size();
  result.data = decoded.left(static_cast<int>(qMin<qint64>(budget, decoded.size())));
  result.truncated = result.data.size() < decoded.size();
  result.ok = true;
  Q_UNUSED(name);
  return result;
}

QString describeFilePayload(const QString& path, const FileLoadResult& result)
{
  if (!result.ok)
  {
    return QStringLiteral("[FILE] %1\n读取失败：%2").arg(path, result.error);
  }

  QString body;
  if (result.data.isEmpty())
  {
    body = QStringLiteral("(空文件)");
  }
  else
  {
    // 文本类文件直接展示；含不可打印字节时给出 HEX 片段。
    const bool looksText = !result.data.contains('\0');
    if (looksText)
    {
      body = QString::fromUtf8(result.data);
    }
    else
    {
      QString hex;
      const int limit = qMin(result.data.size(), 256);
      for (int i = 0; i < limit; ++i)
      {
        hex += QStringLiteral("%1 ").arg(static_cast<unsigned char>(result.data.at(i)), 2, 16,
                                         QLatin1Char('0')).toUpper();
        if ((i + 1) % 16 == 0)
        {
          hex += QLatin1Char('\n');
        }
      }
      body = hex.trimmed();
    }
  }

  QString header = QStringLiteral("[FILE] %1\n大小 %2 字节").arg(path).arg(result.size);
  if (result.truncated)
  {
    header += QStringLiteral("，已截断为 %1 字节").arg(result.data.size());
  }
  return header + QStringLiteral("\n\n") + body;
}

}  // namespace protocol
}  // namespace ant_ui

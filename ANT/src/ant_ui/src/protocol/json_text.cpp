#include "ant_ui/protocol/json_text.h"

namespace ant_ui
{
namespace protocol
{
namespace
{

/** 行注释吃掉的是换行之前的部分：换行本身要留下，避免上下两行粘成一个 token。 */
constexpr char kLineFeed = '\n';

}  // namespace

QByteArray stripJsonComments(const QByteArray& input)
{
  QByteArray output;
  output.reserve(input.size());
  bool inString = false;
  bool escaped = false;
  for (int i = 0; i < input.size(); ++i)
  {
    const char c = input.at(i);
    if (inString)
    {
      output.append(c);
      if (escaped)
      {
        escaped = false;
      }
      else if (c == '\\')
      {
        escaped = true;
      }
      else if (c == '"')
      {
        inString = false;
      }
      continue;
    }
    if (c == '"')
    {
      inString = true;
      output.append(c);
      continue;
    }
    const char next = i + 1 < input.size() ? input.at(i + 1) : '\0';
    if (c == '/' && next == '/')
    {
      i += 2;
      while (i < input.size() && input.at(i) != kLineFeed)
      {
        ++i;
      }
      if (i < input.size())
      {
        output.append(kLineFeed);
      }
      continue;
    }
    if (c == '/' && next == '*')
    {
      i += 2;
      while (i + 1 < input.size() &&
             !(input.at(i) == '*' && input.at(i + 1) == '/'))
      {
        ++i;
      }
      if (i + 1 < input.size())
      {
        ++i;
      }
      output.append(' ');
      continue;
    }
    output.append(c);
  }
  return output;
}

}  // namespace protocol
}  // namespace ant_ui

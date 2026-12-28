#include "ant_ui/tool/ndt_init_pose.h"

#include <QDir>

#include <yaml-cpp/yaml.h>

#include <cmath>
#include <exception>

#include "forklift_nav_deploy/ui/yaml_source_editor.h"

namespace ant_ui
{
namespace tool
{
namespace
{

void setError(QString* error, const QString& message)
{
  if (error != nullptr)
  {
    *error = message;
  }
}

/** @brief yaml-cpp 不把 UTF-8 BOM 当空白，解析前去掉；原文仍留给 editYamlSource。 */
QByteArray withoutBom(const QByteArray& data)
{
  if (data.startsWith(QByteArray::fromHex("efbbbf")))
  {
    return data.mid(3);
  }
  return data;
}

bool readNumber(const YAML::Node& map, const char* key, const QString& group, double* value,
                QString* error)
{
  const YAML::Node node = map[key];
  if (!node)
  {
    setError(error, QStringLiteral("缺少 %1.%2").arg(group, QString::fromLatin1(key)));
    return false;
  }
  if (!node.IsScalar())
  {
    setError(error, QStringLiteral("%1.%2 必须是数值").arg(group, QString::fromLatin1(key)));
    return false;
  }
  double parsed = 0.0;
  try
  {
    parsed = node.as<double>();
  }
  catch (const std::exception&)
  {
    setError(error, QStringLiteral("%1.%2 不是合法数值").arg(group, QString::fromLatin1(key)));
    return false;
  }
  if (!std::isfinite(parsed))
  {
    setError(error, QStringLiteral("%1.%2 不是有限数值").arg(group, QString::fromLatin1(key)));
    return false;
  }
  *value = parsed;
  return true;
}

/** @brief 生成规范的嵌套结构（文件不存在或为空时使用）。 */
bool emitCanonical(const NdtInitPose& pose, QByteArray* result, QString* error)
{
  try
  {
    YAML::Node root(YAML::NodeType::Map);
    root["position"] = YAML::Node(YAML::NodeType::Map);
    root["position"]["x"] = pose.x;
    root["position"]["y"] = pose.y;
    root["position"]["z"] = pose.z;
    root["orientation"] = YAML::Node(YAML::NodeType::Map);
    root["orientation"]["x"] = pose.qx;
    root["orientation"]["y"] = pose.qy;
    root["orientation"]["z"] = pose.qz;
    root["orientation"]["w"] = pose.qw;

    YAML::Emitter emitter;
    emitter.SetIndent(2);
    emitter << root;
    if (!emitter.good())
    {
      setError(error, QStringLiteral("生成 YAML 失败：%1")
                          .arg(QString::fromStdString(emitter.GetLastError())));
      return false;
    }
    QByteArray output(emitter.c_str());
    if (!output.endsWith('\n'))
    {
      output.append('\n');
    }
    *result = output;
    return true;
  }
  catch (const std::exception& exception)
  {
    setError(error, QStringLiteral("生成 YAML 失败：%1")
                        .arg(QString::fromStdString(exception.what())));
    return false;
  }
}

}  // namespace

bool validateNdtInitPose(const NdtInitPose& pose, QString* error)
{
  const double values[] = {pose.x, pose.y, pose.z, pose.qx, pose.qy, pose.qz, pose.qw};
  for (double value : values)
  {
    if (!std::isfinite(value))
    {
      setError(error, QStringLiteral("位置/四元数包含非有限数值"));
      return false;
    }
  }
  const double normSquared = pose.qx * pose.qx + pose.qy * pose.qy + pose.qz * pose.qz +
                             pose.qw * pose.qw;
  if (!(normSquared > 1e-12))
  {
    setError(error, QStringLiteral("四元数不能为零（qx=qy=qz=qw=0）"));
    return false;
  }
  if (error != nullptr)
  {
    error->clear();
  }
  return true;
}

bool parseNdtInitPoseYaml(const QByteArray& yaml, NdtInitPose* pose, QString* error)
{
  if (pose == nullptr)
  {
    setError(error, QStringLiteral("输出参数为空"));
    return false;
  }
  if (error != nullptr)
  {
    error->clear();
  }
  if (yaml.trimmed().isEmpty())
  {
    setError(error, QStringLiteral("文件为空"));
    return false;
  }

  YAML::Node root;
  try
  {
    root = YAML::Load(withoutBom(yaml).toStdString());
  }
  catch (const std::exception& exception)
  {
    setError(error, QStringLiteral("YAML 解析失败：%1")
                        .arg(QString::fromStdString(exception.what())));
    return false;
  }
  if (!root || root.IsNull())
  {
    setError(error, QStringLiteral("文件为空"));
    return false;
  }
  if (!root.IsMap())
  {
    setError(error, QStringLiteral("ndt_init_pose.yaml 根节点必须是映射"));
    return false;
  }

  const YAML::Node position = root["position"];
  const YAML::Node orientation = root["orientation"];
  if (!position || !position.IsMap())
  {
    setError(error, QStringLiteral("缺少 position 映射"));
    return false;
  }
  if (!orientation || !orientation.IsMap())
  {
    setError(error, QStringLiteral("缺少 orientation 映射"));
    return false;
  }

  NdtInitPose parsed;
  if (!readNumber(position, "x", QStringLiteral("position"), &parsed.x, error) ||
      !readNumber(position, "y", QStringLiteral("position"), &parsed.y, error) ||
      !readNumber(position, "z", QStringLiteral("position"), &parsed.z, error) ||
      !readNumber(orientation, "x", QStringLiteral("orientation"), &parsed.qx, error) ||
      !readNumber(orientation, "y", QStringLiteral("orientation"), &parsed.qy, error) ||
      !readNumber(orientation, "z", QStringLiteral("orientation"), &parsed.qz, error) ||
      !readNumber(orientation, "w", QStringLiteral("orientation"), &parsed.qw, error))
  {
    return false;
  }

  if (!validateNdtInitPose(parsed, error))
  {
    return false;
  }
  *pose = parsed;
  return true;
}

bool buildNdtInitPoseYaml(const QByteArray& original, const NdtInitPose& pose,
                          QByteArray* result, QString* error)
{
  if (result == nullptr)
  {
    setError(error, QStringLiteral("输出参数为空"));
    return false;
  }
  result->clear();
  if (error != nullptr)
  {
    error->clear();
  }
  if (!validateNdtInitPose(pose, error))
  {
    return false;
  }

  // 文件不存在/为空：生成规范结构。
  if (original.trimmed().isEmpty())
  {
    return emitCanonical(pose, result, error);
  }

  YAML::Node root;
  try
  {
    root = YAML::Load(withoutBom(original).toStdString());
  }
  catch (const std::exception& exception)
  {
    setError(error, QStringLiteral("YAML 解析失败：%1")
                        .arg(QString::fromStdString(exception.what())));
    return false;
  }
  if (!root || root.IsNull())
  {
    return emitCanonical(pose, result, error);
  }
  if (!root.IsMap())
  {
    setError(error, QStringLiteral("ndt_init_pose.yaml 根节点必须是映射"));
    return false;
  }

  try
  {
    YAML::Node position = root["position"];
    if (!position)
    {
      root["position"] = YAML::Node(YAML::NodeType::Map);
      position = root["position"];
    }
    if (!position.IsMap())
    {
      setError(error, QStringLiteral("position 必须是映射"));
      return false;
    }

    YAML::Node orientation = root["orientation"];
    if (!orientation)
    {
      root["orientation"] = YAML::Node(YAML::NodeType::Map);
      orientation = root["orientation"];
    }
    if (!orientation.IsMap())
    {
      setError(error, QStringLiteral("orientation 必须是映射"));
      return false;
    }

    position["x"] = pose.x;
    position["y"] = pose.y;
    position["z"] = pose.z;
    orientation["x"] = pose.qx;
    orientation["y"] = pose.qy;
    orientation["z"] = pose.qz;
    orientation["w"] = pose.qw;

    // 工具已有实现：按原文字替换标量，保留注释、缩进与行尾风格。
    // 结构无法保留时它返回 false，这里不静默退化成整篇重写。
    if (!forklift_nav::editYamlSource(original, root, result, error))
    {
      result->clear();
      return false;
    }
  }
  catch (const std::exception& exception)
  {
    setError(error, QStringLiteral("生成 YAML 失败：%1")
                        .arg(QString::fromStdString(exception.what())));
    return false;
  }

  if (result->isEmpty())
  {
    setError(error, QStringLiteral("生成 YAML 失败：结果为空"));
    return false;
  }
  return true;
}

NdtInitPoseLocation resolveNdtInitPoseLocation(const QString& fsRoot, bool remote,
                                               const QString& homePath)
{
  // 车体与笔记本上的相对位置一致：~/work/workspace/param/ndt_init_pose.yaml。
  // 「初始化位置」弹窗原来把这段规则写在页面里，启动初始化复用同一份，
  // 两个入口不会再显示/读写到不同文件。
  const QString relative = QStringLiteral("workspace/param/ndt_init_pose.yaml");

  NdtInitPoseLocation location;
  location.remote = remote;
  if (!remote)
  {
    const QString home = homePath.trimmed().isEmpty() ? QDir::homePath() : homePath.trimmed();
    const QString absolute = QDir(home).filePath(QStringLiteral("work/") + relative);
    location.requestPath = absolute;
    location.displayPath = QDir::toNativeSeparators(absolute);
    return location;
  }

  // 网关上报的 fs_root 是 POSIX 风格；容错掉尾部斜杠与 Windows 分隔符。
  QString root = QDir::fromNativeSeparators(fsRoot.trimmed());
  while (root.size() > 1 && root.endsWith(QLatin1Char('/')))
  {
    root.chop(1);
  }
  if (root.isEmpty())
  {
    // 旧网关没有 fs_root：按相对路径请求，只要车体 fs_root 覆盖 ~/work
    // 就落到同一个文件（界面对应显示 ~/work/...）。
    location.requestPath = relative;
    location.displayPath = QStringLiteral("~/work/") + relative;
    return location;
  }
  location.requestPath =
      root == QLatin1String("/") ? root + relative : root + QLatin1Char('/') + relative;
  location.displayPath = location.requestPath;
  return location;
}

}  // namespace tool
}  // namespace ant_ui

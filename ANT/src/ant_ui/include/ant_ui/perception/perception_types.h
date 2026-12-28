/**
 * @file perception_types.h
 * @brief ANT 感知控制台的纯 Qt 数据模型与 JSON 编解码。
 *
 * 这里不包含 ROS、RViz 或 PCL 类型。车端网关负责把 ROS 快照规范化成本
 * 模型；Windows 客户端只保存可编辑草稿、显示状态和本地训练套件。
 */
#ifndef ANT_UI_PERCEPTION_PERCEPTION_TYPES_H
#define ANT_UI_PERCEPTION_PERCEPTION_TYPES_H

#include <QDateTime>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QStringList>
#include <QVector>

#include <cstdint>

namespace ant_ui
{
namespace perception
{

/** 规范化配置格式版本；与源控制台的 Profile v2 对应，不表示网络协议版本。 */
constexpr int kPerceptionModelSchema = 2;
/** 感知控制协议版本（hello 协商）。 */
constexpr int kPerceptionProtocol = 1;

enum class ConsoleMode
{
  FollowRuntime,
  Edit,
  Training,
};

enum class LinkState
{
  Disconnected,
  Unsupported,
  Handshaking,
  Ready,
  Stale,
};

enum class IndicatorLevel
{
  Unknown,
  Normal,
  Warning,
  Stop,
  Disabled,
};

struct Point3f
{
  float x{0.0f};
  float y{0.0f};
  float z{0.0f};
};

/** 毫米级显示与校验统一使用米；提交前必须为有限数。 */
struct BoxSpec
{
  QString id;
  bool enabled{true};
  double centerX{0.0};
  double centerY{0.0};
  double centerZ{0.0};
  double length{1.0};
  double width{1.0};
  double height{1.0};
  double recommendedSpeedKmh{1.0};
};

struct RegionGroupSpec
{
  QString id;
  bool enabled{true};
  QString cloudSource{QStringLiteral("fused")};
  QVector<BoxSpec> decelBoxes;
  QVector<BoxSpec> stopBoxes;
};

struct DirectionSpec
{
  QString id;
  QString label;
  bool enabled{true};
  QVector<RegionGroupSpec> groups;
};

struct SensorSpec
{
  QString id;
  QString label;
  bool enabled{true};
  bool fusionEnabled{true};
  QString inputTopic;
  QString outputTopic;
};

struct RouteZoneSpec
{
  bool enabled{true};
  QString cloudSource{QStringLiteral("fused")};
  QVector<BoxSpec> boxes;
};

struct RouteSpec
{
  bool enabled{true};
  double startOffset{0.0};
  RouteZoneSpec stopZone;
  RouteZoneSpec decelZone;
};

struct SuiteInfo
{
  QString id;
  QString name;
  /** @brief profiles/ 下的原始条目名（套件目录名）；只用于文件套件列表显示，不属于运行协议。 */
  QString sourceName;
  QString description;
  quint32 version{1};
  QString revision;
  QString suiteKind{QStringLiteral("base")};
  bool isTemplate{false};
};

/**
 * @brief 可编辑的规范配置。
 *
 * revision 是会话基线（不透明字符串），不参与本地递增；服务端返回的新
 * revision 必须通过三节点确认后才能替换它。
 */
struct PerceptionConfig
{
  int schemaVersion{kPerceptionModelSchema};
  SuiteInfo suite;
  QString configRevision;
  QVector<SensorSpec> sensors;
  QVector<DirectionSpec> directions;
  RouteSpec route;
};

struct DisplaySettings
{
  double updateHz{4.0};
  int maxPoints{5000};
  double voxelLeafSizeM{0.15};
  double cropRangeM{5.0};
};

struct IndicatorState
{
  QString id;
  QString label;
  IndicatorLevel level{IndicatorLevel::Unknown};
  QString tooltip;
};

struct VehicleGate
{
  bool received{false};
  bool idle{false};
  QString text;
  qint64 receivedMonotonicMs{-1};
  int validForMs{2000};
};

struct SuiteCatalog
{
  QVector<SuiteInfo> suites;
  QVector<SuiteInfo> templates;
};

QString consoleModeKey(ConsoleMode mode);
QString linkStateText(LinkState state);
QString indicatorLevelText(IndicatorLevel level);
qint64 monotonicNowMs();
/** @brief 只按本机单调时钟判断新鲜度；不拿车体时间戳比较。 */
bool vehicleGateFresh(const VehicleGate& gate, qint64 nowMs = -1);

bool boxFromJson(const QJsonValue& value, BoxSpec* box, QString* error);
QJsonObject boxToJson(const BoxSpec& box);
bool regionGroupFromJson(const QJsonValue& value, RegionGroupSpec* group, QString* error);
QJsonObject regionGroupToJson(const RegionGroupSpec& group);
bool directionFromJson(const QJsonValue& value, DirectionSpec* direction, QString* error);
QJsonObject directionToJson(const DirectionSpec& direction);
bool sensorFromJson(const QJsonValue& value, SensorSpec* sensor, QString* error);
QJsonObject sensorToJson(const SensorSpec& sensor);
bool configFromJson(const QJsonValue& value, PerceptionConfig* config, QString* error);
QJsonObject configToJson(const PerceptionConfig& config);
bool suiteInfoFromJson(const QJsonValue& value, SuiteInfo* info, QString* error);
QJsonObject suiteInfoToJson(const SuiteInfo& info);
bool displaySettingsFromJson(const QJsonValue& value, DisplaySettings* settings,
                             QString* error);
QJsonObject displaySettingsToJson(const DisplaySettings& settings);

/** @brief 空白的本地训练套件；不冒充服务端配置。 */
PerceptionConfig makeBlankSuite();
/** @brief 仅用于离线训练/UI 自测的完整示例，不属于运行配置。 */
PerceptionConfig makeTrainingExample();

/** @brief 阻断提交的问题；空字符串表示可提交。 */
QString validateConfig(const PerceptionConfig& config);
/** @brief 不阻断提交但必须向用户说明的布局/覆盖问题。 */
QStringList configWarnings(const PerceptionConfig& config);
/** @brief 为编辑页生成不丢字段的草稿副本。 */
PerceptionConfig cloneConfig(const PerceptionConfig& config);

}  // namespace perception
}  // namespace ant_ui

#endif  // ANT_UI_PERCEPTION_PERCEPTION_TYPES_H

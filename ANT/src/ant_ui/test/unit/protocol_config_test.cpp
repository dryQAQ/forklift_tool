/**
 * @file protocol_config_test.cpp
 * @brief 统一配置 ant_ui.json 的 protocol 段：服务端监听端点（server）、心跳总开关
 *        （heartbeat_enabled）、注释容忍、旧平铺格式拒绝与随包示例文件的解析。
 *
 * 开关值写错时不能悄悄"看起来关了其实还开着"，也不能阻断启动：
 * 默认值、显式关、字符串/数字写法、非法值都固定在这里。
 * 监听地址/端口同理：非法值只告警并保留默认，不阻断启动。
 */
#include <gtest/gtest.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#include "ant_ui/protocol/json_text.h"
#include "ant_ui/protocol/protocol_config.h"

using ant_ui::protocol::ProtocolConfig;
using ant_ui::protocol::stripJsonComments;

namespace
{

/** @brief 写任意文件名的配置（统一配置 ant_ui.json 用），返回路径（失败返回空）。 */
QString writeNamedConfig(const QTemporaryDir& dir, const QString& name, const QByteArray& json)
{
  const QString path = QDir(dir.path()).filePath(name);
  QFile file(path);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
  {
    return QString();
  }
  file.write(json);
  file.close();
  return path;
}

/**
 * @brief 把一段平铺的协议 JSON 包进统一配置的 protocol 段，写进临时目录。
 *
 * 统一配置只认模块结构；测试里仍然只关心字段值，所以在这里统一加外壳。
 */
QString writeConfig(const QTemporaryDir& dir, const QByteArray& json)
{
  const QByteArray unified = QByteArray("{\"version\": 1, \"protocol\": ") + json + "}";
  return writeNamedConfig(dir, QStringLiteral("ant_ui.json"), unified);
}

/**
 * @brief 用 --protocol-config 显式指定文件加载。
 *
 * 显式路径分支不访问 applicationDirPath，所以单测不需要 QCoreApplication。
 */
bool loadConfigFile(const QString& path)
{
  if (path.isEmpty())
  {
    return false;
  }
  const QStringList arguments{QStringLiteral("ant_ui_protocol_config_test"),
                              QStringLiteral("--protocol-config"), path};
  return ProtocolConfig::load(arguments);
}

/** @brief 用给定命令行参数加载（--config / 缺文件等用例）。 */
bool loadWithArguments(const QStringList& arguments, QString* error = nullptr)
{
  return ProtocolConfig::load(arguments, error);
}

}  // namespace

TEST(ProtocolConfig, HeartbeatOnByDefault)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());

  // 文件存在但没有该字段：保持内置默认值 true。
  const QString path = writeConfig(dir, "{\"version\":1}");
  ASSERT_FALSE(path.isEmpty());
  ASSERT_TRUE(loadConfigFile(path));

  EXPECT_TRUE(ProtocolConfig::instance().heartbeatEnabled());
}

TEST(ProtocolConfig, HeartbeatCanBeTurnedOff)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());

  const QString path = writeConfig(dir, "{\"heartbeat_enabled\":false}");
  ASSERT_FALSE(path.isEmpty());
  ASSERT_TRUE(loadConfigFile(path));

  EXPECT_FALSE(ProtocolConfig::instance().heartbeatEnabled());
}

TEST(ProtocolConfig, HeartbeatAcceptsStringAndNumberSwitches)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());

  // 现场手写配置常见的引号写法。
  QString path = writeConfig(dir, "{\"heartbeat_enabled\":\"false\"}");
  ASSERT_TRUE(loadConfigFile(path));
  EXPECT_FALSE(ProtocolConfig::instance().heartbeatEnabled());

  path = writeConfig(dir, "{\"heartbeat_enabled\":\"true\"}");
  ASSERT_TRUE(loadConfigFile(path));
  EXPECT_TRUE(ProtocolConfig::instance().heartbeatEnabled());

  path = writeConfig(dir, "{\"heartbeat_enabled\":0}");
  ASSERT_TRUE(loadConfigFile(path));
  EXPECT_FALSE(ProtocolConfig::instance().heartbeatEnabled());
}

TEST(ProtocolConfig, InvalidHeartbeatValueKeepsDefault)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());

  const QString path = writeConfig(dir, "{\"heartbeat_enabled\":\"maybe\"}");
  ASSERT_FALSE(path.isEmpty());
  ASSERT_TRUE(loadConfigFile(path));

  // 非法值只告警，不改变默认（开启），也不影响其它字段。
  EXPECT_TRUE(ProtocolConfig::instance().heartbeatEnabled());
}

TEST(ProtocolConfig, HeartbeatSwitchDoesNotDisturbOtherFields)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());

  const QString path =
      writeConfig(dir, "{\"mode\":\"v2\",\"heartbeat_enabled\":false,\"fallback_to_v1\":false}");
  ASSERT_FALSE(path.isEmpty());
  ASSERT_TRUE(loadConfigFile(path));

  const ProtocolConfig& config = ProtocolConfig::instance();
  EXPECT_EQ(config.mode(), QStringLiteral("v2"));
  EXPECT_FALSE(config.heartbeatEnabled());
  EXPECT_FALSE(config.fallbackToV1());
}

TEST(ProtocolConfig, HeartbeatWindowDefaults)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());

  const QString path = writeConfig(dir, "{\"version\":1}");
  ASSERT_FALSE(path.isEmpty());
  ASSERT_TRUE(loadConfigFile(path));

  const ProtocolConfig& config = ProtocolConfig::instance();
  EXPECT_EQ(config.heartbeatPeriodMs(), 2000);
  EXPECT_EQ(config.heartbeatLostAfterMs(), 6000);
  EXPECT_EQ(config.heartbeatDegradedAfterMs(), 3000);
}

TEST(ProtocolConfig, HeartbeatWindowParsed)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());

  const QString path = writeConfig(
      dir,
      "{\"heartbeat\":{\"period_ms\":2000,\"lost_after_ms\":12000,"
      "\"degraded_after_ms\":4000}}");
  ASSERT_FALSE(path.isEmpty());
  ASSERT_TRUE(loadConfigFile(path));

  const ProtocolConfig& config = ProtocolConfig::instance();
  EXPECT_EQ(config.heartbeatPeriodMs(), 2000);
  EXPECT_EQ(config.heartbeatLostAfterMs(), 12000);
  EXPECT_EQ(config.heartbeatDegradedAfterMs(), 4000);
}

TEST(ProtocolConfig, HeartbeatWindowDerivedFromPeriod)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());

  const QString path = writeConfig(dir, "{\"heartbeat\":{\"period_ms\":1000}}");
  ASSERT_FALSE(path.isEmpty());
  ASSERT_TRUE(loadConfigFile(path));

  const ProtocolConfig& config = ProtocolConfig::instance();
  EXPECT_EQ(config.heartbeatPeriodMs(), 1000);
  EXPECT_EQ(config.heartbeatLostAfterMs(), 3000);    // 3 × period
  EXPECT_EQ(config.heartbeatDegradedAfterMs(), 1500);  // 1.5 × period
}

TEST(ProtocolConfig, HeartbeatWindowClamped)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());

  // period 太小 -> 500；lost 小于 period -> period；degraded 大于 lost -> lost。
  const QString path = writeConfig(
      dir,
      "{\"heartbeat\":{\"period_ms\":250,\"lost_after_ms\":100,"
      "\"degraded_after_ms\":90000}}");
  ASSERT_FALSE(path.isEmpty());
  ASSERT_TRUE(loadConfigFile(path));

  const ProtocolConfig& config = ProtocolConfig::instance();
  EXPECT_EQ(config.heartbeatPeriodMs(), 500);
  EXPECT_EQ(config.heartbeatLostAfterMs(), 500);
  EXPECT_EQ(config.heartbeatDegradedAfterMs(), 500);
}


TEST(ProtocolConfig, ServerDefaultsToAllNicsPort9201)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());

  // 没写 server 段：保持内置默认，且 hasServerSection() 为 false，
  // 让主窗口回退到「监听设置」记住的端点（旧安装行为不变）。
  const QString path = writeConfig(dir, "{\"version\":1}");
  ASSERT_FALSE(path.isEmpty());
  ASSERT_TRUE(loadConfigFile(path));

  const ProtocolConfig& config = ProtocolConfig::instance();
  EXPECT_FALSE(config.hasServerSection());
  EXPECT_EQ(config.serverBind(), QStringLiteral("0.0.0.0"));
  EXPECT_EQ(config.serverPort(), 9201);
  EXPECT_TRUE(config.serverAdvertiseIp().isEmpty());
}

TEST(ProtocolConfig, ServerEndpointParsedFromConfigFile)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());

  // 协议调试台截图里的端点：监听全部网卡，对外显示 172.19.64.1:9201。
  const QString path =
      writeConfig(dir, "{\"server\":{\"bind\":\"0.0.0.0\",\"port\":9201,"
                       "\"advertise_ip\":\"172.19.64.1\"}}");
  ASSERT_FALSE(path.isEmpty());
  ASSERT_TRUE(loadConfigFile(path));

  const ProtocolConfig& config = ProtocolConfig::instance();
  EXPECT_TRUE(config.hasServerSection());
  EXPECT_EQ(config.serverBind(), QStringLiteral("0.0.0.0"));
  EXPECT_EQ(config.serverPort(), 9201);
  EXPECT_EQ(config.serverAdvertiseIp(), QStringLiteral("172.19.64.1"));
}

TEST(ProtocolConfig, ServerBindAliasesMeanAllNics)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());

  // 手写配置常见的几种"全部网卡"写法都归一化成 0.0.0.0，
  // 否则会被当主机名解析，变成"监听失败"。
  const QList<QByteArray> aliases{"\"*\"", "\"all\"", "\"AUTO\"", "\"  \"", "\"\""};
  for (const QByteArray& alias : aliases)
  {
    const QString path = writeConfig(dir, "{\"server\":{\"bind\":" + alias + "}}");
    ASSERT_FALSE(path.isEmpty());
    ASSERT_TRUE(loadConfigFile(path)) << alias.constData();
    EXPECT_EQ(ProtocolConfig::instance().serverBind(), QStringLiteral("0.0.0.0"))
        << alias.constData();
  }
}

TEST(ProtocolConfig, ServerAcceptsConcreteNicAndQuotedPort)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());

  // 只监听指定网卡；端口写成字符串也要认（现场手写配置常带引号）。
  const QString path =
      writeConfig(dir, "{\"server\":{\"bind\":\"172.19.64.1\",\"port\":\"9300\"}}");
  ASSERT_FALSE(path.isEmpty());
  ASSERT_TRUE(loadConfigFile(path));

  const ProtocolConfig& config = ProtocolConfig::instance();
  EXPECT_EQ(config.serverBind(), QStringLiteral("172.19.64.1"));
  EXPECT_EQ(config.serverPort(), 9300);
  EXPECT_TRUE(config.serverAdvertiseIp().isEmpty());
}

TEST(ProtocolConfig, ServerInvalidPortKeepsDefault)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());

  // 越界/非法端口只告警，保留 9201，不阻断启动。
  for (const char* value : {"0", "70000", "-1", "\"abc\""})
  {
    const QString path = writeConfig(dir, QByteArray("{\"server\":{\"port\":") + value + "}}");
    ASSERT_FALSE(path.isEmpty());
    ASSERT_TRUE(loadConfigFile(path)) << value;
    EXPECT_EQ(ProtocolConfig::instance().serverPort(), 9201) << value;
  }
}

TEST(ProtocolConfig, ServerDoesNotDisturbOtherFields)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());

  const QString path = writeConfig(
      dir,
      "{\"mode\":\"v1\",\"heartbeat_enabled\":false,"
      "\"server\":{\"bind\":\"127.0.0.1\",\"port\":9202}}");
  ASSERT_FALSE(path.isEmpty());
  ASSERT_TRUE(loadConfigFile(path));

  const ProtocolConfig& config = ProtocolConfig::instance();
  EXPECT_EQ(config.mode(), QStringLiteral("v1"));
  EXPECT_FALSE(config.heartbeatEnabled());
  EXPECT_EQ(config.serverBind(), QStringLiteral("127.0.0.1"));
  EXPECT_EQ(config.serverPort(), 9202);
}

TEST(ProtocolConfig, AcceptsCommentsInConfigFile)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());

  // 现场维护 protocol.json 时会写说明：行注释、块注释、行尾注释都要能解析。
  const QByteArray json =
      "{\n"
      "  // 兼容旧车体：关闭心跳\n"
      "  \"mode\": \"v1\", /* 单连接 */\n"
      "  \"heartbeat_enabled\": false // 行尾注释\n"
      "}\n";
  const QString path = writeConfig(dir, json);
  ASSERT_FALSE(path.isEmpty());
  ASSERT_TRUE(loadConfigFile(path));

  EXPECT_EQ(ProtocolConfig::instance().mode(), QStringLiteral("v1"));
  EXPECT_FALSE(ProtocolConfig::instance().heartbeatEnabled());
}

TEST(ProtocolConfig, LegacyFlatFileIsRejected)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  // 旧格式：整份就是协议键值，没有 protocol 段 —— 已不再支持。
  const QString path =
      writeNamedConfig(dir, QStringLiteral("protocol.json"), "{\"mode\":\"v1\"}");
  ASSERT_FALSE(path.isEmpty());

  QString error;
  EXPECT_FALSE(loadWithArguments(QStringList{QStringLiteral("ant_ui_protocol_config_test"),
                                             QStringLiteral("--protocol-config"), path},
                                 &error));
  EXPECT_TRUE(error.contains(QStringLiteral("统一配置"))) << error.toStdString();
}

TEST(ProtocolConfig, UnifiedConfigProtocolSectionIsLoaded)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());

  // 统一配置：只取 protocol 段，display/topics 不应影响协议配置。
  const QString path = writeNamedConfig(dir, QStringLiteral("ant_ui.json"), R"({
    "version": 1,
    "protocol": {
      "mode": "v1",
      "heartbeat_enabled": false,
      "server": { "bind": "127.0.0.1", "port": 9303 }
    },
    "display": { "pointcloud_decimation": 2 },
    "topics": { "version": 1, "mode": "all" }
  })");
  ASSERT_FALSE(path.isEmpty());

  ASSERT_TRUE(loadWithArguments(
      QStringList{QStringLiteral("ant_ui_protocol_config_test"), QStringLiteral("--config"), path}));
  const ProtocolConfig& config = ProtocolConfig::instance();
  EXPECT_TRUE(config.loadedFromFile());
  EXPECT_EQ(config.sourcePath(), path);
  EXPECT_EQ(config.mode(), QStringLiteral("v1"));
  EXPECT_FALSE(config.heartbeatEnabled());
  EXPECT_TRUE(config.hasServerSection());
  EXPECT_EQ(config.serverBind(), QStringLiteral("127.0.0.1"));
  EXPECT_EQ(config.serverPort(), 9303);
}

TEST(ProtocolConfig, ExplicitProtocolConfigAcceptsUnifiedFile)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = writeNamedConfig(
      dir, QStringLiteral("ant_ui.json"),
      R"({"protocol": {"mode": "v2", "fallback_to_v1": false}})");
  ASSERT_FALSE(path.isEmpty());

  // 显式 --protocol-config 也接受统一配置（只含 protocol 段的部分文件）。
  ASSERT_TRUE(loadConfigFile(path));
  EXPECT_EQ(ProtocolConfig::instance().mode(), QStringLiteral("v2"));
  EXPECT_FALSE(ProtocolConfig::instance().fallbackToV1());
}

TEST(ProtocolConfig, UnifiedConfigWithoutProtocolSectionUsesDefaults)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = writeNamedConfig(
      dir, QStringLiteral("ant_ui.json"),
      R"({"version": 1, "display": {"font_size": 12}})");
  ASSERT_FALSE(path.isEmpty());

  ASSERT_TRUE(loadWithArguments(
      QStringList{QStringLiteral("ant_ui_protocol_config_test"), QStringLiteral("--config"), path}));
  const ProtocolConfig& config = ProtocolConfig::instance();
  // 统一配置里没有 protocol 段：回内置默认值，不算加载失败。
  EXPECT_FALSE(config.loadedFromFile());
  EXPECT_TRUE(config.heartbeatEnabled());
  EXPECT_EQ(config.mode(), QStringLiteral("v2"));
  EXPECT_FALSE(config.hasServerSection());
}

TEST(ProtocolConfig, ExplicitConfigMissingFileIsReported)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QStringList arguments{QStringLiteral("ant_ui_protocol_config_test"),
                              QStringLiteral("--config"),
                              QDir(dir.path()).filePath(QStringLiteral("missing.json"))};
  QString error;
  EXPECT_FALSE(loadWithArguments(arguments, &error));
  EXPECT_FALSE(error.isEmpty());
}

TEST(ProtocolConfig, UnifiedConfigSupportsComments)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = writeNamedConfig(dir, QStringLiteral("ant_ui.json"), R"({
    // ===== 统一配置 =====
    "version": 1,
    /* 协议模块 */ "protocol": {
      "mode": "v2" // 行尾注释
    }
  })");
  ASSERT_FALSE(path.isEmpty());

  ASSERT_TRUE(loadWithArguments(
      QStringList{QStringLiteral("ant_ui_protocol_config_test"), QStringLiteral("--config"), path}));
  EXPECT_EQ(ProtocolConfig::instance().mode(), QStringLiteral("v2"));
}

TEST(JsonText, KeepsSlashesInsideStrings)
{
  // 字符串里的 // 不是注释（例如说明字段写 URL）。
  const QByteArray input = "{\"note\":\"http://example/a/*b\"}";
  EXPECT_EQ(stripJsonComments(input), input);
}

TEST(JsonText, RemovesLineAndBlockComments)
{
  const QByteArray input =
      "{\n"
      "  // 行注释\n"
      "  \"a\": 1, /* 块注释 */\n"
      "  \"b\": 2 // 行尾注释\n"
      "}\n";
  const QByteArray stripped = stripJsonComments(input);
  EXPECT_FALSE(stripped.contains("行注释"));
  EXPECT_FALSE(stripped.contains("块注释"));
  EXPECT_FALSE(stripped.contains("行尾注释"));
  EXPECT_TRUE(stripped.contains("\"a\": 1"));
  EXPECT_TRUE(stripped.contains("\"b\": 2"));
}

#if defined(ANT_UI_CONFIG_JSON)
TEST(ProtocolConfig, ShippedUnifiedConfigIsValid)
{
  // 随包的 ant_ui.json 就是给人改的：注释写坏或字段写错时要立刻失败，
  // 而不是到现场才发现程序退回内置默认值。
  const QString path = QStringLiteral(ANT_UI_CONFIG_JSON);
  ASSERT_TRUE(QFileInfo::exists(path));
  ASSERT_TRUE(loadConfigFile(path));

  const ProtocolConfig& config = ProtocolConfig::instance();
  EXPECT_TRUE(config.loadedFromFile());
  EXPECT_EQ(config.sourcePath(), path);
  // 统一配置是现场可改文件：这里只校验“能解析、字段可用”，
  // 不强制 mode=v2 / heartbeat=true（现场可能按车体能力改成 v1 或关闭心跳）。
  EXPECT_FALSE(config.mode().isEmpty());
  EXPECT_GT(config.heartbeatPeriodMs(), 0);
  EXPECT_GT(config.heartbeatLostAfterMs(), 0);
  EXPECT_GT(config.fileChunkBytes(), 0);
  // 随包文件必须给出可用的服务端端点，否则程序会退回「监听设置」里的旧值。
  EXPECT_TRUE(config.hasServerSection());
  EXPECT_FALSE(config.serverBind().isEmpty());
  EXPECT_GT(config.serverPort(), 0);
}
#endif


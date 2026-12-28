/**
 * @file config_store.h
 * @brief 替代 rosparam / ros::package::getPath 的配置入口
 *
 * 单机模式下一律读本地；联网时由数据层把车体的配置文件拉回本地再读，
 * 对工具代码保持一致的行为。
 *
 * 启动时调用一次 install()：把配置灌进 compat 的 paramStore / packagePath，
 * 之后工具里所有 `NodeHandle::param`、`ros::package::getPath` 都会命中这里。
 */
#ifndef ANT_UI_VIEW_CONFIG_STORE_H
#define ANT_UI_VIEW_CONFIG_STORE_H

#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <map>

class QSettings;

namespace ant_ui
{
namespace view
{

/**
 * @brief 画布底色的内置默认值（ant_ui.json 的 display.canvas_background）。
 *
 * GlMapView 的调色板回退、设置窗口的默认色与主窗口的“跟随配置”比较共用这一份，
 * 避免默认值散落导致“配置文件说白底、画布却是深灰”。
 */
inline QString defaultCanvasBackground()
{
  return QStringLiteral("#ffffff");
}

/**
 * @brief 站点名标签文字颜色的内置默认值（ant_ui.json 的 display.label_color）。
 *
 * 设置窗口的默认色与 marker 生成器的回退值共用这一份；库位站点的标签默认只显示
 * 站点 ID（库位名/编号由 display.show_stock_label 控制，默认不显示），画布/点云颜色不受影响。
 */
inline QString defaultStationLabelColor()
{
  return QStringLiteral("#396059");
}

/**
 * @brief 站点球颜色的内置默认值（ant_ui.json 的 display.station_color）。
 *
 * 需求 7 指定 #396059（青绿）。设置窗口的默认色与 marker 生成器的回退值共用这一份。
 */
inline QString defaultStationColor()
{
  return QStringLiteral("#396059");
}

/** @brief 路线基色的内置默认值（ant_ui.json 的 display.route_color，默认 #7A7F7B）。 */
inline QString defaultRouteColor()
{
  return QStringLiteral("#7A7F7B");
}

/** @brief 路线方向箭头的内置默认色（ant_ui.json 的 display.arrow_color，默认 #AB63B0）。 */
inline QString defaultArrowColor()
{
  return QStringLiteral("#AB63B0");
}

class ConfigStore
{
public:
  /**
   * @brief 装载默认配置并写入 compat 兼容层。
   *
   * @param dataRoot 数据根目录（maps/PARAM/config 所在处）；
   *                 为空时用程序目录。
   */
  static void install(const QString& dataRoot = QString());

  /** @brief 数据根目录（`ros::package::getPath` 的返回值）。 */
  static QString dataRoot();

  /**
   * @brief 显示配置的路径（ant_ui.json 的 display 段）。
   *
   * 优先级：`--display-config <文件>` > `--config <文件>` >
   * 程序目录/当前目录/用户配置目录的 ant_ui.json（有 display 段时）。
   * 都没有时返回空（含义是全部用内置默认）；旧 display.json 不再读取。
   */
  static QString displayConfigPath();

  /** @brief 读取显示配置：只认统一配置的 display 段。 */
  static bool loadDisplayConfig(const QString& path, QString* error = nullptr);

  /**
   * @brief 点动控制配置的路径（ant_ui.json 的 teleop 段）。
   *
   * 优先级：`--config <文件>` > 程序目录/当前目录/用户配置目录的 ant_ui.json
   * （文件里必须有 teleop 段）。没有专用 `--teleop-config` 参数。
   * 都没有时返回空，调用方使用内置默认值。
   */
  static QString teleopConfigPath();

  /** @brief 读取点动控制配置：只认统一配置的 teleop 段。 */
  static bool loadTeleopConfig(const QString& path, QString* error = nullptr);

  /**
   * @brief 部署工具配置的路径（ant_ui.json 的 deployment 段）。
   *
   * 优先级：`--config <文件>` > 程序目录/当前目录/用户配置目录的 ant_ui.json
   * （文件里必须有 deployment 段）。没有专用命令行参数；都没有时返回空，
   * 调用方使用内置默认路径。
   */
  static QString deploymentConfigPath();

  /** @brief 读取部署工具配置：只认统一配置的 deployment 段。 */
  static bool loadDeploymentConfig(const QString& path, QString* error = nullptr);

  /** @brief 读取配置值；缺省时返回 fallback。 */
  static QString value(const QString& key, const QString& fallback = QString());

  /**
   * @brief 读取布尔配置：接受 true/false、1/0、on/off、yes/no（不区分大小写）。
   *
   * 缺省（键不存在）返回 fallback；非法值告警一次并回退 fallback，
   * 不阻断启动（与 ant_ui.json 其它字段的处理一致）。
   */
  static bool boolValue(const QString& key, bool fallback = false);

  /**
   * @brief 读取整数配置并夹取到 [minValue, maxValue]。
   *
   * 缺省返回 fallback（fallback 本身也按范围夹取）；非数字/越界告警并回退，
   * 保证“配置写错只告警、不改变默认行为”。
   */
  static int intValue(const QString& key, int fallback, int minValue, int maxValue);

  /**
   * @brief 点云图导入格式（ant_ui.json 的 deployment.pointcloud_image_import_format）。
   *
   * 1（默认）= 只接收本程序「pcd转png」生成的 PNG 图片（内嵌 world_rect_m 与配色元数据）；
   * 0 = 现有逻辑：支持 PCD/PLY、常见光栅图片和坐标 JSON。
   * 缺省/非法值回退 1；读取时即告警，不阻断启动。改完配置文件重启生效。
   */
  static int pointCloudImageImportFormat();

  /** @brief 设置配置值（同时写入 paramStore）。 */
  static void setValue(const QString& key, const QString& value);

  /**
   * @brief 把一项本机覆盖值同步写入 QSettings 与运行期 ConfigStore。
   *
   * @param settings 由调用方持有的 QSettings（与同次保存的其它写入共用同一实例）。
   * @param key 显示配置的裸键（如 pointcloud_color），不要带 `param/` 前缀。
   * @param value 配置文本；空串表示删除 QSettings 覆盖并把运行期值置空。
   *
   * QSettings 的 `param/<key>` 只用于下次启动时由 install() 重新加载；当前进程的
   * GlMapView / Marker 生成器直接读 ConfigStore 的裸键。两处必须同时更新，否则会
   * 出现“保存后当前界面不生效、重启后才生效”的假保存。
   */
  static void writeParamOverride(QSettings& settings, const QString& key,
                                 const QString& value);

  /**
   * @brief 删除配置键（测试/临时恢复用；不写配置文件）。
   *
   * 用于测试作用域恢复“键原本不存在”的状态；业务配置请用 setValue()。
   */
  static void removeValue(const QString& key);

  /** @brief 从 JSON 文件叠加配置（键值对，值为字符串/数字/布尔）。 */
  static bool loadJsonFile(const QString& path, QString* error = nullptr);

  /** @brief 当前全部键值（调试/测试用）。 */
  static QJsonObject snapshot();

  /** @brief 清空（测试用）。 */
  static void reset();

private:
  /** @brief 把一份"键 = 字符串/数字/布尔"的对象叠加进 paramStore。 */
  static void applyConfigObject(const QJsonObject& object);
};

}  // namespace view
}  // namespace ant_ui

#endif  // ANT_UI_VIEW_CONFIG_STORE_H

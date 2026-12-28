/**
 * @file theme_live_smoke.cpp
 * @brief 主题与车体显示配置的冒烟测试（不依赖 GTest / CMake / 显示器）
 *
 * 覆盖：
 *   1. 默认主题：白底画布、#55aaff 单色点云、png 车体图片；
 *   2. 视图按 ConfigStore 载入调色板；
 *   3. 改 ConfigStore（模拟设置窗口保存）后 reloadCanvasPalette()，已有视图无需
 *      重启就换底色/点云颜色；
 *   4. 「跟随画布配色」在浅底上取浅底对比色；
 *   5. 设置保存后的统一入口 refreshAllCanvasPalettes() 能覆盖所有已创建视图；
 *   6. 没有颜色变化时该入口同样刷新（不按差异标志门控）；
 *   7. 没有画布时返回 0；
 *   8. 车体显示模式：显式 stl / png、世界长度与中心对位；
 *   9. png 图片缺失时回退 STL/方块（错误原因可读）；
 *  10. ant_ui.json 的 display.pointcloud_color*（单色/渐变/缺色回退）经 ConfigStore
 *      应用到画布调色板。
 *
 * 用法：
 *   qmake theme_live_smoke.pro && mingw32-make
 *   release\theme_live_smoke.exe        # 退出码 0 = 通过
 */
#include <QApplication>
#include <QColor>
#include <QFile>
#include <QPointF>
#include <QSettings>
#include <QSize>
#include <QTemporaryDir>
#include <QTransform>
#include <QWidget>

#include <cmath>
#include <cstdio>
#include <vector>

#include "ant_ui/storage/config_store.h"
#include "ant_ui/ui/app_theme.h"
#include "ant_ui/view/gl_map_view.h"
#include "ant_ui/view/vehicle_image.h"

namespace
{

int g_failures = 0;

void expect(bool condition, const char* what)
{
  if (condition)
  {
    std::printf("  PASS  %s\n", what);
    return;
  }
  ++g_failures;
  std::printf("  FAIL  %s\n", what);
}

void clearPointColorKeys()
{
  ant_ui::view::ConfigStore::setValue(QStringLiteral("pointcloud_color_mode"), QString());
  ant_ui::view::ConfigStore::setValue(QStringLiteral("pointcloud_color"), QString());
  ant_ui::view::ConfigStore::setValue(QStringLiteral("pointcloud_color_low"), QString());
  ant_ui::view::ConfigStore::setValue(QStringLiteral("pointcloud_color_high"), QString());
}

bool pointNear(const QPointF& actual, const QPointF& expected, double tolerance = 1e-6)
{
  return std::abs(actual.x() - expected.x()) <= tolerance &&
         std::abs(actual.y() - expected.y()) <= tolerance;
}

}  // namespace

int main(int argc, char** argv)
{
  // 无显示器环境（CI / ssh）也能跑：使用 offscreen 平台。
  qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));

  // 第 10 节要通过 ant_ui.json 的 display 段验证配置文件路径。临时配置必须在
  // QApplication 之前准备好，用 --config 注入，避免 exe 同目录/当前目录/用户目录
  // 里的真配置抢先命中。
  QTemporaryDir configDir;
  const QString configPath = configDir.filePath(QStringLiteral("ant_ui.json"));
  std::vector<QByteArray> argumentStorage{
      QByteArray(argv != nullptr && argc > 0 ? argv[0] : ""), QByteArray("--config"),
      configPath.toLocal8Bit()};
  std::vector<char*> appArguments;
  appArguments.reserve(argumentStorage.size());
  for (QByteArray& argument : argumentStorage)
  {
    appArguments.push_back(argument.data());
  }
  int appArgc = static_cast<int>(appArguments.size());
  QApplication app(appArgc, appArguments.data());
  // 第 12 节验证本机覆盖值同时写 QSettings 与运行期 ConfigStore；使用独立身份，
  // 不读写现场真实设置。
  QApplication::setOrganizationName(QStringLiteral("ANTThemeLiveSmoke"));
  QApplication::setApplicationName(QStringLiteral("theme_live_smoke"));
  QSettings().clear();

  using ant_ui::view::ConfigStore;
  using ant_ui::view::GlMapView;
  using ant_ui::view::VehicleDisplayMode;
  using ant_ui::view::VehicleImageAdjust;
  using ant_ui::view::vehicleImageScreenTransform;

  std::printf("== 1. 默认主题：白底画布 / #55aaff 点云 / png 车体\n");
  ConfigStore::reset();
  {
    GlMapView view;
    expect(view.canvasBackground() == QColor(QStringLiteral("#ffffff")), "默认画布白底");
    expect(view.pointCloudDisplayColors().low == QColor(QStringLiteral("#55aaff")),
           "默认点云为 #55aaff");
    expect(view.pointCloudDisplayColors().image == QColor(QStringLiteral("#55aaff")),
           "默认栅格点图同为 #55aaff");
    expect(view.vehicleDisplayMode() == VehicleDisplayMode::Png, "默认车体显示为 png");
    expect(view.hasVehicleImage(), "内置图片 :/agv-6.png 已加载");
    expect(view.vehicleImageError().isEmpty(), "默认图片无加载错误");
  }

  std::printf("== 2. 视图按配置载入调色板\n");
  ConfigStore::setValue(QStringLiteral("canvas_background"), QStringLiteral("#2B2F33"));
  clearPointColorKeys();
  {
    GlMapView view;
    expect(view.canvasBackground() == QColor(QStringLiteral("#2B2F33")),
           "构造时载入深色画布底");
    expect(view.pointCloudDisplayColors().low == QColor(QStringLiteral("#55aaff")),
           "未覆盖时点云仍为默认 #55aaff");
  }

  std::printf("== 3. 保存设置后 reloadCanvasPalette() 立即换色\n");
  {
    GlMapView view;
    ConfigStore::setValue(QStringLiteral("canvas_background"), QStringLiteral("#A9A9A9"));
    ConfigStore::setValue(QStringLiteral("pointcloud_color_mode"), QStringLiteral("single"));
    ConfigStore::setValue(QStringLiteral("pointcloud_color"), QStringLiteral("#ff0000"));
    view.reloadCanvasPalette();
    expect(view.canvasBackground() == QColor(QStringLiteral("#A9A9A9")),
           "已有视图立即换画布底色");
    expect(view.pointCloudDisplayColors().low == QColor(QStringLiteral("#ff0000")),
           "已有视图立即换点云颜色");
    expect(view.pointCloudDisplayColors().image == QColor(QStringLiteral("#ff0000")),
           "点图/栅格颜色同步变化");
  }

  std::printf("== 4. 跟随画布配色按新底色重新取色\n");
  {
    GlMapView view;
    ConfigStore::setValue(QStringLiteral("canvas_background"), QStringLiteral("#A9A9A9"));
    ConfigStore::setValue(QStringLiteral("pointcloud_color_mode"), QStringLiteral("auto"));
    ConfigStore::setValue(QStringLiteral("pointcloud_color"), QString());
    view.reloadCanvasPalette();
    expect(view.pointCloudDisplayColors().low == QColor(31, 79, 184),
           "浅底低处色为深蓝");
    expect(view.pointCloudDisplayColors().high == QColor(209, 84, 26),
           "浅底高处色为深橙");
  }

  std::printf("== 5. refreshAllCanvasPalettes() 覆盖所有已创建视图\n");
  {
    // 两个视图挂在同一个（未 show 的）父控件下：与部署页/编辑页各有一块画布、
    // 后台页画布不可见的情况一致，隐藏视图也必须被刷新。
    QWidget parent;
    GlMapView viewA(&parent);
    GlMapView viewB(&parent);
    ConfigStore::setValue(QStringLiteral("canvas_background"), QStringLiteral("#D0D4D8"));
    const int refreshed = ant_ui::view::refreshAllCanvasPalettes();
    expect(refreshed == 2, "返回刷新数量 2");
    expect(viewA.canvasBackground() == QColor(QStringLiteral("#D0D4D8")), "视图 A 换色");
    expect(viewB.canvasBackground() == QColor(QStringLiteral("#D0D4D8")), "视图 B 换色");
  }

  std::printf("== 6. 无颜色变化时保存也会刷新（不按差异标志门控）\n");
  {
    GlMapView view;
    const QColor before = view.canvasBackground();
    // 配置与构造时相同，没有任何颜色差异；保存仍必须刷新到当前画布。
    const int refreshed = ant_ui::view::refreshAllCanvasPalettes();
    expect(refreshed == 1, "未改颜色仍刷新 1 个视图");
    expect(view.canvasBackground() == before, "刷新后保持当前底色");
  }

  std::printf("== 7. 没有画布时返回 0\n");
  {
    // 无画布时主窗口据此把提示改成“当前无画布，打开画布后生效”。
    const int refreshed = ant_ui::view::refreshAllCanvasPalettes();
    expect(refreshed == 0, "没有画布返回 0");
  }

  std::printf("== 8. 车体显示模式：显式 stl / png 与世界长度\n");
  ConfigStore::reset();
  {
    ConfigStore::setValue(QStringLiteral("vehicle_display_mode"), QStringLiteral("stl"));
    GlMapView view;
    expect(view.vehicleDisplayMode() == VehicleDisplayMode::Stl, "显式 stl 生效");
    expect(!view.hasVehicleImage(), "stl 模式不加载图片");
    expect(view.vehicleImageError().isEmpty(), "stl 模式无图片错误");
  }
  {
    ConfigStore::setValue(QStringLiteral("vehicle_display_mode"), QStringLiteral("png"));
    ConfigStore::setValue(QStringLiteral("vehicle_image"), QStringLiteral(":/agv-6.png"));
    ConfigStore::setValue(QStringLiteral("vehicle_image_length_m"), QStringLiteral("2.5"));
    GlMapView view;
    expect(view.vehicleDisplayMode() == VehicleDisplayMode::Png, "显式 png 生效");
    expect(view.hasVehicleImage(), "png 模式图片已加载");
    expect(std::abs(view.vehicleImageWorldSize().width() - 2.5) < 1e-9,
           "世界长度来自配置 2.5 m");
    expect(std::abs(view.vehicleImageWorldSize().height() - 2.5 * 270.0 / 480.0) < 1e-9,
           "高度按图片宽高比");

    const QPointF anchor = view.vehicleImageAnchorNormalized();
    expect(std::abs(anchor.x() - 0.8) < 1e-6 && std::abs(anchor.y() - 0.5) < 1e-6,
           "内置图默认锚点是两叉臂黑点中点 (0.8, 0.5)");
    QTransform place;
    expect(vehicleImageScreenTransform(view.camera(), QSize(480, 270), 10.0, -5.0, 0.0, 2.5,
                                       anchor, VehicleImageAdjust(), &place),
           "默认相机下带锚点的放置变换可用");
    const QPointF pose = view.camera().worldToScreen(QPointF(10.0, -5.0));
    expect(pointNear(place.map(QPointF(480.0 * anchor.x(), 270.0 * anchor.y())), pose),
           "两叉臂黑点中点对齐 base_link");
  }

  std::printf("== 9. png 图片缺失时回退 STL/方块\n");
  {
    ConfigStore::setValue(QStringLiteral("vehicle_image"),
                          QStringLiteral(":/missing-agv-image.png"));
    GlMapView view;
    expect(view.vehicleDisplayMode() == VehicleDisplayMode::Png, "模式仍是 png");
    expect(!view.hasVehicleImage(), "缺失图片未加载");
    expect(!view.vehicleImageError().isEmpty(), "错误原因非空");
  }

  std::printf("== 10. ant_ui.json 的 display.pointcloud_color* 生效（配置文件）\n");
  {
    expect(configDir.isValid(), "临时配置目录可用");
    QFile configFile(configPath);
    const auto writeConfig = [&configFile](const QByteArray& body) {
      if (!configFile.open(QIODevice::WriteOnly | QIODevice::Truncate))
      {
        return false;
      }
      const bool written = configFile.write(body) == body.size();
      configFile.close();
      return written;
    };
    const auto installConfig = [&configDir]() {
      ConfigStore::reset();
      ConfigStore::install(configDir.path());
    };

    // 单色红：display 段生效，画布与栅格点图都用该色。
    expect(writeConfig("{\"display\":{\"pointcloud_color_mode\":\"single\","
                       "\"pointcloud_color\":\"#ff0000\"}}"),
           "写入单色配置");
    installConfig();
    {
      GlMapView view;
      expect(view.pointCloudDisplayColors().low == QColor(QStringLiteral("#ff0000")),
             "配置文件单色点云生效");
      expect(view.pointCloudDisplayColors().image == QColor(QStringLiteral("#ff0000")),
             "配置文件栅格点图同色");
    }

    // 高度渐变：low/high 来自配置文件，栅格点图用高处色。
    expect(writeConfig("{\"display\":{\"pointcloud_color_mode\":\"gradient\","
                       "\"pointcloud_color_low\":\"#00ff00\","
                       "\"pointcloud_color_high\":\"#0000ff\"}}"),
           "写入渐变配置");
    installConfig();
    {
      GlMapView view;
      expect(view.pointCloudDisplayColors().low == QColor(QStringLiteral("#00ff00")),
             "配置文件渐变低处色生效");
      expect(view.pointCloudDisplayColors().high == QColor(QStringLiteral("#0000ff")),
             "配置文件渐变高处色生效");
      expect(view.pointCloudDisplayColors().image == QColor(QStringLiteral("#0000ff")),
             "栅格点图用高处色");
    }

    // 渐变缺一色：与 resolvePointCloudDisplayColors 一致，回退默认单色。
    expect(writeConfig("{\"display\":{\"pointcloud_color_mode\":\"gradient\","
                       "\"pointcloud_color_low\":\"#00ff00\"}}"),
           "写入缺色渐变配置");
    installConfig();
    {
      GlMapView view;
      expect(view.pointCloudDisplayColors().low == QColor(QStringLiteral("#55aaff")),
             "渐变缺色回退默认 #55aaff");
    }

    ConfigStore::reset();
  }

  std::printf("== 11. display.style 界面风格（0=原设置，1=风格 1）\n");
  {
    using namespace ant_ui::ui;
    ConfigStore::reset();
    ConfigStore::install(QCoreApplication::applicationDirPath());
    expect(uiStyle() == 0, "缺省 display.style 为 0");

    // 风格 0 必须完全沿用 display.theme_* 的配置；颜色用非默认值以便识别。
    ConfigStore::setValue(QStringLiteral("theme_top_bar_bg"), QStringLiteral("#010203"));
    ConfigStore::setValue(QStringLiteral("theme_tool_menu_bar_bg"), QStringLiteral("#111213"));
    ConfigStore::setValue(QStringLiteral("theme_tool_sidebar_bg"), QStringLiteral("#212223"));
    ConfigStore::setValue(QStringLiteral("theme_station_route_bg"), QStringLiteral("#313233"));
    ConfigStore::setValue(QStringLiteral("theme_status_bar_bg"), QStringLiteral("#414243"));
    ConfigStore::setValue(QStringLiteral("style"), QStringLiteral("0"));
    expect(topBarPalette().background == QColor(QStringLiteral("#010203")), "风格 0 沿用顶部栏原设置");
    expect(toolActionBarPalette().background == QColor(QStringLiteral("#111213")),
           "风格 0 沿用工具栏原设置");
    expect(toolSidebarPalette().background == QColor(QStringLiteral("#212223")),
           "风格 0 沿用左侧工具组原设置");
    expect(stationRoutePalette().background == QColor(QStringLiteral("#313233")),
           "风格 0 沿用右侧页原设置");
    expect(statusBarPalette().background == QColor(QStringLiteral("#414243")),
           "风格 0 沿用状态栏原设置");

    ConfigStore::setValue(QStringLiteral("style"), QStringLiteral("1"));
    expect(uiStyle() == 1, "display.style=1 被识别");
    expect(topBarPalette().background == QColor(QStringLiteral("#1c2431")),
           "风格 1 顶部系统栏背景 #1c2431");
    expect(toolActionBarPalette().background == QColor(QStringLiteral("#343841")),
           "风格 1 工具栏背景 #343841");
    expect(toolMenuBarPalette().background == QColor(QStringLiteral("#343841")),
           "风格 1 工具菜单栏同为 #343841");
    expect(toolSidebarPalette().background == QColor(QStringLiteral("#181f29")),
           "风格 1 画布左侧工具组背景 #181f29");
    expect(stationRoutePalette().background == QColor(QStringLiteral("#242c39")),
           "风格 1 右侧站点/路线页背景 #242c39");
    expect(statusBarPalette().background == QColor(QStringLiteral("#27313b")),
           "风格 1 底部状态栏背景 #27313b");

    // 风格 1 只是配色覆盖：不得把 theme_* 配置值改写成新颜色（否则切回 0 会丢失原设置）。
    expect(ConfigStore::value(QStringLiteral("theme_top_bar_bg")) == QStringLiteral("#010203"),
           "风格 1 不改写 theme_top_bar_bg 原配置值");
    expect(ConfigStore::value(QStringLiteral("theme_station_route_bg")) ==
               QStringLiteral("#313233"),
           "风格 1 不改写 theme_station_route_bg 原配置值");
    expect(contrastRatio(topBarPalette().background, topBarPalette().foreground) >= 3.0,
           "风格 1 顶部栏原前景对比不足时自动取可读色");
    expect(contrastRatio(statusBarPalette().background, statusBarPalette().foreground) >= 3.0,
           "风格 1 状态栏原前景对比不足时自动取可读色");
    ConfigStore::setValue(QStringLiteral("theme_top_bar_fg"), QStringLiteral("#fafafa"));
    expect(topBarPalette().foreground == QColor(QStringLiteral("#fafafa")),
           "风格 1 原前景色对比足够时保持不变");
    expect(styleOneStationActionBackground(true) == QColor(QStringLiteral("#1F8996")),
           "风格 1 站点操作按钮可点击色 #1F8996");
    expect(styleOneStationActionBackground(false) == QColor(QStringLiteral("#24505E")),
           "风格 1 站点操作按钮不可点击色 #24505E");
    expect(styleOneStationActionHoverBackground() == QColor(QStringLiteral("#DBA45B")),
           "风格 1 站点操作按钮可点击态悬停色 #DBA45B");

    ConfigStore::setValue(QStringLiteral("style"), QStringLiteral("2"));
    expect(uiStyle() == 0, "style 越界回退 0");
    expect(topBarPalette().background == QColor(QStringLiteral("#010203")),
           "style 非法时仍沿用原主题配色");
    ConfigStore::reset();
  }

  ConfigStore::setValue(QStringLiteral("vehicle_display_mode"), QStringLiteral("png"));
  ConfigStore::setValue(QStringLiteral("vehicle_image"), QStringLiteral(":/agv-6.png"));
  ConfigStore::setValue(QStringLiteral("vehicle_image_length_m"), QStringLiteral("2.0"));
  ConfigStore::setValue(QStringLiteral("canvas_background"), QStringLiteral("#ffffff"));
  clearPointColorKeys();

  std::printf("== 12. 点云颜色本机覆盖同步运行期 ConfigStore（保存即生效回归）\n");
  {
    QSettings settings;
    settings.clear();
    QFile configFile(configPath);
    expect(configFile.open(QIODevice::WriteOnly | QIODevice::Truncate) &&
               configFile.write("{\"display\":{\"canvas_background\":\"#ffffff\","
                                "\"pointcloud_color_mode\":\"single\","
                                "\"pointcloud_color\":\"#55aaff\"}}") > 0,
           "写入点云保存回归配置");
    configFile.close();
    ConfigStore::reset();
    ConfigStore::install(configDir.path());
    GlMapView view;
    expect(view.pointCloudDisplayColors().low == QColor(QStringLiteral("#55aaff")),
           "保存前画布为初始点云色");

    // 设置窗口保存点云单色：调用 MainWindow 使用的同一个写入入口。
    const ant_ui::view::PointCloudColorOverrides colors =
        ant_ui::view::makePointCloudColorOverrides(
            QStringLiteral("single"), QColor(QStringLiteral("#ff2200")), QColor(),
            QColor());
    ConfigStore::writeParamOverride(settings, QStringLiteral("pointcloud_color_mode"),
                                    colors.mode);
    ConfigStore::writeParamOverride(settings, QStringLiteral("pointcloud_color"),
                                    colors.single);
    ConfigStore::writeParamOverride(settings, QStringLiteral("pointcloud_color_low"),
                                    colors.low);
    ConfigStore::writeParamOverride(settings, QStringLiteral("pointcloud_color_high"),
                                    colors.high);
    settings.sync();

    expect(ConfigStore::value(QStringLiteral("pointcloud_color")) ==
               QStringLiteral("#ff2200"),
           "QSettings 与运行期 ConfigStore 同步写入（裸键而非 param/ 前缀键）");
    expect(settings.value(QStringLiteral("param/pointcloud_color")).toString() ==
               QStringLiteral("#ff2200"),
           "QSettings 保留 param/ 前缀供下次启动读取");
    ant_ui::view::refreshAllCanvasPalettes();
    expect(view.pointCloudDisplayColors().low == QColor(QStringLiteral("#ff2200")),
           "保存后已有 GlMapView 立即换新点云色（无需重启）");

    // 高度渐变：写入 mode/low/high，同时清掉单色覆盖；当前视图同样立即换色。
    const ant_ui::view::PointCloudColorOverrides gradient =
        ant_ui::view::makePointCloudColorOverrides(
            QStringLiteral("gradient"), QColor(), QColor(QStringLiteral("#00ff00")),
            QColor(QStringLiteral("#0000ff")));
    ConfigStore::writeParamOverride(settings, QStringLiteral("pointcloud_color_mode"),
                                    gradient.mode);
    ConfigStore::writeParamOverride(settings, QStringLiteral("pointcloud_color"),
                                    gradient.single);
    ConfigStore::writeParamOverride(settings, QStringLiteral("pointcloud_color_low"),
                                    gradient.low);
    ConfigStore::writeParamOverride(settings, QStringLiteral("pointcloud_color_high"),
                                    gradient.high);
    ant_ui::view::refreshAllCanvasPalettes();
    expect(ConfigStore::value(QStringLiteral("pointcloud_color_mode")) ==
               QStringLiteral("gradient") &&
               ConfigStore::value(QStringLiteral("pointcloud_color_low")) ==
                   QStringLiteral("#00ff00") &&
               ConfigStore::value(QStringLiteral("pointcloud_color_high")) ==
                   QStringLiteral("#0000ff"),
           "保存高度渐变模式与高低两色立即写入运行期 ConfigStore");
    expect(!settings.contains(QStringLiteral("param/pointcloud_color")),
           "切到渐变后清掉不再适用的单色覆盖");
    expect(view.pointCloudDisplayColors().low == QColor(QStringLiteral("#00ff00")) &&
               view.pointCloudDisplayColors().high == QColor(QStringLiteral("#0000ff")),
           "保存后已有 GlMapView 立即切换为渐变两色");

    // 跟随画布配色：模式立即变为 auto，颜色按当前画布实时重算。
    const ant_ui::view::PointCloudColorOverrides autoColors =
        ant_ui::view::makePointCloudColorOverrides(
            QStringLiteral("auto"), QColor(), QColor(), QColor());
    ConfigStore::writeParamOverride(settings, QStringLiteral("pointcloud_color_mode"),
                                    autoColors.mode);
    ConfigStore::writeParamOverride(settings, QStringLiteral("pointcloud_color"),
                                    autoColors.single);
    ConfigStore::writeParamOverride(settings, QStringLiteral("pointcloud_color_low"),
                                    autoColors.low);
    ConfigStore::writeParamOverride(settings, QStringLiteral("pointcloud_color_high"),
                                    autoColors.high);
    ant_ui::view::refreshAllCanvasPalettes();
    expect(ConfigStore::value(QStringLiteral("pointcloud_color_mode")) ==
               QStringLiteral("auto"),
           "保存跟随画布模式立即写入运行期 ConfigStore");
    expect(view.pointCloudDisplayColors().low == QColor(31, 79, 184) &&
               view.pointCloudDisplayColors().high == QColor(209, 84, 26),
           "保存后已有 GlMapView 立即按白底切换为自动对比色");

    // 再存回单色红色，用于验证 QSettings 持久化与重启重读。
    ConfigStore::writeParamOverride(settings, QStringLiteral("pointcloud_color_mode"),
                                    colors.mode);
    ConfigStore::writeParamOverride(settings, QStringLiteral("pointcloud_color"),
                                    colors.single);
    ConfigStore::writeParamOverride(settings, QStringLiteral("pointcloud_color_low"),
                                    colors.low);
    ConfigStore::writeParamOverride(settings, QStringLiteral("pointcloud_color_high"),
                                    colors.high);
    settings.sync();
    ant_ui::view::refreshAllCanvasPalettes();
    expect(view.pointCloudDisplayColors().low == QColor(QStringLiteral("#ff2200")),
           "从自动模式切回单色红色也立即生效");

    // 模拟重启：install() 会从 QSettings 的 param/ 键重新叠加到 ConfigStore。
    ConfigStore::reset();
    ConfigStore::install(configDir.path());
    expect(ConfigStore::value(QStringLiteral("pointcloud_color")) ==
               QStringLiteral("#ff2200"),
           "重启后仍读回已保存的点云色");
    settings.clear();
    settings.sync();
    ConfigStore::reset();
  }

  std::printf("\n%s（失败 %d 项）\n", g_failures == 0 ? "全部通过" : "存在失败", g_failures);
  return g_failures == 0 ? 0 : 1;
}

/**
 * @file font_scope_smoke.cpp
 * @brief 字体配置作用域的冒烟测试（不依赖 GTest / CMake）
 *
 * 验证 `ant_ui.json` 的 display.font_family / font_size：
 *   1. 不写 QSettings（临时设置目录保持为空）；
 *   2. 不改环境变量（不会泄漏给子进程与其他程序）；
 *   3. 不往系统字体库里装/删字体；
 *   4. 唯一改变的是**本进程**的 application font；基础字体（地图画布/标尺用）
 *      在重复 install 后仍是安装前的系统字体；
 *   5. 未设置 organizationName/applicationName 时不读写与其他 Qt 程序共享的
 *      默认设置位置。
 *
 * 用法：
 *   qmake font_scope_smoke.pro && mingw32-make
 *   release\font_scope_smoke.exe        # 退出码 0 = 通过
 */
#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QFontDatabase>
#include <QProcessEnvironment>
#include <QSettings>
#include <QTemporaryDir>
#include <QWidget>

#include <cstdio>

#include "ant_ui/storage/config_store.h"
#include "ant_ui/view/font_settings.h"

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

void applyFontConfig(const QString& family, int size)
{
  ant_ui::view::ConfigStore::reset();
  if (!family.isEmpty())
  {
    ant_ui::view::ConfigStore::setValue(QStringLiteral("font_family"), family);
  }
  if (size > 0)
  {
    ant_ui::view::ConfigStore::setValue(QStringLiteral("font_size"), QString::number(size));
  }
}

/** @brief 让 QSettings() 落到临时目录，退出作用域时恢复默认格式与工作目录。 */
class ScopedSettingsIsolation
{
public:
  explicit ScopedSettingsIsolation(const QString& iniDir)
      : previousFormat_(QSettings::defaultFormat()), previousCwd_(QDir::currentPath())
  {
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, iniDir);
    QDir::setCurrent(iniDir);
  }
  ~ScopedSettingsIsolation()
  {
    QSettings::setDefaultFormat(previousFormat_);
    QDir::setCurrent(previousCwd_);
  }

private:
  QSettings::Format previousFormat_;
  QString previousCwd_;
};

}  // namespace

int main(int argc, char** argv)
{
  ant_ui::view::AntApplication app(argc, argv);
  QCoreApplication::setOrganizationName(QStringLiteral("ANT"));
  QCoreApplication::setApplicationName(QStringLiteral("ANT UI"));

  QTemporaryDir dir;
  if (!dir.isValid())
  {
    std::printf("FAIL 无法创建临时目录\n");
    return 1;
  }
  ScopedSettingsIsolation isolation(dir.path());

  std::printf("== 1. 不写 QSettings\n");
  {
    const bool emptyBefore =
        QDir(dir.path()).entryList(QDir::NoDotAndDotDot | QDir::AllEntries).isEmpty();
    expect(emptyBefore, "临时设置目录初始为空");

    applyFontConfig(QStringLiteral("SimSun"), 13);
    ant_ui::view::FontSettings::install();

    expect(QDir(dir.path()).entryList(QDir::NoDotAndDotDot | QDir::AllEntries).isEmpty(),
           "install() 之后临时设置目录仍为空（未产生任何设置文件）");
    QSettings settings;
    expect(settings.allKeys().isEmpty(), "install() 没有产生任何 QSettings 键");
  }

  std::printf("== 2. 不改环境变量\n");
  {
    const QStringList before = QProcessEnvironment::systemEnvironment().toStringList();
    applyFontConfig(QStringLiteral("SimSun"), 13);
    ant_ui::view::FontSettings::install();
    const QStringList after = QProcessEnvironment::systemEnvironment().toStringList();
    expect(before == after, "环境变量前后完全一致");
  }

  std::printf("== 3. 不改系统字体库\n");
  {
    const QStringList before = QFontDatabase().families();
    applyFontConfig(QStringLiteral("SimSun"), 13);
    ant_ui::view::FontSettings::install();
    const QStringList after = QFontDatabase().families();
    expect(before == after, "字体库家庭列表前后一致");
  }

  std::printf("== 4. 只改本进程的 application font，基础字体不变\n");
  {
    applyFontConfig(QString(), 0);
    ant_ui::view::FontSettings::install();
    const QFont base = ant_ui::view::FontSettings::baseFont();
    expect(!base.family().isEmpty(), "首次 install 捕获到了安装前的系统字体");

    applyFontConfig(QStringLiteral("SimSun"), 13);
    ant_ui::view::FontSettings::install();
    expect(ant_ui::view::FontSettings::enabled(), "配置生效");
    expect(QApplication::font().pointSize() == 13, "本进程 application font 字号变为 13");
    expect(QApplication::font().family() == QStringLiteral("SimSun"),
           "本进程 application font 字体族变为 SimSun");
    expect(ant_ui::view::FontSettings::baseFont().family() == base.family(),
           "基础字体族未被配置字体污染（地图画布/标尺用它）");
    expect(ant_ui::view::FontSettings::baseFont().pointSize() == base.pointSize(),
           "基础字体字号未被污染");

    applyFontConfig(QStringLiteral("SimSun"), 9);
    ant_ui::view::FontSettings::install();
    expect(ant_ui::view::FontSettings::baseFont().pointSize() == base.pointSize(),
           "重复 install 后基础字体仍不变（幂等）");
    expect(QApplication::font().pointSize() == 9, "新配置仍能生效");

    applyFontConfig(QString(), 0);
    ant_ui::view::FontSettings::install();
    expect(!ant_ui::view::FontSettings::enabled(), "取消字体配置后不再统一字体");
    expect(QApplication::font().family() == base.family(),
           "取消配置后 application font 字体族回到基础字体");
    expect(QApplication::font().pointSize() == base.pointSize(),
           "取消配置后 application font 字号回到基础字体");
  }

  std::printf("== 4b. reload() 立即应用，取消配置后还原控件\n");
  {
    applyFontConfig(QString(), 0);
    ant_ui::view::FontSettings::install();

    QWidget host;
    QWidget inheritedChild(&host);
    QWidget explicitChild(&host);
    explicitChild.setFont(QFont(QStringLiteral("Courier"), 8));
    QWidget styleChild(&host);
    styleChild.setStyleSheet(QStringLiteral("QWidget { font-size: 9px; }"));
    expect(explicitChild.testAttribute(Qt::WA_SetFont), "显式字体控件已标记 WA_SetFont");
    expect(!inheritedChild.testAttribute(Qt::WA_SetFont), "子控件初始为继承字体");
    const QFont explicitFontBefore = explicitChild.font();
    const QString styleSheetBefore = styleChild.styleSheet();

    applyFontConfig(QStringLiteral("SimSun"), 13);
    ant_ui::view::FontSettings::reload();
    expect(ant_ui::view::FontSettings::enabled(), "reload() 后字体配置生效");
    expect(inheritedChild.font().family() == QStringLiteral("SimSun"),
           "reload() 立即更新继承字体控件的字体族");
    expect(inheritedChild.font().pointSize() == 13,
           "reload() 立即更新继承字体控件的字号");
    expect(explicitChild.font().family() == QStringLiteral("SimSun"),
           "reload() 立即更新显式字体控件的字体族");
    expect(explicitChild.font().pointSize() == 13,
           "reload() 立即更新显式字体控件的字号");
    expect(!styleChild.styleSheet().contains(QStringLiteral("font-size")),
           "统一字号后样式表字号声明被剥离");
    expect(styleChild.font().family() == QStringLiteral("SimSun") &&
               styleChild.font().pointSize() == 13,
           "剥离旧字号后控件字体应用配置字号（不残留旧样式表像素字号）");

    applyFontConfig(QString(), 0);
    ant_ui::view::FontSettings::reload();
    expect(!ant_ui::view::FontSettings::enabled(), "取消配置后 enabled() 为 false");
    expect(!inheritedChild.testAttribute(Qt::WA_SetFont),
           "继承字体的控件取消配置后重新继承父控件字体");
    expect(inheritedChild.font() == host.font(),
           "继承控件字体回到父控件字体");
    expect(explicitChild.testAttribute(Qt::WA_SetFont),
           "显式字体控件仍保留显式字体");
    expect(explicitChild.font() == explicitFontBefore,
           "显式字体控件恢复配置前的字体");
    expect(styleChild.styleSheet() == styleSheetBefore,
           "取消配置后样式表恢复作者原文");
  }

  std::printf("== 5. 未设置应用身份时不读写共享位置\n");
  {
    {
      QSettings seed;
      seed.setValue(QStringLiteral("param/font_family"), QStringLiteral("Courier"));
      seed.sync();
    }
    expect(!QSettings().allKeys().isEmpty(), "种子参数已写入临时设置");

    ant_ui::view::ConfigStore::reset();
    ant_ui::view::ConfigStore::install(dir.path());
    expect(ant_ui::view::ConfigStore::value(QStringLiteral("font_family")) ==
               QStringLiteral("Courier"),
           "有应用身份时读取 QSettings 覆盖");

    QCoreApplication::setOrganizationName(QString());
    QCoreApplication::setApplicationName(QString());
    ant_ui::view::ConfigStore::reset();
    ant_ui::view::ConfigStore::install(dir.path());
    expect(ant_ui::view::ConfigStore::value(QStringLiteral("font_family")).isEmpty(),
           "无应用身份时跳过 QSettings（不落到共享默认位置）");

    QCoreApplication::setOrganizationName(QStringLiteral("ANT"));
    QCoreApplication::setApplicationName(QStringLiteral("ANT UI"));
  }

  std::printf("\n%s（失败 %d 项）\n", g_failures == 0 ? "全部通过" : "存在失败", g_failures);
  return g_failures == 0 ? 0 : 1;
}

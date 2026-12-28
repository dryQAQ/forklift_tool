/**
 * @file font_scope_test.cpp
 * @brief 字体配置的作用域约束：只影响本进程的 Qt 控件，不写任何共享位置
 *
 * 约束（见 README「字体设置的作用范围」）：
 *   1. `FontSettings::install()` 不写 QSettings、不改环境变量、不改字体库；
 *   2. 唯一被改的全局量是**本进程**的 application font；
 *   3. `baseFont()`（地图画布/标尺用）在重复 install 后仍等于安装前的系统字体；
 *   4. 未设置 organizationName/applicationName 时不读写与其他 Qt 程序共享的默认位置。
 *
 * 测试把 QSettings 默认格式临时指到临时目录，不触碰真实注册表。
 */
#include <gtest/gtest.h>

#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QFontDatabase>
#include <QProcessEnvironment>
#include <QSettings>
#include <QTemporaryDir>
#include <QWidget>

#include "ant_ui/storage/config_store.h"
#include "ant_ui/view/font_settings.h"

namespace
{

using ant_ui::view::ConfigStore;
using ant_ui::view::FontSettings;

/**
 * @brief 让 `QSettings()` 落到临时目录，并在析构时恢复默认格式与工作目录。
 *
 * 必须在构造后、使用任何 `QSettings` 之前创建。
 */
class ScopedSettingsIsolation
{
public:
  explicit ScopedSettingsIsolation(const QString& iniDir)
      : previousFormat_(QSettings::defaultFormat()), previousCwd_(QDir::currentPath())
  {
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, iniDir);
    // 工作目录也指到临时目录：ConfigStore::install() 会按"程序目录/当前目录"找
    // ant_ui.json，避免读到仓库里的真配置污染断言。
    QDir::setCurrent(iniDir);
  }

  ~ScopedSettingsIsolation()
  {
    QSettings::setDefaultFormat(previousFormat_);
    QDir::setCurrent(previousCwd_);
  }

  ScopedSettingsIsolation(const ScopedSettingsIsolation&) = delete;
  ScopedSettingsIsolation& operator=(const ScopedSettingsIsolation&) = delete;

private:
  QSettings::Format previousFormat_;
  QString previousCwd_;
};

void applyFontConfig(const QString& family, int size)
{
  ConfigStore::reset();
  if (!family.isEmpty())
  {
    ConfigStore::setValue(QStringLiteral("font_family"), family);
  }
  if (size > 0)
  {
    ConfigStore::setValue(QStringLiteral("font_size"), QString::number(size));
  }
}

}  // namespace

TEST(FontScope, InstallWritesNoSettings)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  ScopedSettingsIsolation isolation(dir.path());
  ASSERT_TRUE(QDir(dir.path()).entryList(QDir::NoDotAndDotDot | QDir::AllEntries).isEmpty());

  applyFontConfig(QStringLiteral("SimSun"), 13);
  FontSettings::install();

  EXPECT_TRUE(QDir(dir.path()).entryList(QDir::NoDotAndDotDot | QDir::AllEntries).isEmpty())
      << "字体配置不能写 QSettings：临时设置目录必须仍然为空";
  QSettings settings;
  EXPECT_TRUE(settings.allKeys().isEmpty()) << "install() 不应产生任何设置键";
}

TEST(FontScope, InstallLeavesEnvironmentUntouched)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  ScopedSettingsIsolation isolation(dir.path());

  const QStringList before = QProcessEnvironment::systemEnvironment().toStringList();
  applyFontConfig(QStringLiteral("SimSun"), 13);
  FontSettings::install();
  const QStringList after = QProcessEnvironment::systemEnvironment().toStringList();

  EXPECT_EQ(before, after) << "字体配置不能改环境变量（会泄漏给子进程与其他程序）";
}

TEST(FontScope, InstallLeavesFontDatabaseUntouched)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  ScopedSettingsIsolation isolation(dir.path());

  const QStringList before = QFontDatabase().families();
  applyFontConfig(QStringLiteral("SimSun"), 13);
  FontSettings::install();
  const QStringList after = QFontDatabase().families();

  EXPECT_EQ(before, after) << "字体配置不能往系统字体库里装/删字体";
}

TEST(FontScope, InstallOnlyChangesProcessAppFont)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  ScopedSettingsIsolation isolation(dir.path());

  // 第一次 install（无字体配置）：只捕获基础字体，不启用统一字体。
  applyFontConfig(QString(), 0);
  FontSettings::install();
  const QFont base = FontSettings::baseFont();
  // 非致命：某些最小化的 Qt 平台插件下系统字体可能没有 family；
  // 真正要保证的是"后续安装不改变它"（下面几行）。
  EXPECT_FALSE(base.family().isEmpty()) << "首次安装应捕获到安装前的系统字体";

  applyFontConfig(QStringLiteral("SimSun"), 13);
  FontSettings::install();

  EXPECT_TRUE(FontSettings::enabled());
  EXPECT_EQ(QApplication::font().pointSize(), 13)
      << "唯一应被改变的全局量是本进程的 application font";
  EXPECT_EQ(QApplication::font().family(), QStringLiteral("SimSun"));
  EXPECT_EQ(FontSettings::baseFont().family(), base.family())
      << "基础字体不能被配置字体污染（地图画布/标尺用它）";
  EXPECT_EQ(FontSettings::baseFont().pointSize(), base.pointSize());

  // 再换一次配置：基础字体依旧不变（重复 install 幂等）。
  applyFontConfig(QStringLiteral("SimSun"), 9);
  FontSettings::install();
  EXPECT_EQ(FontSettings::baseFont().family(), base.family());
  EXPECT_EQ(FontSettings::baseFont().pointSize(), base.pointSize());
  EXPECT_EQ(QApplication::font().pointSize(), 9);

  // 取消字体配置：应用字体也应回到首次安装前的基础字体，而不是停在 9。
  applyFontConfig(QString(), 0);
  FontSettings::install();
  EXPECT_FALSE(FontSettings::enabled());
  EXPECT_EQ(QApplication::font().family(), base.family());
  EXPECT_EQ(QApplication::font().pointSize(), base.pointSize());
}

TEST(FontScope, ReloadAppliesToExistingWidgetsAndRestores)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  ScopedSettingsIsolation isolation(dir.path());

  applyFontConfig(QString(), 0);
  FontSettings::install();

  QWidget host;
  QWidget inheritedChild(&host);
  QWidget explicitChild(&host);
  explicitChild.setFont(QFont(QStringLiteral("Courier"), 8));
  QWidget styleChild(&host);
  styleChild.setStyleSheet(QStringLiteral("QWidget { font-size: 9px; }"));
  ASSERT_TRUE(explicitChild.testAttribute(Qt::WA_SetFont));
  ASSERT_FALSE(inheritedChild.testAttribute(Qt::WA_SetFont));
  const QFont explicitFontBefore = explicitChild.font();
  const QString styleSheetBefore = styleChild.styleSheet();

  applyFontConfig(QStringLiteral("SimSun"), 13);
  FontSettings::reload();

  EXPECT_TRUE(FontSettings::enabled());
  EXPECT_EQ(inheritedChild.font().family(), QStringLiteral("SimSun"));
  EXPECT_EQ(inheritedChild.font().pointSize(), 13);
  EXPECT_EQ(explicitChild.font().family(), QStringLiteral("SimSun"));
  EXPECT_EQ(explicitChild.font().pointSize(), 13);
  EXPECT_FALSE(styleChild.styleSheet().contains(QStringLiteral("font-size")))
      << "配置统一字号后样式表字号声明应被剥离";
  EXPECT_EQ(styleChild.font().family(), QStringLiteral("SimSun"));
  EXPECT_EQ(styleChild.font().pointSize(), 13)
      << "剥离旧字号后应使用配置字号，不残留旧样式表像素字号";

  applyFontConfig(QString(), 0);
  FontSettings::reload();

  EXPECT_FALSE(FontSettings::enabled());
  EXPECT_FALSE(inheritedChild.testAttribute(Qt::WA_SetFont))
      << "继承字体的控件取消配置后应重新继承父控件字体";
  EXPECT_EQ(inheritedChild.font(), host.font());
  EXPECT_TRUE(explicitChild.testAttribute(Qt::WA_SetFont));
  EXPECT_EQ(explicitChild.font(), explicitFontBefore);
  EXPECT_EQ(styleChild.styleSheet(), styleSheetBefore)
      << "取消字体配置后应恢复作者原始样式表";
}

TEST(FontScope, NoAppIdentitySkipsSharedSettings)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  ScopedSettingsIsolation isolation(dir.path());

  // 种一条 param/font_family，模拟"现场用 QSettings 覆盖参数"。
  {
    QSettings seed;
    seed.setValue(QStringLiteral("param/font_family"), QStringLiteral("Courier"));
    seed.sync();
  }
  ASSERT_FALSE(QSettings().allKeys().isEmpty()) << "种子没有写进临时设置";

  // 有应用身份：覆盖生效。
  ConfigStore::reset();
  ConfigStore::install(dir.path());
  EXPECT_EQ(ConfigStore::value(QStringLiteral("font_family")), QStringLiteral("Courier"));

  // 没有应用身份：跳过 QSettings，避免落到与其他 Qt 程序共享的默认位置。
  QCoreApplication::setOrganizationName(QString());
  QCoreApplication::setApplicationName(QString());
  ConfigStore::reset();
  ConfigStore::install(dir.path());
  EXPECT_TRUE(ConfigStore::value(QStringLiteral("font_family")).isEmpty())
      << "未设置应用身份时不能读写共享设置位置";

  QCoreApplication::setOrganizationName(QStringLiteral("ANT"));
  QCoreApplication::setApplicationName(QStringLiteral("ANT UI"));
}

TEST(FontScope, PreservedAuthorFontSizeSurvivesGlobalFontSize)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  ScopedSettingsIsolation isolation(dir.path());

  applyFontConfig(QString(), 0);
  FontSettings::install();

  QWidget preserved;
  preserved.setStyleSheet(QStringLiteral("QWidget { font-size: 22px; }"));
  FontSettings::preserveAuthorFontSizes(&preserved);
  QWidget child(&preserved);
  child.setStyleSheet(QStringLiteral("QWidget { font-size: 18px; }"));
  QWidget normal;
  normal.setStyleSheet(QStringLiteral("QWidget { font-size: 22px; }"));
  const QString preservedStyle = preserved.styleSheet();
  const QString childStyle = child.styleSheet();
  const QString normalStyle = normal.styleSheet();

  applyFontConfig(QStringLiteral("SimSun"), 13);
  FontSettings::reload();
  EXPECT_TRUE(preserved.styleSheet().contains(QStringLiteral("font-size")))
      << "标记为独立字号区域的控件应保留样式表 font-size";
  EXPECT_TRUE(child.styleSheet().contains(QStringLiteral("font-size")))
      << "标记区域的后代控件同样应保留子区域自己的 font-size";
  EXPECT_FALSE(normal.styleSheet().contains(QStringLiteral("font-size")))
      << "未标记的控件仍按全局 font_size 剥离样式表字号";

  applyFontConfig(QString(), 0);
  FontSettings::reload();
  EXPECT_EQ(preserved.styleSheet(), preservedStyle);
  EXPECT_EQ(child.styleSheet(), childStyle);
  EXPECT_EQ(normal.styleSheet(), normalStyle);
}

int main(int argc, char** argv)
{
  qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));
  QApplication app(argc, argv);
  QCoreApplication::setOrganizationName(QStringLiteral("ANT"));
  QCoreApplication::setApplicationName(QStringLiteral("ANT UI"));
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}

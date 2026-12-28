// ============================================================================
// 「版本帮助」版本信息窗口独立冒烟。
//
// 覆盖：默认版本信息可编辑数据源；更新记录渲染（## / 无序 / 有序 / 普通段落 /
// // 注释前缀 / 空态 / HTML 转义）；默认信息形成 AntDialog 浅色卡片；
// 自定义信息原样显示；空字段优雅省略；关闭按钮与 Esc 关闭；有父窗口时遮罩模式；
// 关闭后 WA_DeleteOnClose 删除对象、不残留子窗口。
// 退出码 0 = 通过。
// ============================================================================
#include "ant_ui/ui/about_dialog.h"
#include "ant_ui/ui/app_about.h"
#include "ant_ui/ui/ant_button.h"

#include <QApplication>
#include <QEventLoop>
#include <QKeyEvent>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QScrollBar>
#include <QTextBrowser>
#include <QTimer>
#include <QWidget>

#include <cstdio>

namespace
{

int g_failures = 0;

void expect(bool ok, const QString& what)
{
  if (!ok)
  {
    ++g_failures;
    std::printf("FAIL %s\n", what.toUtf8().constData());
  }
}

void expectEq(const QString& actual, const QString& expected, const QString& what)
{
  expect(actual == expected, QStringLiteral("%1（实际：%2，期望：%3）").arg(what, actual, expected));
}

void wait(int ms)
{
  QEventLoop loop;
  QTimer::singleShot(ms, &loop, &QEventLoop::quit);
  loop.exec();
}

}  // namespace

int main(int argc, char** argv)
{
  QApplication app(argc, argv);

  using ant_ui::ui::AboutDialog;
  using ant_ui::ui::AboutInfo;
  using ant_ui::ui::AntButton;
  using ant_ui::ui::applicationAboutInfo;
  using ant_ui::ui::renderAboutHistoryHtml;
  using ant_ui::ui::stripAboutCommentPrefix;

  // ---- 1. 使用者自己维护的版本信息 ----
  const AboutInfo info = applicationAboutInfo();
  expect(!info.applicationName.trimmed().isEmpty(), QStringLiteral("默认软件名称不能为空"));
  expect(!info.version.trimmed().isEmpty(), QStringLiteral("默认版本号不能为空"));
  expect(!info.description.trimmed().isEmpty(), QStringLiteral("默认简介不能为空"));
  expect(!info.changeHistory.trimmed().isEmpty(), QStringLiteral("默认更新记录不能为空"));
  expectEq(stripAboutCommentPrefix(QStringLiteral("  /// 注释文字  ")),
           QStringLiteral("注释文字"), QStringLiteral("去掉行首连续 / 注释前缀"));
  expectEq(stripAboutCommentPrefix(QStringLiteral("普通文字")),
           QStringLiteral("普通文字"), QStringLiteral("普通文字不被注释规则改写"));

  // ---- 2. 更新记录 HTML 渲染：安全转义 + 行标记 ----
  const QString html = renderAboutHistoryHtml(QStringLiteral(
      "// ## v1.2.0 2026-01-02\n"
      "- 新增 <b>版本</b> 窗口 & 说明\n"
      "* 无序二\n"
      "+ 无序三\n"
      "• 无序四\n"
      "1. 有序一\n"
      "2、有序二\n"
      "普通 <script>alert(\"x\")</script>\n"
      "\n"
      "## v1.1.0\n"
      "普通 & 文字\n"));
  expect(html.contains(QStringLiteral("v1.2.0 2026-01-02")),
         QStringLiteral("## 标题保留文字"));
  expect(!html.contains(QStringLiteral("<script>")), QStringLiteral("正文不能注入脚本标签"));
  expect(html.contains(QStringLiteral("&lt;script&gt;alert(&quot;x&quot;)&lt;/script&gt;")),
         QStringLiteral("普通正文中的 HTML 必须转义"));
  expect(html.contains(QStringLiteral("• 新增 &lt;b&gt;版本&lt;/b&gt; 窗口 &amp; 说明")),
         QStringLiteral("- 无序条目的 HTML 必须转义"));
  expect(html.contains(QStringLiteral("• 无序二")) && html.contains(QStringLiteral("• 无序三")) &&
             html.contains(QStringLiteral("• 无序四")),
         QStringLiteral("* / + / • 都按无序条目渲染"));
  expect(html.contains(QStringLiteral("1. 有序一")) &&
             html.contains(QStringLiteral("2、 有序二")),
         QStringLiteral("数字编号条目保留编号"));
  expect(html.contains(QStringLiteral("v1.1.0")) &&
             html.contains(QStringLiteral("普通 &amp; 文字")),
         QStringLiteral("第二个版本标题与普通段落"));
  const QString emptyHtml = renderAboutHistoryHtml(QStringLiteral(" \n//\n\n"));
  expect(emptyHtml.contains(QStringLiteral("暂无更新记录。")),
         QStringLiteral("空更新记录显示占位"));

  // ---- 3. 默认窗口：浅色 AntDialog + 用户可编辑内容 ----
  AboutDialog dialog;
  dialog.show();
  QApplication::processEvents();

  expectEq(dialog.objectName(), QStringLiteral("aboutDialog"), QStringLiteral("窗口 objectName"));
  expect(dialog.isModal(), QStringLiteral("版本帮助窗口应为模态"));
  expect(dialog.findChild<QWidget*>(QStringLiteral("antDialogCard")) != nullptr,
         QStringLiteral("缺少通用 AntDialog 卡片"));
  auto* title = dialog.findChild<QLabel*>(QStringLiteral("antDialogTitle"));
  expect(title != nullptr && title->text() == QStringLiteral("版本帮助"),
         QStringLiteral("AntDialog 标题应为版本帮助"));
  auto* subtitle = dialog.findChild<QLabel*>(QStringLiteral("antDialogSubtitle"));
  expect(subtitle != nullptr && subtitle->text() == QStringLiteral("版本信息与更新记录"),
         QStringLiteral("AntDialog 副标题"));
  auto* nameLabel = dialog.findChild<QLabel*>(QStringLiteral("aboutAppName"));
  auto* versionLabel = dialog.findChild<QLabel*>(QStringLiteral("aboutVersionBadge"));
  auto* dateLabel = dialog.findChild<QLabel*>(QStringLiteral("aboutReleaseDate"));
  auto* runtimeLabel = dialog.findChild<QLabel*>(QStringLiteral("aboutRuntimeLabel"));
  auto* descriptionLabel = dialog.findChild<QLabel*>(QStringLiteral("aboutDescription"));
  auto* history = dialog.findChild<QTextBrowser*>(QStringLiteral("aboutHistoryBrowser"));
  auto* closeButton = dialog.findChild<AntButton*>(QStringLiteral("aboutCloseButton"));
  expect(nameLabel != nullptr && versionLabel != nullptr && dateLabel != nullptr &&
             runtimeLabel != nullptr && descriptionLabel != nullptr && history != nullptr &&
             closeButton != nullptr,
         QStringLiteral("缺少名称/版本/日期/运行环境/简介/更新记录/关闭按钮"));
  if (nameLabel == nullptr || versionLabel == nullptr || dateLabel == nullptr ||
      runtimeLabel == nullptr || descriptionLabel == nullptr || history == nullptr ||
      closeButton == nullptr)
  {
    std::printf("about_dialog_smoke: %d 项失败（控件缺失，后续检查跳过）\n", g_failures);
    return 1;
  }
  expectEq(nameLabel->text(), info.applicationName, QStringLiteral("软件名称来自 AboutInfo"));
  expectEq(versionLabel->text(), info.version, QStringLiteral("版本号来自 AboutInfo"));
  expect(dateLabel->text().contains(info.releaseDate), QStringLiteral("发布日期来自 AboutInfo"));
  expect(descriptionLabel->text() == info.description.trimmed(),
         QStringLiteral("简介来自 AboutInfo"));
  expect(runtimeLabel->text().contains(QStringLiteral("Qt ")),
         QStringLiteral("运行环境显示 Qt 版本"));
  expect(dialog.windowTitle().startsWith(QStringLiteral("版本帮助")) &&
             dialog.info().version == ant_ui::ui::pageSoftwareVersionForKey(QStringLiteral("deployment")),
         QStringLiteral("版本帮助与部署页版本一致"));
  expect(history->isReadOnly() && history->verticalScrollBarPolicy() != Qt::ScrollBarAlwaysOff &&
             history->toPlainText().contains(info.version) &&
             history->toPlainText().contains(QStringLiteral("v2.2.14")),
         QStringLiteral("版本帮助可滚动查看多版只读记录"));
  expect(!history->openExternalLinks() && !history->openLinks(),
         QStringLiteral("更新记录窗口不应打开外部链接"));
  expect(nameLabel->textFormat() == Qt::PlainText &&
             descriptionLabel->textFormat() == Qt::PlainText &&
             versionLabel->textFormat() == Qt::PlainText,
         QStringLiteral("用户可编辑字段应按纯文本显示"));
  expect(closeButton->text() == QStringLiteral("关闭"), QStringLiteral("关闭按钮文字"));
  expect(closeButton->isDefault(), QStringLiteral("关闭按钮应为默认按钮"));
  // 更新记录区域占据卡片剩余高度，长记录允许滚动。
  expect(history->height() > 120, QStringLiteral("更新记录区域应有合理高度"));
  expect(history->verticalScrollBar()->value() == history->verticalScrollBar()->minimum(),
         QStringLiteral("首次打开时从最新版本标题开始显示"));

  // 关闭按钮、Esc 都能退出。
  closeButton->click();
  QApplication::processEvents();
  expect(!dialog.isVisible(), QStringLiteral("点击关闭按钮后窗口隐藏"));
  dialog.show();
  QApplication::processEvents();
  QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
  QApplication::sendEvent(&dialog, &escape);
  QApplication::processEvents();
  expect(!dialog.isVisible(), QStringLiteral("Esc 关闭版本帮助窗口"));

  // ---- 4. 自定义 AboutInfo：内容来自参数，空字段优雅省略 ----
  AboutInfo custom;
  custom.applicationName = QStringLiteral("<Sample & App>");
  custom.version = QStringLiteral("9.8.7-beta");
  custom.releaseDate = QString();
  custom.tagline = QString();
  custom.description = QStringLiteral("简介 <b>不解析</b> & 保留");
  custom.author = QStringLiteral("编写：Tester");
  custom.copyright = QStringLiteral("© Test");
  custom.changeHistory = QStringLiteral("## 9.8.7-beta\n- 自定义 <img src=x> 条目\n");
  AboutDialog customDialog(custom);
  customDialog.show();
  QApplication::processEvents();
  auto* customName = customDialog.findChild<QLabel*>(QStringLiteral("aboutAppName"));
  auto* customVersion = customDialog.findChild<QLabel*>(QStringLiteral("aboutVersionBadge"));
  auto* customDescription = customDialog.findChild<QLabel*>(QStringLiteral("aboutDescription"));
  auto* customHistory = customDialog.findChild<QTextBrowser*>(QStringLiteral("aboutHistoryBrowser"));
  auto* customTagline = customDialog.findChild<QLabel*>(QStringLiteral("aboutTagline"));
  auto* footerMeta = customDialog.findChild<QLabel*>(QStringLiteral("aboutFooterMeta"));
  expect(customName != nullptr && customName->text() == custom.applicationName,
         QStringLiteral("自定义软件名称原样显示（含 < &）"));
  expect(customName != nullptr && customName->textFormat() == Qt::PlainText,
         QStringLiteral("自定义软件名称按纯文本显示"));
  expect(customVersion != nullptr && customVersion->text() == custom.version,
         QStringLiteral("自定义版本号原样显示"));
  expect(customDialog.findChild<QLabel*>(QStringLiteral("aboutReleaseDate")) == nullptr,
         QStringLiteral("发布日期为空时不创建日期标签"));
  expect(customDescription != nullptr && customDescription->text() == custom.description &&
             customDescription->textFormat() == Qt::PlainText,
         QStringLiteral("自定义简介按纯文本显示"));
  expect(customTagline != nullptr && !customTagline->isVisible(),
         QStringLiteral("副标题为空时隐藏"));
  expect(footerMeta != nullptr && footerMeta->isVisible() &&
             footerMeta->text().contains(QStringLiteral("编写：Tester")) &&
             footerMeta->text().contains(QStringLiteral("© Test")),
         QStringLiteral("编写者与版权显示在底部左侧"));
  expect(customHistory != nullptr &&
             customHistory->toPlainText().contains(QStringLiteral("自定义 <img src=x> 条目")) &&
             !customHistory->toPlainText().contains(QStringLiteral("自定义 条目")),
         QStringLiteral("自定义更新记录中的标记按字面文本显示，不执行 HTML"));
  expect(customDialog.windowTitle() == QStringLiteral("版本帮助 <Sample & App>"),
         QStringLiteral("窗口标题包含用户填写的软件名称"));
  customDialog.close();

  AboutInfo fallback;
  AboutDialog fallbackDialog(fallback);
  fallbackDialog.show();
  QApplication::processEvents();
  auto* fallbackName = fallbackDialog.findChild<QLabel*>(QStringLiteral("aboutAppName"));
  auto* fallbackVersion = fallbackDialog.findChild<QLabel*>(QStringLiteral("aboutVersionBadge"));
  auto* fallbackHistory = fallbackDialog.findChild<QTextBrowser*>(QStringLiteral("aboutHistoryBrowser"));
  expect(fallbackName != nullptr && fallbackName->text() == QStringLiteral("版本说明"),
         QStringLiteral("空软件名称回退版本说明"));
  expect(fallbackVersion != nullptr && fallbackVersion->text() == QStringLiteral("未标注"),
         QStringLiteral("空版本号回退未标注"));
  expect(fallbackHistory != nullptr &&
             fallbackHistory->toPlainText().contains(QStringLiteral("暂无更新记录。")),
         QStringLiteral("空更新记录显示占位"));
  fallbackDialog.close();

  // ---- 5. 有父窗口时铺满遮罩；关闭即删除，QPointer 自动置空 ----
  QWidget host;
  host.resize(1100, 760);
  host.show();
  QApplication::processEvents();
  auto* heapDialog = new AboutDialog(&host);
  QPointer<AboutDialog> guard(heapDialog);
  heapDialog->setAttribute(Qt::WA_DeleteOnClose, true);
  heapDialog->show();
  QApplication::processEvents();
  expect(heapDialog->isOverlayMode(), QStringLiteral("有父窗口时使用 AntDialog 遮罩模式"));
  expect(heapDialog->parentWidget() == &host, QStringLiteral("对话框归宿主所有"));
  expect(!host.findChildren<AboutDialog*>().isEmpty(),
         QStringLiteral("对话框挂到宿主对象树"));
  heapDialog->close();
  QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  QApplication::processEvents();
  expect(guard.isNull(), QStringLiteral("WA_DeleteOnClose 关闭后对象被删除（QPointer 为空）"));
  expect(host.findChildren<AboutDialog*>().isEmpty(),
         QStringLiteral("对象树不残留已关闭的 AboutDialog"));
  host.close();

  // ---- 6. 可选截图（默认信息、卡片模式）----
  if (argc > 1)
  {
    AboutDialog preview;
    preview.show();
    wait(260);
    const QString path = QString::fromLocal8Bit(argv[1]);
    expect(preview.grab().save(path),
           QStringLiteral("截图保存失败：%1").arg(path));
    preview.close();
  }

  if (g_failures > 0)
  {
    std::printf("about_dialog_smoke: %d 项失败\n", g_failures);
    return 1;
  }
  std::printf("about_dialog_smoke: OK\n");
  return 0;
}

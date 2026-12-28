#include "ant_ui/ui/about_dialog.h"

#include "ant_ui/ui/ant_button.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSizePolicy>
#include <QStringList>
#include <QSysInfo>
#include <QTextBrowser>
#include <QTextDocument>
#include <QTimer>
#include <QVBoxLayout>

namespace ant_ui
{
namespace ui
{
namespace
{

/**
 * @brief 浅色 AntDialog 卡片内的「版本帮助」内容样式。
 *
 * 与设置窗口、快捷键一览同一套颜色：蓝色强调 #2878c8，标题 #27384a，
 * 正文 #35475a，弱化文字 #7a8795，浅边框 #e3e8ee。
 */
const char* const kAboutStyle =
    "QDialog#aboutDialog QLabel#aboutAppName { color:#17324c; font-size:24px;"
    " font-weight:700; }"
    "QDialog#aboutDialog QLabel#aboutTagline { color:#526274; font-size:13px; }"
    "QDialog#aboutDialog QLabel#aboutRuntimeLabel { color:#7a8795; font-size:12px; }"
    "QDialog#aboutDialog QLabel#aboutReleaseDate { color:#657487; font-size:12px; }"
    "QDialog#aboutDialog QLabel#aboutDescription { color:#35475a; font-size:13px; }"
    "QDialog#aboutDialog QLabel#aboutSectionTitle { color:#27384a; font-size:14px;"
    " font-weight:600; }"
    "QDialog#aboutDialog QLabel#aboutFooterMeta { color:#7a8795; font-size:12px;"
    " background:transparent; }";

// 注意：AntDialog 给正文容器设置了自己的 styleSheet("background:transparent;")，
// 会盖住 Dialog 级样式里的背景。需要填充底色的控件（品牌卡、版本徽标、更新记录
// 文本区）必须在控件自身上设置样式，不能只写在 Dialog 的样式表里。
const char* const kAboutHeroStyle =
    "QFrame#aboutHero { background-color:#f4f8fd; border:1px solid #d9e7f6;"
    " border-radius:10px; }";
const char* const kAboutVersionBadgeStyle =
    "QLabel#aboutVersionBadge { background-color:#2878c8; border:1px solid #2878c8;"
    " color:#ffffff; border-radius:15px; padding:6px 16px; font-size:18px;"
    " font-weight:700; }";
const char* const kAboutHistoryStyle =
    "QTextBrowser#aboutHistoryBrowser { background-color:#f7f9fb;"
    " border:1px solid #e3e8ee; border-radius:8px; color:#35475a;"
    " selection-background-color:#cfe5ff; selection-color:#17324c; }";

QString htmlEscaped(const QString& text)
{
  return text.toHtmlEscaped();
}

}  // namespace

QString stripAboutCommentPrefix(const QString& line)
{
  QString text = line.trimmed();
  if (text.startsWith(QLatin1Char('/')))
  {
    int index = 0;
    while (index < text.size() && text.at(index) == QLatin1Char('/'))
    {
      ++index;
    }
    text = text.mid(index).trimmed();
  }
  return text;
}

QString renderAboutHistoryHtml(const QString& historyText)
{
  static const QRegularExpression orderedPattern(
      QStringLiteral("^(\\d+[.、)）])\\s*(.*)$"));

  QString html = QStringLiteral(
      "<div style=\"color:#35475a; font-size:13px; line-height:150%;\">");
  bool hasContent = false;
  bool firstBlock = true;
  const QStringList lines = historyText.split(QLatin1Char('\n'));
  for (const QString& rawLine : lines)
  {
    const QString text = stripAboutCommentPrefix(rawLine);
    if (text.isEmpty())
    {
      continue;
    }

    if (text.startsWith(QStringLiteral("##")))
    {
      int marks = 0;
      while (marks < text.size() && text.at(marks) == QLatin1Char('#'))
      {
        ++marks;
      }
      const QString heading = text.mid(marks).trimmed();
      if (heading.isEmpty())
      {
        continue;
      }
      hasContent = true;
      const QString topMargin = firstBlock ? QStringLiteral("0") : QStringLiteral("14");
      html += QStringLiteral(
                  "<div style=\"margin-top:%1px; margin-bottom:6px; font-size:15px;"
                  " font-weight:700; color:#17324c;\">%2</div>")
                  .arg(topMargin, htmlEscaped(heading));
      firstBlock = false;
      continue;
    }

    hasContent = true;
    if (text.startsWith(QStringLiteral("- ")) || text.startsWith(QStringLiteral("* ")) ||
        text.startsWith(QStringLiteral("+ ")) || text.startsWith(QStringLiteral("• ")))
    {
      html += QStringLiteral("<div style=\"margin:3px 0 3px 16px;\">• %1</div>")
                  .arg(htmlEscaped(text.mid(2).trimmed()));
    }
    else
    {
      const QRegularExpressionMatch ordered = orderedPattern.match(text);
      if (ordered.hasMatch())
      {
        html += QStringLiteral("<div style=\"margin:3px 0 3px 16px;\">%1 %2</div>")
                    .arg(htmlEscaped(ordered.captured(1)),
                         htmlEscaped(ordered.captured(2).trimmed()));
      }
      else
      {
        html += QStringLiteral("<div style=\"margin:3px 0;\">%1</div>")
                    .arg(htmlEscaped(text));
      }
    }
    firstBlock = false;
  }

  if (!hasContent)
  {
    html += QStringLiteral(
        "<div style=\"margin:4px 0; color:#7a8795;\">暂无更新记录。</div>");
  }
  html += QStringLiteral("</div>");
  return html;
}

AboutDialog::AboutDialog(QWidget* parent)
  : AboutDialog(applicationAboutInfo(), parent)
{
}

AboutDialog::AboutDialog(const AboutInfo& info, QWidget* parent)
  : AntDialog(parent)
  , info_(info)
{
  buildUi();
}

AboutDialog::~AboutDialog() = default;

void AboutDialog::buildUi()
{
  const QString appName = info_.applicationName.trimmed();
  const QString version = info_.version.trimmed();
  const QString releaseDate = info_.releaseDate.trimmed();

  setObjectName(QStringLiteral("aboutDialog"));
  const QString title = QStringLiteral("版本帮助");
  setDialogTitle(title);
  setDialogSubtitle(QStringLiteral("版本信息与更新记录"));
  setWindowTitle(appName.isEmpty() ? title : QStringLiteral("%1 %2").arg(title, appName));
  setCardSize(QSize(740, 560));
  setMinimumCardSize(QSize(580, 420));
  setResizable(true);
  setStyleSheet(QString::fromLatin1(kAboutStyle));

  // 顶部品牌与版本：版本文字只来自 AboutInfo，界面不写死任何版本号。
  auto* hero = new QFrame(bodyWidget());
  hero->setObjectName(QStringLiteral("aboutHero"));
  hero->setStyleSheet(QString::fromLatin1(kAboutHeroStyle));
  auto* heroLayout = new QHBoxLayout(hero);
  heroLayout->setContentsMargins(22, 18, 22, 18);
  heroLayout->setSpacing(18);

  auto* brandColumn = new QVBoxLayout();
  brandColumn->setContentsMargins(0, 0, 0, 0);
  brandColumn->setSpacing(3);

  auto* nameLabel = new QLabel(hero);
  nameLabel->setObjectName(QStringLiteral("aboutAppName"));
  nameLabel->setTextFormat(Qt::PlainText);
  nameLabel->setText(appName.isEmpty() ? QStringLiteral("版本说明") : appName);
  nameLabel->setWordWrap(true);
  nameLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
  brandColumn->addWidget(nameLabel);

  const QString tagline = info_.tagline.trimmed();
  auto* taglineLabel = new QLabel(hero);
  taglineLabel->setObjectName(QStringLiteral("aboutTagline"));
  taglineLabel->setTextFormat(Qt::PlainText);
  taglineLabel->setText(tagline);
  taglineLabel->setWordWrap(true);
  taglineLabel->setVisible(!tagline.isEmpty());
  brandColumn->addWidget(taglineLabel);

  QString runtime = QStringLiteral("运行环境  Qt %1").arg(QString::fromLatin1(qVersion()));
  const QString osName = QSysInfo::prettyProductName().trimmed();
  if (!osName.isEmpty())
  {
    runtime += QStringLiteral("  ·  %1").arg(osName);
  }
  auto* runtimeLabel = new QLabel(hero);
  runtimeLabel->setObjectName(QStringLiteral("aboutRuntimeLabel"));
  runtimeLabel->setTextFormat(Qt::PlainText);
  runtimeLabel->setText(runtime);
  runtimeLabel->setWordWrap(true);
  brandColumn->addWidget(runtimeLabel);
  heroLayout->addLayout(brandColumn, 1);

  auto* badgeColumn = new QVBoxLayout();
  badgeColumn->setContentsMargins(0, 0, 0, 0);
  badgeColumn->setSpacing(5);

  auto* versionBadge = new QLabel(hero);
  versionBadge->setObjectName(QStringLiteral("aboutVersionBadge"));
  versionBadge->setStyleSheet(QString::fromLatin1(kAboutVersionBadgeStyle));
  versionBadge->setTextFormat(Qt::PlainText);
  versionBadge->setText(version.isEmpty() ? QStringLiteral("未标注") : version);
  versionBadge->setAlignment(Qt::AlignCenter);
  versionBadge->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
  versionBadge->setTextInteractionFlags(Qt::TextSelectableByMouse);
  versionBadge->setToolTip(QStringLiteral("当前版本"));
  badgeColumn->addWidget(versionBadge, 0, Qt::AlignRight);

  if (!releaseDate.isEmpty())
  {
    auto* dateLabel = new QLabel(hero);
    dateLabel->setObjectName(QStringLiteral("aboutReleaseDate"));
    dateLabel->setTextFormat(Qt::PlainText);
    dateLabel->setText(QStringLiteral("发布日期  %1").arg(releaseDate));
    dateLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    dateLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    badgeColumn->addWidget(dateLabel, 0, Qt::AlignRight);
  }
  heroLayout->addLayout(badgeColumn, 0);
  contentLayout()->addWidget(hero);

  const QString description = info_.description.trimmed();
  if (!description.isEmpty())
  {
    auto* descriptionLabel = new QLabel(bodyWidget());
    descriptionLabel->setObjectName(QStringLiteral("aboutDescription"));
    descriptionLabel->setTextFormat(Qt::PlainText);
    descriptionLabel->setWordWrap(true);
    descriptionLabel->setText(description);
    descriptionLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    contentLayout()->addWidget(descriptionLabel);
  }

  contentLayout()->addSpacing(2);
  const QString section = QStringLiteral("更新记录");
  auto* historyTitle = new QLabel(section, bodyWidget());
  historyTitle->setObjectName(QStringLiteral("aboutSectionTitle"));
  historyTitle->setTextFormat(Qt::PlainText);
  contentLayout()->addWidget(historyTitle);

  auto* history = new QTextBrowser(bodyWidget());
  history->setObjectName(QStringLiteral("aboutHistoryBrowser"));
  history->setStyleSheet(QString::fromLatin1(kAboutHistoryStyle));
  history->setAccessibleName(section);
  history->setOpenExternalLinks(false);
  history->setOpenLinks(false);
  history->setReadOnly(true);
  history->setFrameShape(QFrame::NoFrame);
  history->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  history->setTextInteractionFlags(Qt::TextBrowserInteraction | Qt::TextSelectableByMouse);
  history->setHtml(renderAboutHistoryHtml(info_.changeHistory));
  history->document()->setDocumentMargin(16);
  contentLayout()->addWidget(history, 1);
  // 卡片首次布局时文本区会重新换行，待尺寸确定后从第一条记录开始。
  QTimer::singleShot(0, history, [history]() {
    history->verticalScrollBar()->setValue(history->verticalScrollBar()->minimum());
  });

  // 底部左侧：可选的编写者 / 版权；右侧：关闭。所有子控件都有父对象，
  // 随对话框析构一起释放（MainWindow 用栈对象 exec()，见 openVersionHelp）。
  auto* footerMeta = new QLabel(footerWidget());
  footerMeta->setObjectName(QStringLiteral("aboutFooterMeta"));
  footerMeta->setTextFormat(Qt::PlainText);
  QStringList footerParts;
  const QString author = info_.author.trimmed();
  const QString copyright = info_.copyright.trimmed();
  if (!author.isEmpty())
  {
    footerParts.append(author);
  }
  if (!copyright.isEmpty())
  {
    footerParts.append(copyright);
  }
  footerMeta->setText(footerParts.join(QStringLiteral("  ·  ")));
  footerMeta->setVisible(!footerParts.isEmpty());
  actionLayout()->addWidget(footerMeta);
  actionLayout()->addStretch(1);

  auto* closeButton = new AntButton(QStringLiteral("关闭"), footerWidget());
  closeButton->setObjectName(QStringLiteral("aboutCloseButton"));
  closeButton->setVariant(AntButton::Variant::Secondary);
  closeButton->setDefault(true);
  addFooterButton(closeButton);
  connect(closeButton, &QPushButton::clicked, this, &QDialog::close);
}

}  // namespace ui
}  // namespace ant_ui
